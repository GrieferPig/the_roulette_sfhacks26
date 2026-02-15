#ifndef APP_UI_H
#define APP_UI_H

#include "lvgl/lvgl.h"

#define DISP_HOR_RES 480
#define DISP_VER_RES 320

void create_ui(void);
void update_ui_texts(const char * http_text, const char * result_text,
                     const char * part_text, const char * detail_text);
void update_image_path(const char * image_file);

/* UI Thread Helper */
void ui_update_loop(void);

#endif
