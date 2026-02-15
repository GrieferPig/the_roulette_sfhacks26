#ifndef APP_HARDWARE_H
#define APP_HARDWARE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define CAMERA_POS 99 /* Logical ID for camera position (mapped to 90 degrees) */
#define MAX_SLOTS 5

typedef struct {
    bool occupied;
    char item_name[64];
    char item_condition[256];
    char item_use_cases[160];
    uint8_t * image_data;
    size_t image_size;
} slot_info_t;

void hw_init_bin(void);
void hw_servo_init(void);
void hw_rotate_servo(int slot);
void hw_servo_rest(void);
bool hw_is_bin_full(void);
int hw_get_free_slot(void);
bool hw_get_slot_info(int slot, slot_info_t * out_info);
void hw_set_slot_item(int slot, const char * name, const char * cond, const char * use_cases, uint8_t * img, size_t img_sz);
void hw_clear_slot(int slot);

#endif
