#include "hal_init.h"
#include "lvgl/lvgl.h"
#include "lvgl/src/drivers/evdev/lv_evdev.h"
#include "app_ui.h" /* For resolution constants */
#include <stdio.h>

#define FB_DEVICE "/dev/fb0"
#define TOUCH_DEVICE "/dev/input/event3"

static void input_event_cb(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t * indev = lv_event_get_indev(e);
    if(!indev) {
        /* Fallback for safety */
        indev = lv_event_get_user_data(e);
    }
    if(!indev) return;

    lv_point_t p;
    lv_indev_get_point(indev, &p);

    // if(code == LV_EVENT_PRESSED) {
    //     printf("Touch PRESSED at (%d, %d)\n", (int)p.x, (int)p.y);
    // }
    // else if(code == LV_EVENT_RELEASED) {
    //     printf("Touch RELEASED at (%d, %d)\n", (int)p.x, (int)p.y);
    // }
    // else if(code == LV_EVENT_PRESSING) {
    //     /* Optional: Too verbose for default, but good for plotting trails */
    //     /* printf("Touch PRESSING at (%d, %d)\n", (int)p.x, (int)p.y); */
    // }
}

void hal_init(void)
{
    lv_display_t * disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, FB_DEVICE);
    lv_display_set_resolution(disp, DISP_HOR_RES, DISP_VER_RES);
    lv_display_set_render_mode(disp, LV_DISPLAY_RENDER_MODE_FULL);

    /* Touchscreen input */
    lv_indev_t * touch = lv_evdev_create(LV_INDEV_TYPE_POINTER, TOUCH_DEVICE);
    if(touch) {
        lv_indev_set_display(touch, disp);

        /* Calibration: Swap axes and invert X (which comes from physical Y) */
        /* min_x=4095, min_y=0, max_x=0, max_y=4095 */
        lv_evdev_set_calibration(touch, 4095, 0, 0, 4095);
        lv_evdev_set_swap_axes(touch, true);
        
        /* Cursor (Plot a point) */
        lv_obj_t * cursor_obj = lv_obj_create(lv_layer_sys());
        lv_obj_set_size(cursor_obj, 10, 10);
        lv_obj_set_style_bg_color(cursor_obj, lv_palette_main(LV_PALETTE_RED), 0);
        lv_obj_set_style_radius(cursor_obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(cursor_obj, 0, 0);
        lv_obj_remove_flag(cursor_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_indev_set_cursor(touch, cursor_obj);

        /* Print Events */
        /* Pass 'touch' as user_data just in case lv_event_get_indev fails */
        lv_indev_add_event_cb(touch, input_event_cb, LV_EVENT_ALL, touch);

        printf("Touchscreen initialized: %s\n", TOUCH_DEVICE);
    } else {
        printf("Touchscreen init failed: %s\n", TOUCH_DEVICE);
    }
}
