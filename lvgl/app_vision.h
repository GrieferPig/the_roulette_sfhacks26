#ifndef APP_VISION_H
#define APP_VISION_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    int status;
    bool is_valid_part;
    char part_name[96];
    char message[160];
    char item_condition[256];
    char item_use_cases[160];
    double confidence;
    bool ready; /* True if result is fresh/available */
    bool is_error; /* True if HTTP or internal error occurred */
} vision_result_t;

void * scanner_thread(void * arg);
void vision_trigger_capture(void);
void vision_trigger_submit(void);

/* Check if a new result is available and consume it */
bool vision_get_result(vision_result_t * out_res);

/* Get last captured image data */
int vision_get_last_image(uint8_t ** out_data, size_t * out_size);

#endif
