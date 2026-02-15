#include "app_hardware.h"
#include "app_utils.h"
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <fcntl.h>
#include <termios.h>
#include <errno.h>
#include <curl/curl.h>

#define INVENTORY_SERVER "http://142.171.105.183:80"
#define BIN_ID_VAL 1

#define SERVO_SERIAL_PORT "/dev/ttyACM0"
#define SERVO_REST_ANGLE  45
#define SERVO_CAMERA_ANGLE 90
#define SERVO_WAIT_SEC     3

/* Slot-to-angle mapping: slot 1=0, 2=15, 3=30, 4=60, 5=75 */
static const int slot_angles[MAX_SLOTS] = {0, 15, 30, 60, 75};
static int g_servo_fd = -1;
static int g_last_slot = 1; /* Track last slot for relative camera positioning */

static slot_info_t g_slots[MAX_SLOTS] = {0};

/* ---- Servo serial helpers ---- */

static int servo_open(void)
{
    if(g_servo_fd >= 0) return g_servo_fd;

    g_servo_fd = open(SERVO_SERIAL_PORT, O_WRONLY | O_NOCTTY);
    if(g_servo_fd < 0) {
        fprintf(stderr, "[HW] Failed to open servo port %s: %s\n",
                SERVO_SERIAL_PORT, strerror(errno));
        return -1;
    }

    struct termios tty;
    memset(&tty, 0, sizeof(tty));
    if(tcgetattr(g_servo_fd, &tty) != 0) {
        fprintf(stderr, "[HW] tcgetattr failed: %s\n", strerror(errno));
        close(g_servo_fd);
        g_servo_fd = -1;
        return -1;
    }

    cfsetospeed(&tty, B9600);
    cfsetispeed(&tty, B9600);
    tty.c_cflag = (tty.c_cflag & ~CSIZE) | CS8;
    tty.c_cflag &= ~(PARENB | PARODD);
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CRTSCTS;
    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_lflag  = 0;
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    tty.c_oflag  = 0;

    if(tcsetattr(g_servo_fd, TCSANOW, &tty) != 0) {
        fprintf(stderr, "[HW] tcsetattr failed: %s\n", strerror(errno));
        close(g_servo_fd);
        g_servo_fd = -1;
        return -1;
    }

    printf("[HW] Servo serial port %s opened.\n", SERVO_SERIAL_PORT);
    return g_servo_fd;
}

static void servo_send_angle(int angle)
{
    if(angle < 0) angle = 0;
    if(angle > 90) angle = 90;

    int fd = servo_open();
    if(fd < 0) {
        fprintf(stderr, "[HW] Cannot send servo command, serial not available\n");
        return;
    }

    char cmd[8];
    int n = snprintf(cmd, sizeof(cmd), "%d", angle);
    ssize_t written = write(fd, cmd, (size_t)n);
    if(written < 0) {
        fprintf(stderr, "[HW] Failed to write servo command: %s\n", strerror(errno));
    } else {
        printf("[HW] Servo command sent: %d degrees\n", angle);
    }

    /* Wait for servo to reach position */
    sleep(SERVO_WAIT_SEC);
    printf("[HW] Servo wait complete.\n");
}

void hw_init_bin(void)
{
    printf("[HW] Resetting inventory state...\n");
    char reset_cmd[512];
    snprintf(reset_cmd, sizeof(reset_cmd),
             "curl -sS -X POST --connect-timeout 2 --max-time 5 '%s/reset' > /dev/null 2>&1",
             INVENTORY_SERVER);
    int reset_rc = system(reset_cmd);
    if(reset_rc != 0) {
        fprintf(stderr, "[HW] Reset request failed (exit=%d)\n", reset_rc);
    }

    printf("[HW] Checking bin registration for ID %d...\n", BIN_ID_VAL);
    CURL * curl = curl_easy_init();
    if(!curl) return;

    struct http_buffer buffer = {0};
    buffer.data = malloc(1);
    buffer.data[0] = '\0';
    buffer.size = 0;

    char url[256];
    snprintf(url, sizeof(url), "%s/list_bin", INVENTORY_SERVER);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)&buffer);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

    CURLcode res = curl_easy_perform(curl);
    bool registered = false;

    if(res == CURLE_OK) {
        char search_pattern[32];
        snprintf(search_pattern, sizeof(search_pattern), "\"bin_id\":%d", BIN_ID_VAL);
        if(buffer.data && strstr(buffer.data, search_pattern)) {
            registered = true;
            printf("[HW] Bin %d is already registered.\n", BIN_ID_VAL);
        }
    } else {
        fprintf(stderr, "[HW] Failed to fetch bin list: %s\n", curl_easy_strerror(res));
    }

    free(buffer.data);
    curl_easy_cleanup(curl);

    if(!registered) {
        printf("[HW] Bin %d not found. Registering...\n", BIN_ID_VAL);
        curl = curl_easy_init();
        if(curl) {
            struct curl_slist * headers = NULL;
            headers = curl_slist_append(headers, "Content-Type: application/json");

            char payload[256];
            snprintf(payload, sizeof(payload), "{\"bin_id\":%d,\"bin_name\":\"Smart Bin #1\",\"bin_location\":\"Lobby\"}", BIN_ID_VAL);

            snprintf(url, sizeof(url), "%s/register_bin", INVENTORY_SERVER);
            curl_easy_setopt(curl, CURLOPT_URL, url);
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

            res = curl_easy_perform(curl);
            if(res != CURLE_OK) {
                fprintf(stderr, "[HW] Bin registration failed: %s\n", curl_easy_strerror(res));
            } else {
                long code = 0;
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
                printf("[HW] Bin registration response: %ld\n", code);
            }

            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
        }
    }
}

static void send_to_server(const char * endpoint, slot_info_t * info, int slot)
{
    if(!info->image_data || info->image_size == 0) {
        printf("[HW] No image to send for slot %d\n", slot);
        return;
    }

    char * b64 = base64_encode(info->image_data, info->image_size);
    if(!b64) return;

    size_t payload_len = strlen(b64) + 1050;
    char * payload = malloc(payload_len);
    if(!payload) {
        free(b64);
        return;
    }

    snprintf(payload, payload_len, 
        "{\"bin_id\":%d,\"bin_slot\":%d,\"item_name\":\"%s\",\"item_condition\":\"%s\",\"item_use_cases\":\"%s\",\"image\":\"data:image/jpeg;base64,%s\"}",
        BIN_ID_VAL, slot, info->item_name, info->item_condition, info->item_use_cases, b64);

    CURL * curl = curl_easy_init();
    if(curl) {
        struct curl_slist * headers = NULL;
        headers = curl_slist_append(headers, "Content-Type: application/json");

        char url[256];
        snprintf(url, sizeof(url), "%s%s", INVENTORY_SERVER, endpoint);

        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

        CURLcode res = curl_easy_perform(curl);
        if(res != CURLE_OK) {
            fprintf(stderr, "[HW] Inventory sync failed: %s\n", curl_easy_strerror(res));
        } else {
            long http_code = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
            if(http_code >= 400) {
                fprintf(stderr, "[HW] Inventory sync (%s) failed: %ld\n", endpoint, http_code);
            }
            else {
                printf("[HW] Inventory sync (%s) success: %ld\n", endpoint, http_code);
            }
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }

    free(payload);
    free(b64);
}

void hw_servo_init(void)
{
    printf("[HW] Initialising servo to resting position (%d deg)...\n", SERVO_REST_ANGLE);
    servo_send_angle(SERVO_REST_ANGLE);
}

void hw_servo_rest(void)
{
    printf("[HW] Returning servo to resting position (%d deg)...\n", SERVO_REST_ANGLE);
    servo_send_angle(SERVO_REST_ANGLE);
}

void hw_rotate_servo(int slot)
{
    int angle;
    if(slot == CAMERA_POS) {
        /* Camera position is +15 degrees of the target slot degree, wrapping at 90 */
        int base_angle = slot_angles[g_last_slot - 1];
        angle = base_angle + 15;
        if(angle > 90) angle -= 90;
        printf("[HW] Rotating servo to CAMERA position for slot %d (base %d, result %d deg)...\n",
               g_last_slot, base_angle, angle);
    } else if(slot >= 1 && slot <= MAX_SLOTS) {
        g_last_slot = slot;
        angle = slot_angles[slot - 1];
        printf("[HW] Rotating servo to slot %d (%d deg)...\n", slot, angle);
    } else {
        fprintf(stderr, "[HW] Invalid slot %d for servo rotation\n", slot);
        return;
    }
    servo_send_angle(angle);
    printf("[HW] Servo rotation to slot %d complete.\n", slot);
}

bool hw_is_bin_full(void)
{
    for(int i = 0; i < MAX_SLOTS; i++) {
        if(!g_slots[i].occupied) return false;
    }
    return true;
}

int hw_get_free_slot(void)
{
    for(int i = 0; i < MAX_SLOTS; i++) {
        if(!g_slots[i].occupied) {
            printf("[HW] Checking for free slot... found %d\n", i + 1);
            return i + 1;
        }
    }
    printf("[HW] No free slots available!\n");
    return -1;
}

bool hw_get_slot_info(int slot, slot_info_t * out_info)
{
    int idx = slot - 1;
    if(idx < 0 || idx >= MAX_SLOTS) return false;
    if(out_info) *out_info = g_slots[idx];
    return true;
}

void hw_set_slot_item(int slot, const char * name, const char * cond, const char * use_cases, uint8_t * img, size_t img_sz)
{
    int idx = slot - 1;
    if(idx < 0 || idx >= MAX_SLOTS) {
        if(img) free(img);
        return;
    }
    
    if(g_slots[idx].image_data) free(g_slots[idx].image_data);

    g_slots[idx].occupied = true;
    snprintf(g_slots[idx].item_name, sizeof(g_slots[idx].item_name), "%s", (name && name[0]) ? name : "Unknown");
    snprintf(g_slots[idx].item_condition, sizeof(g_slots[idx].item_condition), "%s", (cond && cond[0]) ? cond : "Unknown");
    snprintf(g_slots[idx].item_use_cases, sizeof(g_slots[idx].item_use_cases), "%s", (use_cases && use_cases[0]) ? use_cases : "None");
    
    g_slots[idx].image_data = img;
    g_slots[idx].image_size = img_sz;

    send_to_server("/add", &g_slots[idx], slot);
}

void hw_clear_slot(int slot)
{
    int idx = slot - 1;
    if(idx < 0 || idx >= MAX_SLOTS) return;
    if(!g_slots[idx].occupied) return;

    send_to_server("/remove", &g_slots[idx], slot);

    g_slots[idx].occupied = false;
    memset(g_slots[idx].item_name, 0, sizeof(g_slots[idx].item_name));
    memset(g_slots[idx].item_condition, 0, sizeof(g_slots[idx].item_condition));
    memset(g_slots[idx].item_use_cases, 0, sizeof(g_slots[idx].item_use_cases));
    if(g_slots[idx].image_data) {
        free(g_slots[idx].image_data);
        g_slots[idx].image_data = NULL;
    }
    g_slots[idx].image_size = 0;
}
