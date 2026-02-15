#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_camera.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/uart.h"

#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27

#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5

#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22

#define FLASH_LED_GPIO_NUM 4
#define UART_BAUD_RATE 460800

#define FLASH_LED_LEDC_TIMER LEDC_TIMER_1
#define FLASH_LED_LEDC_MODE LEDC_LOW_SPEED_MODE
#define FLASH_LED_LEDC_CHANNEL LEDC_CHANNEL_1
#define FLASH_LED_LEDC_RES LEDC_TIMER_13_BIT
#define FLASH_LED_DUTY_50_PERCENT (8192 / 4) // 50% duty cycle for 13-bit resolution

static uint8_t *last_jpeg_frame = NULL;
static size_t last_jpeg_frame_len = 0;

static bool store_latest_frame(void)
{
    camera_fb_t *frame_buffer = esp_camera_fb_get();
    if (frame_buffer == NULL)
    {
        return false;
    }

    uint8_t *frame_copy = (uint8_t *)heap_caps_malloc(frame_buffer->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (frame_copy == NULL)
    {
        frame_copy = (uint8_t *)malloc(frame_buffer->len);
    }

    if (frame_copy != NULL)
    {
        memcpy(frame_copy, frame_buffer->buf, frame_buffer->len);
        free(last_jpeg_frame);
        last_jpeg_frame = frame_copy;
        last_jpeg_frame_len = frame_buffer->len;

        esp_camera_fb_return(frame_buffer);
        return true;
    }

    esp_camera_fb_return(frame_buffer);

    return false;
}

static bool capture_three_times_use_last(void)
{
    bool third_capture_ok = false;

    for (int capture_index = 0; capture_index < 3; ++capture_index)
    {
        bool capture_ok = store_latest_frame();
        if (capture_index == 2)
        {
            third_capture_ok = capture_ok;
        }
    }

    return third_capture_ok;
}

static void init_uart0_binary_rx(void)
{
    const uart_config_t uart_cfg = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    uart_param_config(UART_NUM_0, &uart_cfg);
    uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
}

void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_NONE);

    gpio_config_t camera_power_gpio = {
        .pin_bit_mask = 1ULL << PWDN_GPIO_NUM,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    gpio_config(&camera_power_gpio);
    gpio_set_level(PWDN_GPIO_NUM, 0);

    // Configure LEDC for Flash LED (5000Hz, 13-bit)
    ledc_timer_config_t ledc_timer = {
        .speed_mode = FLASH_LED_LEDC_MODE,
        .timer_num = FLASH_LED_LEDC_TIMER,
        .duty_resolution = FLASH_LED_LEDC_RES,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK};
    ledc_timer_config(&ledc_timer);

    ledc_channel_config_t ledc_channel = {
        .speed_mode = FLASH_LED_LEDC_MODE,
        .channel = FLASH_LED_LEDC_CHANNEL,
        .timer_sel = FLASH_LED_LEDC_TIMER,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = FLASH_LED_GPIO_NUM,
        .duty = 0, // Start with 0% duty cycle
        .hpoint = 0};
    ledc_channel_config(&ledc_channel);

    init_uart0_binary_rx();

    camera_config_t config = {
        .pin_pwdn = PWDN_GPIO_NUM,
        .pin_reset = RESET_GPIO_NUM,
        .pin_xclk = XCLK_GPIO_NUM,
        .pin_sccb_sda = SIOD_GPIO_NUM,
        .pin_sccb_scl = SIOC_GPIO_NUM,

        .pin_d7 = Y9_GPIO_NUM,
        .pin_d6 = Y8_GPIO_NUM,
        .pin_d5 = Y7_GPIO_NUM,
        .pin_d4 = Y6_GPIO_NUM,
        .pin_d3 = Y5_GPIO_NUM,
        .pin_d2 = Y4_GPIO_NUM,
        .pin_d1 = Y3_GPIO_NUM,
        .pin_d0 = Y2_GPIO_NUM,
        .pin_vsync = VSYNC_GPIO_NUM,
        .pin_href = HREF_GPIO_NUM,
        .pin_pclk = PCLK_GPIO_NUM,

        .xclk_freq_hz = 20000000,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,

        .pixel_format = PIXFORMAT_JPEG,
        .frame_size = FRAMESIZE_VGA,
        .jpeg_quality = 15,
        .fb_count = 2,
        .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
    };

    esp_err_t ret = esp_camera_init(&config);
    if (ret != ESP_OK)
    {
        return;
    }

    ret = esp_camera_set_psram_mode(true);
    if (ret != ESP_OK)
    {
        return;
    }

    while (1)
    {
        uint8_t command = 0;
        int bytes_read = uart_read_bytes(UART_NUM_0, &command, 1, pdMS_TO_TICKS(10));

        if (bytes_read == 1)
        {
            if (command == 0x00)
            {
                if (capture_three_times_use_last() && last_jpeg_frame != NULL && last_jpeg_frame_len > 0)
                {
                    uart_write_bytes(UART_NUM_0, (const char *)last_jpeg_frame, last_jpeg_frame_len);
                }
            }
            else if (command == 0x01)
            {
                // Set flash to 50% brightness
                ledc_set_duty(FLASH_LED_LEDC_MODE, FLASH_LED_LEDC_CHANNEL, FLASH_LED_DUTY_50_PERCENT);
                ledc_update_duty(FLASH_LED_LEDC_MODE, FLASH_LED_LEDC_CHANNEL);

                // Allow some time for the camera exposure to adjust to the light
                vTaskDelay(pdMS_TO_TICKS(150));

                if (capture_three_times_use_last() && last_jpeg_frame != NULL && last_jpeg_frame_len > 0)
                {
                    uart_write_bytes(UART_NUM_0, (const char *)last_jpeg_frame, last_jpeg_frame_len);
                }

                // Turn off flash
                ledc_set_duty(FLASH_LED_LEDC_MODE, FLASH_LED_LEDC_CHANNEL, 0);
                ledc_update_duty(FLASH_LED_LEDC_MODE, FLASH_LED_LEDC_CHANNEL);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}