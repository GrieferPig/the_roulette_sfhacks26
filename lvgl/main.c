#include "lvgl/lvgl.h"
#include <curl/curl.h>
#include <unistd.h>
#include <stdio.h>
#include <pthread.h>

#include "hal_init.h"
#include "app_ui.h"
#include "app_vision.h"
#include "app_hardware.h"

int main(void)
{
    lv_init();
    curl_global_init(CURL_GLOBAL_DEFAULT);

    hal_init();
    hw_init_bin();
    hw_servo_init();
    create_ui();

    pthread_t worker;
    if(pthread_create(&worker, NULL, scanner_thread, NULL) != 0) {
        perror("Failed to create scanner thread");
        return 1;
    }
    pthread_detach(worker);

    printf("LVGL running. Press Ctrl+C to exit.\n");

    while(1) {
        /* Periodically process UI updates from the other thread */
        ui_update_loop();

        lv_timer_handler();
        usleep(5000);
        lv_tick_inc(5);
    }

    curl_global_cleanup();
    return 0;
}
