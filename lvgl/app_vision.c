#include "app_vision.h"
#include "app_utils.h"
#include "app_ui.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <time.h>
#include <sys/select.h>
#include <curl/curl.h>

#define SERIAL_PORT "/dev/ttyUSB0"
#define SERIAL_BAUD 460800
#define API_URL "http://127.0.0.1:8000/check_ewaste"
#define BIN_ID 1
#define USE_0X01_COMMAND 1
#define SAVE_IMAGE_PATH_A "captured_a.jpg"
#define SAVE_IMAGE_PATH_B "captured_b.jpg"

#define SERIAL_FRAME_TIMEOUT_SEC 2.0
#define SERIAL_IDLE_TIMEOUT_SEC 1.0
#define SERIAL_FRAME_RETRIES 3
#define API_TIMEOUT_SEC 15L
#define POST_RETRIES 3
#define LOOP_DELAY_MS 50

typedef enum {
    ACTION_NONE,
    ACTION_CAPTURE,
    ACTION_SUBMIT
} vision_action_t;

static pthread_cond_t g_capt_cond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t g_capt_mutex = PTHREAD_MUTEX_INITIALIZER;
static vision_action_t g_trigger_action = ACTION_NONE;

static uint8_t * g_last_img_data = NULL;
static size_t g_last_img_size = 0;

void vision_trigger_capture(void)
{
    pthread_mutex_lock(&g_capt_mutex);
    g_trigger_action = ACTION_CAPTURE;
    pthread_cond_signal(&g_capt_cond);
    pthread_mutex_unlock(&g_capt_mutex);
}

void vision_trigger_submit(void)
{
    pthread_mutex_lock(&g_capt_mutex);
    g_trigger_action = ACTION_SUBMIT;
    pthread_cond_signal(&g_capt_cond);
    pthread_mutex_unlock(&g_capt_mutex);
}

static vision_result_t g_last_result = {0};
static pthread_mutex_t g_result_mutex = PTHREAD_MUTEX_INITIALIZER;

#include "app_utils.h" /* Ensure json helpers are available */

bool vision_get_result(vision_result_t * out_res)
{
    bool ret = false;
    pthread_mutex_lock(&g_result_mutex);
    if(g_last_result.ready) {
        *out_res = g_last_result;
        g_last_result.ready = false; /* Consume */
        ret = true;
    }
    pthread_mutex_unlock(&g_result_mutex);
    return ret;
}

static void parse_response_to_struct(const char * body, vision_result_t * res)
{
    memset(res, 0, sizeof(vision_result_t));
    json_get_int(body, "status", &res->status);
    int valid_int = 0;
    json_get_bool(body, "is_valid_part", &valid_int);
    res->is_valid_part = (valid_int != 0);
    json_get_string(body, "part_name", res->part_name, sizeof(res->part_name));
    json_get_string(body, "message", res->message, sizeof(res->message));
    json_get_string(body, "condition_assessment", res->item_condition, sizeof(res->item_condition));
    json_get_string(body, "use_cases", res->item_use_cases, sizeof(res->item_use_cases));
    json_get_double(body, "confidence", &res->confidence);
    res->ready = true;
}

int vision_get_last_image(uint8_t ** out_data, size_t * out_size)
{
    pthread_mutex_lock(&g_capt_mutex);
    if(!g_last_img_data || g_last_img_size == 0) {
        pthread_mutex_unlock(&g_capt_mutex);
        return 0;
    }
    *out_data = malloc(g_last_img_size);
    if(!*out_data) {
        pthread_mutex_unlock(&g_capt_mutex);
        return -1;
    }
    memcpy(*out_data, g_last_img_data, g_last_img_size);
    *out_size = g_last_img_size;
    pthread_mutex_unlock(&g_capt_mutex);
    return 1;
}

static void format_server_labels(long http_status, const char * body,
                                 char * http_text, size_t http_text_size,
                                 char * result_text, size_t result_text_size,
                                 char * part_text, size_t part_text_size,
                                 char * detail_text, size_t detail_text_size)
{
    snprintf(http_text, http_text_size, "HTTP: %ld", http_status);

    int status_value;
    int is_valid;
    char part_name[96] = "-";
    char message[160] = "-";
    double confidence = 0.0;

    int has_status = json_get_int(body, "status", &status_value);
    int has_valid = json_get_bool(body, "is_valid_part", &is_valid);
    int has_part = json_get_string(body, "part_name", part_name, sizeof(part_name));
    int has_message = json_get_string(body, "message", message, sizeof(message));
    int has_conf = json_get_double(body, "confidence", &confidence);

    if(has_status && has_valid) {
        snprintf(result_text, result_text_size, "Result: status=%d, valid=%s", status_value, is_valid ? "yes" : "no");
    }
    else if(has_status) {
        snprintf(result_text, result_text_size, "Result: status=%d", status_value);
    }
    else {
        snprintf(result_text, result_text_size, "Result: unrecognized JSON");
    }

    if(has_part && has_conf) {
        snprintf(part_text, part_text_size, "Part: %s (confidence %.2f)", part_name, confidence);
    }
    else if(has_part) {
        snprintf(part_text, part_text_size, "Part: %s", part_name);
    }
    else {
        snprintf(part_text, part_text_size, "Part: -");
    }

    if(has_message) {
        snprintf(detail_text, detail_text_size, "Detail: %s", message);
    }
    else {
        snprintf(detail_text, detail_text_size, "Detail: %.210s", body ? body : "-");
    }
}

static speed_t baud_to_flag(int baud)
{
    switch(baud) {
        case 9600: return B9600;
        case 19200: return B19200;
        case 38400: return B38400;
        case 57600: return B57600;
        case 115200: return B115200;
        case 230400: return B230400;
        case 460800: return B460800;
        case 921600: return B921600;
        default: return 0;
    }
}

static int open_serial_port(const char * port, int baud)
{
    int fd = open(port, O_RDWR | O_NOCTTY | O_SYNC);
    if(fd < 0) return -1;

    struct termios tty;
    memset(&tty, 0, sizeof(tty));
    if(tcgetattr(fd, &tty) != 0) {
        close(fd);
        return -1;
    }

    speed_t speed = baud_to_flag(baud);
    if(speed == 0) {
        close(fd);
        errno = EINVAL;
        return -1;
    }

    cfsetospeed(&tty, speed);
    cfsetispeed(&tty, speed);

    tty.c_cflag = (tty.c_cflag & ~CSIZE) | CS8;
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    tty.c_lflag = 0;
    tty.c_oflag = 0;
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 2;

    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_cflag &= ~(PARENB | PARODD);
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CRTSCTS;

    if(tcsetattr(fd, TCSANOW, &tty) != 0) {
        close(fd);
        return -1;
    }

    return fd;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static int read_jpeg_frame(int fd, double total_timeout_sec, double idle_timeout_sec, uint8_t ** out_data, size_t * out_size)
{
    const size_t chunk_size = 1024;
    size_t cap = 8192;
    size_t len = 0;
    uint8_t * buffer = malloc(cap);
    if(!buffer) return -1;

    uint64_t start = now_ms();
    uint64_t last_data = start;
    uint64_t total_timeout_ms = (uint64_t)(total_timeout_sec * 1000.0);
    uint64_t idle_timeout_ms = (uint64_t)(idle_timeout_sec * 1000.0);

    while(now_ms() - start < total_timeout_ms) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 150000;

        int rv = select(fd + 1, &set, NULL, NULL, &tv);
        if(rv > 0 && FD_ISSET(fd, &set)) {
            uint8_t chunk[1024];
            ssize_t read_len = read(fd, chunk, chunk_size);
            if(read_len > 0) {
                if(len + (size_t)read_len > cap) {
                    cap = (len + (size_t)read_len) * 2;
                    uint8_t * bigger = realloc(buffer, cap);
                    if(!bigger) {
                        free(buffer);
                        return -1;
                    }
                    buffer = bigger;
                }

                memcpy(buffer + len, chunk, (size_t)read_len);
                len += (size_t)read_len;
                last_data = now_ms();

                size_t soi = SIZE_MAX;
                size_t i;
                for(i = 0; i + 1 < len; i++) {
                    if(buffer[i] == 0xFF && buffer[i + 1] == 0xD8) {
                        soi = i;
                        break;
                    }
                }

                if(soi != SIZE_MAX) {
                    for(i = soi + 2; i + 1 < len; i++) {
                        if(buffer[i] == 0xFF && buffer[i + 1] == 0xD9) {
                            size_t frame_size = (i + 2) - soi;
                            uint8_t * frame = malloc(frame_size);
                            if(!frame) {
                                free(buffer);
                                return -1;
                            }
                            memcpy(frame, buffer + soi, frame_size);
                            free(buffer);
                            *out_data = frame;
                            *out_size = frame_size;
                            return 1;
                        }
                    }
                }
            }
        }
        else if(len > 0 && (now_ms() - last_data) > idle_timeout_ms) {
            break;
        }
    }

    free(buffer);
    return 0;
}

static int capture_image_from_serial(const char * port, int baud, int use_0x01, uint8_t ** out_frame, size_t * out_size)
{
    int fd = open_serial_port(port, baud);
    if(fd < 0) return -1;

    int attempt;
    for(attempt = 1; attempt <= SERIAL_FRAME_RETRIES; attempt++) {
        tcflush(fd, TCIOFLUSH);

        if(use_0x01) {
            const uint8_t cmd1 = 0x01;
            if(write(fd, &cmd1, 1) != 1) continue;
            tcdrain(fd);
        } else {
            const uint8_t cmd0 = 0x00;
            if(write(fd, &cmd0, 1) != 1) continue;
            tcdrain(fd);
        }

        int result = read_jpeg_frame(fd, SERIAL_FRAME_TIMEOUT_SEC, SERIAL_IDLE_TIMEOUT_SEC, out_frame, out_size);
        if(result == 1) {
            close(fd);
            return 1;
        }

        printf("Attempt %d/%d timed out after %.1fs\n", attempt, SERIAL_FRAME_RETRIES, SERIAL_FRAME_TIMEOUT_SEC);
    }

    close(fd);
    return 0;
}

static int post_image(const char * url, int bin_id, const uint8_t * image_data, size_t image_size,
                      long * http_status_out, char * response_body_out, size_t response_body_out_size)
{
    char * b64 = base64_encode(image_data, image_size);
    if(!b64) return -1;

    size_t payload_len = strlen(b64) + 128;
    char * payload = malloc(payload_len);
    if(!payload) {
        free(b64);
        return -1;
    }

    snprintf(payload, payload_len, "{\"bin_id\":%d,\"image_base64\":\"%s\"}", bin_id, b64);

    CURL * curl = curl_easy_init();
    if(!curl) {
        free(payload);
        free(b64);
        return -1;
    }

    struct curl_slist * headers = NULL;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    struct http_buffer response;
    response.data = NULL;
    response.size = 0;

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, API_TIMEOUT_SEC);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode code = curl_easy_perform(curl);
    long status = 0;
    if(code == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    }
    if(http_status_out) *http_status_out = status;

    if(code == CURLE_OK) {
        printf("Server HTTP %ld: %s\n", status, response.data ? response.data : "");
        if(response_body_out && response_body_out_size > 0) {
            snprintf(response_body_out, response_body_out_size, "%s", response.data ? response.data : "");
        }
    }
    else {
        printf("HTTP request failed: %s\n", curl_easy_strerror(code));
        if(response_body_out && response_body_out_size > 0) {
            snprintf(response_body_out, response_body_out_size, "request failed: %s", curl_easy_strerror(code));
        }
    }

    free(response.data);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    free(payload);
    free(b64);

    return (code == CURLE_OK) ? 1 : 0;
}

void * scanner_thread(void * arg)
{
    (void)arg;
    bool use_first_path = true;

    while(1) {
        vision_action_t current_action = ACTION_NONE;

        pthread_mutex_lock(&g_capt_mutex);
        while(g_trigger_action == ACTION_NONE) {
            pthread_cond_wait(&g_capt_cond, &g_capt_mutex);
        }
        current_action = g_trigger_action;
        g_trigger_action = ACTION_NONE;
        pthread_mutex_unlock(&g_capt_mutex);

        if(current_action == ACTION_CAPTURE) {
            update_ui_texts("HTTP: -", "Result: ...", "Part: ...", "Detail: capturing...");

            uint8_t * image = NULL;
            size_t image_size = 0;
            int capture_res = capture_image_from_serial(SERIAL_PORT, SERIAL_BAUD, USE_0X01_COMMAND, &image, &image_size);

            if(capture_res < 0) {
                char detail[256];
                snprintf(detail, sizeof(detail), "Detail: serial error (%s)", strerror(errno));
                update_ui_texts("HTTP: -", "Result: serial fail", "Part: -", detail);
                free(image);
                continue;
            }

            if(capture_res == 0 || !image) {
                update_ui_texts("HTTP: -", "Result: capture timeout", "Part: -", "Detail: no complete JPEG frame");
                free(image);
                continue;
            }

            /* Store globally */
            if(g_last_img_data) free(g_last_img_data);
            g_last_img_data = image;
            g_last_img_size = image_size;

            const char * save_path = use_first_path ? SAVE_IMAGE_PATH_A : SAVE_IMAGE_PATH_B;
            use_first_path = !use_first_path;

            FILE * fp = fopen(save_path, "wb");
            if(fp) {
                fwrite(image, 1, image_size, fp);
                fclose(fp);
                update_image_path(save_path);
            }
            update_ui_texts("HTTP: ready to submit", "Result: captured", "Part: -", "Detail: image captured, press Submit");
        }
        else if(current_action == ACTION_SUBMIT) {
            if(!g_last_img_data) {
                update_ui_texts("HTTP: -", "Result: no image", "Part: -", "Detail: please capture first");
                continue;
            }

            update_ui_texts("HTTP: sending...", NULL, NULL, "Detail: sending to server...");

            long http_status = 0;
            char response_body[512];
            int post_res = 0;

            for(int i = 0; i < POST_RETRIES; i++) {
                if(i > 0) {
                    char retry_msg[64];
                    snprintf(retry_msg, sizeof(retry_msg), "Detail: retrying (%d/%d)...", i + 1, POST_RETRIES);
                    update_ui_texts(NULL, NULL, NULL, retry_msg);
                    usleep(1000 * 1000); // Wait 1s between retries
                }
                
                post_res = post_image(API_URL, BIN_ID, g_last_img_data, g_last_img_size, &http_status, response_body, sizeof(response_body));
                
                if(post_res == 1 && http_status >= 200 && http_status < 300) {
                     break; /* Success */
                }
                /* Continue loop if failed */
            }

            if(post_res == 1 && http_status >= 200 && http_status < 300) {
                char http_text[128];
                char result_text[128];
                char part_text[192];
                char detail_text[256];
                
                /* Store in struct for state machine */
                pthread_mutex_lock(&g_result_mutex);
                parse_response_to_struct(response_body, &g_last_result);
                g_last_result.is_error = false;
                pthread_mutex_unlock(&g_result_mutex);

                format_server_labels(http_status, response_body, http_text, sizeof(http_text),
                                     result_text, sizeof(result_text), part_text, sizeof(part_text),
                                     detail_text, sizeof(detail_text));
                update_ui_texts(http_text, result_text, part_text, detail_text);
            }
            else {
                char detail[256];
                if (post_res == 1) {
                     snprintf(detail, sizeof(detail), "HTTP Error %ld", http_status);
                } else {
                     snprintf(detail, sizeof(detail), "Connection Error");
                }
                
                pthread_mutex_lock(&g_result_mutex);
                memset(&g_last_result, 0, sizeof(vision_result_t));
                g_last_result.ready = true;
                g_last_result.is_error = true;
                snprintf(g_last_result.message, sizeof(g_last_result.message), "%.159s", detail);
                pthread_mutex_unlock(&g_result_mutex);

                update_ui_texts("HTTP: request failed", "Result: request failed", "Part: -", detail);
            }
        }

        /* minimal delay to allow UI updates/cancellation checks if we were looping */
        usleep(LOOP_DELAY_MS * 1000); 
    }

    return NULL;
}
