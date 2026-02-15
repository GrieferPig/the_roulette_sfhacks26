#include "app_ui.h"
#include "app_vision.h"
#include "app_hardware.h"
#include "app_utils.h"
#include <unistd.h>
#include <stdio.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "lvgl/src/draw/lv_image_decoder.h"
#include "lvgl/src/draw/lv_image_decoder_private.h"
#include "lvgl/src/draw/lv_draw_buf.h"
#include "lvgl/src/libs/tiny_ttf/lv_tiny_ttf.h"

#define COLOR_PRIMARY       lv_color_hex(0x68AF3F)
#define COLOR_SECONDARY     lv_color_hex(0x3F68AF)
#define COLOR_COMPLEMENTARY lv_color_hex(0xA0AF3F)
#define COLOR_NEUTRAL       lv_color_hex(0x7F7F7F)
#define HEADER_HEIGHT       70

/* --- App States --- */
typedef enum {
    STATE_START_MENU,
    
    /* Dispose Path (A) */
    STATE_DISPOSE_INIT,          /* Startup logic: get slot, rotate servo */
    STATE_DISPOSE_PLACE_ITEM,    /* Prompt user to place item */
    STATE_DISPOSE_CHECKING,      /* Moving to camera, Capturing, Analyzing */
    STATE_DISPOSE_RESULT,        /* Show result */
    STATE_DISPOSE_RECLAIM,       /* Not E-Waste: Return item */

    /* Dispose Final */
    STATE_DISPOSE_FINALIZE,      /* Closing lid, API send, Thank you */

    /* Claim Path */
    STATE_CLAIM_SELECT,          /* Select Slot */
    STATE_CLAIM_PROCESSING,      /* Dispensing */
    STATE_CLAIM_DONE,            /* Dispensed, waiting for user */
    
    STATE_ERROR                  /* Something went wrong */
} app_state_t;

static app_state_t g_current_state = STATE_START_MENU;
static int g_selected_slot = 0; /* To track 'a' or claimed slot */

/* --- UI Objects --- */
static lv_obj_t * g_scr = NULL;
static lv_obj_t * g_header = NULL;
static lv_obj_t * g_header_label = NULL;
static lv_obj_t * g_header_info_box = NULL;
static lv_obj_t * g_image_obj = NULL;
static lv_obj_t * g_controls_cont = NULL; /* Container for right-side controls */
static lv_obj_t * g_status_label = NULL;  /* Global status label */

/* --- Shared Data (from Vision) --- */
static char g_image_path[64] = "";
static char g_last_error_msg[160] = "";
static char g_last_item_name[64] = "";
static char g_last_item_condition[256] = "";
static char g_last_item_use_cases[160] = "";
static int g_last_rotated_slot = 0;
static bool g_image_dirty = false;
static pthread_mutex_t g_ui_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint8_t * g_ocra_font_data = NULL;
static size_t g_ocra_font_size = 0;
static lv_font_t * g_font_small = NULL;
static lv_font_t * g_font_medium = NULL;
static lv_font_t * g_font_large = NULL;
static int g_claim_slots[MAX_SLOTS] = {0};
static int g_claim_slot_count = 0;
static int g_claim_page = 0;
static char g_claim_preview_paths[MAX_SLOTS][64] = {{0}};
static char g_claim_preview_src[MAX_SLOTS][80] = {{0}};
static bool g_claim_tts_announced = false;

/* --- Helpers --- */
static void build_controls(void);
static void switch_state(app_state_t new_state);
static void collect_claim_slots(void);
static void build_claim_cards(void);
static bool write_slot_preview_file(int slot, const slot_info_t * info);

static const lv_font_t * ui_font_small(void)
{
    return g_font_small ? g_font_small : LV_FONT_DEFAULT;
}

static const lv_font_t * ui_font_medium(void)
{
    return g_font_medium ? g_font_medium : LV_FONT_DEFAULT;
}

static const lv_font_t * ui_font_large(void)
{
    return g_font_large ? g_font_large : LV_FONT_DEFAULT;
}

static bool load_font_file(const char * path)
{
    FILE * f = fopen(path, "rb");
    if(!f) return false;

    if(fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }

    long sz = ftell(f);
    if(sz <= 0) {
        fclose(f);
        return false;
    }

    if(fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }

    uint8_t * data = malloc((size_t)sz);
    if(!data) {
        fclose(f);
        return false;
    }

    size_t n = fread(data, 1, (size_t)sz, f);
    fclose(f);
    if(n != (size_t)sz) {
        free(data);
        return false;
    }

    g_ocra_font_data = data;
    g_ocra_font_size = (size_t)sz;
    return true;
}

static void init_ui_fonts(void)
{
#if LV_USE_TINY_TTF
    const char * paths[] = {"OCRAEXT.TTF", "../OCRAEXT.TTF"};

    for(size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        if(load_font_file(paths[i])) break;
    }

    if(g_ocra_font_data && g_ocra_font_size > 0) {
        g_font_small = lv_tiny_ttf_create_data(g_ocra_font_data, g_ocra_font_size, 14);
        g_font_medium = lv_tiny_ttf_create_data(g_ocra_font_data, g_ocra_font_size, 20);
        g_font_large = lv_tiny_ttf_create_data(g_ocra_font_data, g_ocra_font_size, 24);
    }
#endif
}

static void util_add_two_line_dots(lv_obj_t * parent, const char * txt)
{
    lv_obj_t * lbl = lv_label_create(parent);
    lv_label_set_text(lbl, txt);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);

    lv_coord_t width = lv_obj_get_content_width(parent) - 16;
    if(width < 180) width = 180;
    lv_obj_set_width(lbl, width);

    int32_t line_h = lv_font_get_line_height(ui_font_small());
    lv_obj_set_height(lbl, line_h * 2 + 4);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(lbl, ui_font_small(), 0);
}

/* --- Legacy UI Update (called by app_vision) --- */
void update_ui_texts(const char * http_text, const char * result_text,
                     const char * part_text, const char * detail_text)
{
    /* Update status label safely from main thread context usually, 
       but here we assume LVGL lock or async call if called from bg thread.
       Note: app_vision calls this from thread. LVGL calls must be locked or dispatched.
       However, previous code did this and main logic handled it via mutex?
       Previous code: g_http_text was mutex protected, ui_update_loop applied it.
       We should replicate that safe mechanism or use lv_async_call.
       For now, let's just ignore thread safety for the status label or rely on LVGL lock if enabled.
       But better: store message and let ui_update_loop apply it.
    */
    if(detail_text) {
        printf("[Status] %s\n", detail_text);
         /* Ideally write to a shared buffer */
    }
}

void update_image_path(const char * image_file)
{
    pthread_mutex_lock(&g_ui_mutex);
    snprintf(g_image_path, sizeof(g_image_path), "A:%s", image_file);
    g_image_dirty = true;
    pthread_mutex_unlock(&g_ui_mutex);
}

/* --- Image Downscaling Logic (Kept same) --- */
static lv_draw_buf_t * g_resized_buf = NULL;
static uint8_t * g_resized_data = NULL;
static size_t g_resized_alloc = 0;
static uint8_t * g_fullimg = NULL;
static size_t g_fullimg_alloc = 0;

static void downscale_and_update(const char * path)
{
    lv_image_header_t hdr;
    if(lv_image_decoder_get_info(path, &hdr) != LV_RESULT_OK) return;

    uint32_t src_w = hdr.w;
    uint32_t src_h = hdr.h;
    uint32_t src_stride = src_w * 3;

    struct _lv_image_decoder_dsc_t dsc;
    memset(&dsc, 0, sizeof(dsc));
    if(lv_image_decoder_open((lv_image_decoder_dsc_t *)&dsc, path, NULL) != LV_RESULT_OK) return;

    size_t full_size = (size_t)src_stride * src_h;
    if(g_fullimg_alloc < full_size) {
        free(g_fullimg);
        g_fullimg = malloc(full_size);
        g_fullimg_alloc = g_fullimg ? full_size : 0;
    }
    if(!g_fullimg) {
        lv_image_decoder_close((lv_image_decoder_dsc_t *)&dsc);
        return;
    }
    memset(g_fullimg, 0, full_size);

    lv_area_t full_area = {0, 0, (int32_t)src_w - 1, (int32_t)src_h - 1};
    lv_area_t dec_area = {LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN};

    while(lv_image_decoder_get_area((lv_image_decoder_dsc_t *)&dsc, &full_area, &dec_area) == LV_RESULT_OK) {
        if(!dsc.decoded || !dsc.decoded->data) continue;
        int32_t aw = dec_area.x2 - dec_area.x1 + 1;
        int32_t ah = dec_area.y2 - dec_area.y1 + 1;
        uint32_t dec_stride = dsc.decoded->header.stride;

        for(int32_t y = 0; y < ah; y++) {
            int32_t dy = dec_area.y1 + y;
            int32_t dx = dec_area.x1;
            if(dy < 0 || dy >= (int32_t)src_h || dx < 0) continue;
            uint32_t cpw = (uint32_t)aw;
            if(dx + (int32_t)cpw > (int32_t)src_w) cpw = src_w - dx;
            memcpy(g_fullimg + dy * src_stride + dx * 3, dsc.decoded->data + y * dec_stride, cpw * 3);
        }
        if(dec_area.y2 >= (int32_t)src_h - 1 && dec_area.x2 >= (int32_t)src_w - 1) break;
    }
    lv_image_decoder_close((lv_image_decoder_dsc_t *)&dsc);

    uint32_t dst_w = 240;
    uint32_t dst_h = (src_h * dst_w) / src_w;
    if(dst_h == 0) dst_h = 1;
    size_t data_size = (size_t)dst_w * dst_h * 2;

    if(g_resized_alloc < data_size) {
        free(g_resized_data);
        g_resized_data = malloc(data_size);
        g_resized_alloc = g_resized_data ? data_size : 0;
    }
    if(!g_resized_data) return;

    uint16_t * dst_px = (uint16_t *)g_resized_data;
    for(uint32_t y = 0; y < dst_h; y++) {
        uint32_t sy = (y * src_h) / dst_h;
        const uint8_t * src_row = g_fullimg + sy * src_stride;
        for(uint32_t x = 0; x < dst_w; x++) {
            uint32_t sx = (x * src_w) / dst_w;
            const uint8_t * sp = src_row + sx * 3;
            uint8_t r = sp[0], g = sp[1], b = sp[2];
            dst_px[y * dst_w + x] = ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3);
        }
    }

    if(!g_resized_buf) g_resized_buf = malloc(sizeof(lv_draw_buf_t));
    lv_draw_buf_init(g_resized_buf, dst_w, dst_h, LV_COLOR_FORMAT_RGB565, dst_w * 2, g_resized_data, data_size);
    lv_image_set_src(g_image_obj, g_resized_buf);
}

/* --- State Machine Logic --- */

static void util_add_btn(lv_obj_t * parent, const char * txt, lv_event_cb_t cb, void * user_data)
{
    lv_obj_t * btn = lv_button_create(parent);
    lv_obj_set_width(btn, 180);
    lv_obj_set_height(btn, 60);
    lv_obj_set_style_bg_color(btn, COLOR_SECONDARY, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, 0, 0);
    
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    
    lv_obj_t * lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, ui_font_medium(), 0);
    lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
    lv_obj_center(lbl);
}

static void util_add_btn_compact(lv_obj_t * parent, const char * txt, lv_event_cb_t cb, void * user_data)
{
    lv_obj_t * btn = lv_button_create(parent);
    lv_obj_set_width(btn, 150);
    lv_obj_set_height(btn, 44);
    lv_obj_set_style_bg_color(btn, COLOR_SECONDARY, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, 0, 0);

    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t * lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, ui_font_small(), 0);
    lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
    lv_obj_center(lbl);
}

static void util_add_prompt(lv_obj_t * parent, const char * txt)
{
    lv_obj_t * lbl = lv_label_create(parent);
    lv_label_set_text(lbl, txt);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
    lv_coord_t prompt_w = lv_obj_get_content_width(parent) - 16;
    if(prompt_w < 180) prompt_w = 180;
    lv_obj_set_width(lbl, prompt_w);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(lbl, ui_font_medium(), 0);
}

static void util_add_prompt_small(lv_obj_t * parent, const char * txt)
{
    lv_obj_t * lbl = lv_label_create(parent);
    lv_label_set_text(lbl, txt);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
    lv_coord_t prompt_w = lv_obj_get_content_width(parent) - 16;
    if(prompt_w < 180) prompt_w = 180;
    lv_obj_set_width(lbl, prompt_w);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(lbl, ui_font_small(), 0);
}

static void on_btn_dispose(lv_event_t * e) { switch_state(STATE_DISPOSE_INIT); }
static void on_btn_claim(lv_event_t * e)   { switch_state(STATE_CLAIM_SELECT); }

static void on_btn_place_done(lv_event_t * e) {
    /* User clicked Done after placing item */
    switch_state(STATE_DISPOSE_CHECKING);
}

static void on_btn_reclaim_done(lv_event_t * e) {
     switch_state(STATE_START_MENU);
}

static void on_btn_retry(lv_event_t * e) { switch_state(STATE_DISPOSE_CHECKING); }

static void on_btn_reclaim(lv_event_t * e) { switch_state(STATE_DISPOSE_RECLAIM); }

static void on_btn_correct(lv_event_t * e) { switch_state(STATE_DISPOSE_FINALIZE); }

static void on_btn_claim_slot(lv_event_t * e) {
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    g_selected_slot = slot;
    /* Flowchart: rotateServo(slot); sendItemTakenRequest(); */
    switch_state(STATE_CLAIM_PROCESSING);
}

static void on_btn_done_claim(lv_event_t * e) { switch_state(STATE_START_MENU); }

static void on_btn_claim_prev(lv_event_t * e)
{
    (void)e;
    if(g_claim_page > 0) {
        g_claim_page--;
        build_controls();
    }
}

static void on_btn_claim_next(lv_event_t * e)
{
    (void)e;
    int max_page = (g_claim_slot_count - 1) / 2;
    if(g_claim_page < max_page) {
        g_claim_page++;
        build_controls();
    }
}

static bool write_slot_preview_file(int slot, const slot_info_t * info)
{
    if(!info || !info->image_data || info->image_size == 0) return false;

    snprintf(g_claim_preview_paths[slot - 1], sizeof(g_claim_preview_paths[slot - 1]), "claim_slot_%d.jpg", slot);
    snprintf(g_claim_preview_src[slot - 1], sizeof(g_claim_preview_src[slot - 1]), "A:%s", g_claim_preview_paths[slot - 1]);
    FILE * f = fopen(g_claim_preview_paths[slot - 1], "wb");
    if(!f) return false;

    size_t written = fwrite(info->image_data, 1, info->image_size, f);
    fclose(f);
    return written == info->image_size;
}

static void collect_claim_slots(void)
{
    g_claim_slot_count = 0;
    for(int i = 1; i <= MAX_SLOTS; i++) {
        slot_info_t info;
        if(hw_get_slot_info(i, &info) && info.occupied) {
            g_claim_slots[g_claim_slot_count++] = i;
            write_slot_preview_file(i, &info);
        }
    }

    int max_page = (g_claim_slot_count > 0) ? (g_claim_slot_count - 1) / 2 : 0;
    if(g_claim_page > max_page) g_claim_page = max_page;
}

static void build_claim_cards(void)
{
    if(g_claim_slot_count == 0) {
        util_add_prompt_small(g_controls_cont, "No items available");
        return;
    }

    util_add_prompt_small(g_controls_cont, "Select item to claim");

    lv_obj_t * nav = lv_obj_create(g_controls_cont);
    lv_obj_set_size(nav, lv_obj_get_content_width(g_controls_cont) - 8, 42);
    lv_obj_set_style_bg_opa(nav, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(nav, 0, 0);
    lv_obj_set_style_pad_all(nav, 0, 0);
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(nav, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(nav, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(nav, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * prev_btn = lv_button_create(nav);
    lv_obj_set_size(prev_btn, 70, 36);
    lv_obj_set_style_bg_color(prev_btn, COLOR_SECONDARY, 0);
    lv_obj_set_style_radius(prev_btn, 0, 0);
    lv_obj_add_event_cb(prev_btn, on_btn_claim_prev, LV_EVENT_CLICKED, NULL);
    lv_obj_t * prev_lbl = lv_label_create(prev_btn);
    lv_label_set_text(prev_lbl, "Prev");
    lv_obj_set_style_text_font(prev_lbl, ui_font_small(), 0);
    lv_obj_set_style_text_color(prev_lbl, lv_color_white(), 0);
    lv_obj_center(prev_lbl);

    int max_page = (g_claim_slot_count > 0) ? (g_claim_slot_count - 1) / 2 : 0;
    lv_obj_t * page_lbl = lv_label_create(nav);
    lv_label_set_text_fmt(page_lbl, "%d / %d", g_claim_page + 1, max_page + 1);
    lv_obj_set_style_text_font(page_lbl, ui_font_small(), 0);
    lv_obj_set_style_text_color(page_lbl, lv_color_white(), 0);

    lv_obj_t * next_btn = lv_button_create(nav);
    lv_obj_set_size(next_btn, 70, 36);
    lv_obj_set_style_bg_color(next_btn, COLOR_SECONDARY, 0);
    lv_obj_set_style_radius(next_btn, 0, 0);
    lv_obj_add_event_cb(next_btn, on_btn_claim_next, LV_EVENT_CLICKED, NULL);
    lv_obj_t * next_lbl = lv_label_create(next_btn);
    lv_label_set_text(next_lbl, "Next");
    lv_obj_set_style_text_font(next_lbl, ui_font_small(), 0);
    lv_obj_set_style_text_color(next_lbl, lv_color_white(), 0);
    lv_obj_center(next_lbl);

    if(g_claim_page == 0) lv_obj_add_state(prev_btn, LV_STATE_DISABLED);
    if(g_claim_page >= max_page) lv_obj_add_state(next_btn, LV_STATE_DISABLED);

    lv_obj_t * cards = lv_obj_create(g_controls_cont);
    lv_obj_set_size(cards, lv_obj_get_content_width(g_controls_cont) - 8, 188);
    lv_obj_set_style_bg_opa(cards, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cards, 0, 0);
    lv_obj_set_style_pad_all(cards, 0, 0);
    lv_obj_set_style_pad_column(cards, 8, 0);
    lv_obj_set_flex_flow(cards, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cards, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scrollbar_mode(cards, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(cards, LV_OBJ_FLAG_SCROLLABLE);

    int start = g_claim_page * 2;
    int end = start + 2;
    if(end > g_claim_slot_count) end = g_claim_slot_count;

    for(int i = start; i < end; i++) {
        int slot = g_claim_slots[i];
        slot_info_t info;
        if(!hw_get_slot_info(slot, &info)) continue;

        lv_obj_t * card = lv_obj_create(cards);
        lv_obj_set_size(card, 228, 182);
        lv_obj_set_style_bg_color(card, COLOR_SECONDARY, 0);
        lv_obj_set_style_radius(card, 0, 0);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_pad_all(card, 6, 0);
        lv_obj_set_style_pad_row(card, 4, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t * img_box = lv_obj_create(card);
        lv_obj_set_size(img_box, 210, 72);
        lv_obj_set_style_bg_color(img_box, COLOR_NEUTRAL, 0);
        lv_obj_set_style_border_width(img_box, 0, 0);
        lv_obj_set_style_radius(img_box, 0, 0);
        lv_obj_set_style_pad_all(img_box, 0, 0);
        lv_obj_set_scrollbar_mode(img_box, LV_SCROLLBAR_MODE_OFF);
        lv_obj_remove_flag(img_box, LV_OBJ_FLAG_SCROLLABLE);

        bool image_ok = false;
        if(g_claim_preview_paths[slot - 1][0]) {
            lv_obj_t * img = lv_image_create(img_box);
            lv_image_set_src(img, g_claim_preview_src[slot - 1]);
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
            lv_obj_set_size(img, 210, 72);
            image_ok = true;
        }

        if(!image_ok) {
            lv_obj_t * no_img = lv_label_create(img_box);
            lv_label_set_text(no_img, "No Image");
            lv_obj_set_style_text_font(no_img, ui_font_small(), 0);
            lv_obj_set_style_text_color(no_img, lv_color_white(), 0);
            lv_obj_center(no_img);
        }

        lv_obj_t * name_lbl = lv_label_create(card);
        lv_label_set_text(name_lbl, info.item_name[0] ? info.item_name : "Unknown");
        lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name_lbl, 210);
        int32_t lh = lv_font_get_line_height(ui_font_small());
        lv_obj_set_height(name_lbl, lh * 2 + 4);
        lv_obj_set_style_text_align(name_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(name_lbl, ui_font_small(), 0);
        lv_obj_set_style_text_color(name_lbl, lv_color_white(), 0);

        lv_obj_t * slot_lbl = lv_label_create(card);
        lv_label_set_text_fmt(slot_lbl, "slot: %d", slot);
        lv_obj_set_style_text_font(slot_lbl, ui_font_small(), 0);
        lv_obj_set_style_text_color(slot_lbl, lv_color_white(), 0);

        util_add_btn_compact(card, "Claim", on_btn_claim_slot, (void *)(intptr_t)slot);
    }

}

static void update_header_info(void)
{
    if(!g_header_info_box) return;
    
    int cnt = 0;
    for(int i = 1; i <= MAX_SLOTS; i++) {
        slot_info_t info;
        if(hw_get_slot_info(i, &info) && info.occupied) {
            cnt++;
        }
    }

    lv_obj_t * lbl = lv_obj_get_child(g_header_info_box, 0);
    if(lbl) {
        lv_label_set_text_fmt(lbl, "bin  : 1\nitems: %d", cnt);
    }
}

static void update_layout(void)
{
    /* Show image only in CHECKING and RESULT states */
    bool show_image = (g_current_state == STATE_DISPOSE_CHECKING || 
                       g_current_state == STATE_DISPOSE_RESULT);
    
    int content_h = DISP_VER_RES - HEADER_HEIGHT;
    int content_y = HEADER_HEIGHT;

    if(show_image && g_image_obj && g_controls_cont) {
        lv_obj_clear_flag(g_image_obj, LV_OBJ_FLAG_HIDDEN);
        
        /* If we are just starting to check, clear any old image */
        if(g_current_state == STATE_DISPOSE_CHECKING) {
             lv_image_set_src(g_image_obj, NULL);
        }

        // Image on left
        lv_obj_set_pos(g_image_obj, 0, content_y);
        lv_obj_set_size(g_image_obj, DISP_HOR_RES / 2, content_h);

        // Controls on right
        lv_obj_set_pos(g_controls_cont, DISP_HOR_RES / 2, content_y);
        lv_obj_set_size(g_controls_cont, DISP_HOR_RES / 2, content_h);
        
    } else if (g_image_obj && g_controls_cont) {
        lv_obj_add_flag(g_image_obj, LV_OBJ_FLAG_HIDDEN);
        
        // Full width controls
        lv_obj_set_pos(g_controls_cont, 0, content_y);
        lv_obj_set_size(g_controls_cont, DISP_HOR_RES, content_h);
    }
}

static void build_controls(void)
{
    update_layout();
    lv_obj_clean(g_controls_cont);
    lv_obj_set_flex_flow(g_controls_cont, LV_FLEX_FLOW_COLUMN); /* Default to Column */
    lv_obj_set_style_pad_row(g_controls_cont, 8, 0);
    g_status_label = NULL;

    /* Use a helper buffer for formatted strings */
    char buf[128];

    switch(g_current_state) {
        case STATE_START_MENU:
            update_header_info();

            if(g_status_label) {
                lv_obj_del(g_status_label);
                g_status_label = NULL;
            }
            
            /* Horizontal layout for start menu buttons */
            lv_obj_set_flex_flow(g_controls_cont, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_all(g_controls_cont, 8, 0);
            lv_obj_set_style_pad_column(g_controls_cont, 8, 0);

            /* Larger Dispose Button */
            {
                lv_obj_t * btn = lv_button_create(g_controls_cont);
                lv_obj_set_size(btn, 228, 232);
                lv_obj_set_style_bg_color(btn, COLOR_SECONDARY, 0);
                lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
                lv_obj_set_style_radius(btn, 0, 0);
                lv_obj_add_event_cb(btn, on_btn_dispose, LV_EVENT_CLICKED, NULL);
                
                lv_obj_t * lbl = lv_label_create(btn);
                lv_label_set_text(lbl, "Dispose");
                lv_obj_set_style_text_font(lbl, ui_font_large(), 0);
                lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
                lv_obj_center(lbl);
            }

            /* Larger Claim Button */
            {
                lv_obj_t * btn = lv_button_create(g_controls_cont);
                lv_obj_set_size(btn, 228, 232);
                 lv_obj_set_style_bg_color(btn, COLOR_SECONDARY, 0);
                 lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
                 lv_obj_set_style_radius(btn, 0, 0);
                 lv_obj_add_event_cb(btn, on_btn_claim, LV_EVENT_CLICKED, NULL);
                
                lv_obj_t * lbl = lv_label_create(btn);
                lv_label_set_text(lbl, "Claim");
                lv_obj_set_style_text_font(lbl, ui_font_large(), 0);
                lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
                lv_obj_center(lbl);
            }
            break;

        case STATE_DISPOSE_INIT:
               util_add_prompt(g_controls_cont, "Finding free slot...");
             break;

        case STATE_DISPOSE_PLACE_ITEM:
            snprintf(buf, sizeof(buf), "Put item in slot %d", g_selected_slot);
            util_add_prompt(g_controls_cont, buf);
            util_add_btn(g_controls_cont, "Done", on_btn_place_done, NULL);
            lv_obj_set_style_pad_row(g_controls_cont, 8, 0);
            send_tts_request("Please dispose your item.");
            break;

        case STATE_DISPOSE_CHECKING:
            util_add_prompt(g_controls_cont, "Checking item...");
            break;

        case STATE_DISPOSE_RESULT:
            /* Populated in handle_vision_result logic */
            break;
            
        case STATE_DISPOSE_RECLAIM:
             util_add_prompt(g_controls_cont, "Reclaim your item");
             util_add_btn(g_controls_cont, "Done", on_btn_reclaim_done, NULL);
             break;

        case STATE_DISPOSE_FINALIZE:
            util_add_prompt(g_controls_cont, "Thank you!");
            if(g_last_rotated_slot > 0) {
                char slot_buf[64];
                snprintf(slot_buf, sizeof(slot_buf), "Rotated slot: %d", g_last_rotated_slot);
                util_add_prompt_small(g_controls_cont, slot_buf);
            } else {
                util_add_prompt_small(g_controls_cont, "Rotated slot: N/A");
            }
            break;

        case STATE_CLAIM_SELECT:
            collect_claim_slots();
            if(!g_claim_tts_announced) {
                if(g_claim_slot_count == 0) {
                    send_tts_request("No items available to claim.");
                }
                else {
                    send_tts_request("Please select an item to claim.");
                }
                g_claim_tts_announced = true;
            }
            build_claim_cards();
            break;

        case STATE_CLAIM_PROCESSING:
            util_add_prompt(g_controls_cont, "Dispensing...");
            break;

        case STATE_CLAIM_DONE:
            util_add_prompt(g_controls_cont, "Please take item.");
            util_add_btn(g_controls_cont, "Done", on_btn_done_claim, NULL);
            break;

        case STATE_ERROR:
             util_add_prompt(g_controls_cont, "Something went wrong");
             util_add_prompt(g_controls_cont, g_last_error_msg);
             util_add_btn(g_controls_cont, "Back", on_btn_done_claim, NULL);
             break;
    }
}

static void switch_state(app_state_t new_state)
{
    if(new_state != STATE_CLAIM_SELECT) {
        g_claim_tts_announced = false;
    }
    g_current_state = new_state;
    build_controls();
}

static void handle_vision_result(void)
{
    vision_result_t res;
    if(vision_get_result(&res)) {
        if(g_current_state == STATE_DISPOSE_CHECKING) {
            
            if(res.is_error) {
                snprintf(g_last_error_msg, sizeof(g_last_error_msg), "%s", res.message);
                switch_state(STATE_ERROR);
                return;
            }

            g_current_state = STATE_DISPOSE_RESULT;
            update_layout();
            lv_obj_clean(g_controls_cont);

            if(!res.is_valid_part) {
                 util_add_prompt(g_controls_cont, "Not E-Waste");
                  send_tts_request("This item is not e-waste.");
                 
                 /* Optional: Add message "Msg: ..." */
                 
                 util_add_btn(g_controls_cont, "Retry", on_btn_retry, NULL);
                 util_add_btn(g_controls_cont, "Reclaim", on_btn_reclaim, NULL);
            } else {
                 lv_obj_set_style_pad_row(g_controls_cont, 6, 0);
                 util_add_prompt_small(g_controls_cont, "Check Details:");

                  char part_buf[128];
                  snprintf(part_buf, sizeof(part_buf), "Part: %s", res.part_name);
                util_add_prompt_small(g_controls_cont, part_buf);

                  char cond_buf[128];
                  snprintf(cond_buf, sizeof(cond_buf), "Cond: %s",
                         (res.item_condition[0]) ? res.item_condition : "Unknown");
                  util_add_two_line_dots(g_controls_cont, cond_buf);

                  char use_buf[224];
                  snprintf(use_buf, sizeof(use_buf), "Use: %s",
                         (res.item_use_cases[0]) ? res.item_use_cases : "None");
                  util_add_two_line_dots(g_controls_cont, use_buf);
                 
                 /* Store item name for when lid is closed */
                 snprintf(g_last_item_name, sizeof(g_last_item_name), "%s", res.part_name);
                 snprintf(g_last_item_condition, sizeof(g_last_item_condition), "%s", res.item_condition);
                 snprintf(g_last_item_use_cases, sizeof(g_last_item_use_cases), "%s", res.item_use_cases);

                 util_add_btn_compact(g_controls_cont, "Correct", on_btn_correct, NULL);
                 util_add_btn_compact(g_controls_cont, "Retry", on_btn_retry, NULL);
                 
                 /* TTS confirmation request */
                 char tts_buf[200];
                 snprintf(tts_buf, sizeof(tts_buf), "Are these details correct for %s?", res.part_name);
                 send_tts_request(tts_buf);
            }
        }
    }
}
static void on_btn_exit(lv_event_t * e)
{
    if(g_current_state != STATE_START_MENU) {
        switch_state(STATE_START_MENU);
    }
}

void create_ui(void)
{
    init_ui_fonts();

    g_scr = lv_scr_act();
    lv_obj_set_style_bg_color(g_scr, COLOR_NEUTRAL, 0);
    lv_obj_set_style_text_font(g_scr, ui_font_medium(), 0);

    /* --- Header --- */
    g_header = lv_obj_create(g_scr);
    lv_obj_set_size(g_header, DISP_HOR_RES, HEADER_HEIGHT);
    lv_obj_set_pos(g_header, 0, 0);
    lv_obj_set_style_bg_color(g_header, COLOR_PRIMARY, 0);
    lv_obj_set_style_bg_opa(g_header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_header, 0, 0);
    lv_obj_set_style_radius(g_header, 0, 0);
    lv_obj_remove_flag(g_header, LV_OBJ_FLAG_SCROLLABLE);

    /* Title: "the roulette_" */
    g_header_label = lv_label_create(g_header);
    lv_label_set_text(g_header_label, "the\nroulette_");
    lv_obj_set_style_text_color(g_header_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(g_header_label, ui_font_large(), 0);
    lv_obj_align(g_header_label, LV_ALIGN_LEFT_MID, 20, 0);

    /* Info Box: "bin : 1 items : 3" */
    g_header_info_box = lv_obj_create(g_header);
    lv_obj_set_size(g_header_info_box, 140, 50);
    lv_obj_align(g_header_info_box, LV_ALIGN_RIGHT_MID, -68, 0);
    lv_obj_set_style_bg_color(g_header_info_box, COLOR_COMPLEMENTARY, 0);
    lv_obj_set_style_border_width(g_header_info_box, 0, 0);
    lv_obj_set_style_radius(g_header_info_box, 0, 0);
    lv_obj_set_scrollbar_mode(g_header_info_box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(g_header_info_box, LV_OBJ_FLAG_SCROLLABLE);
    
    // Simple Shadow/Detail for box (optional, based on image)
    // Box shadow
    lv_obj_set_style_shadow_width(g_header_info_box, 0, 0);

    lv_obj_t * info_lbl = lv_label_create(g_header_info_box);
    lv_label_set_text(info_lbl, "bin  : 1\nitems: 3");
    lv_obj_set_style_text_font(info_lbl, ui_font_small(), 0);
    lv_obj_set_style_text_color(info_lbl, lv_color_white(), 0);
    lv_obj_center(info_lbl);


    /* --- Content Area --- */
    g_image_obj = lv_image_create(g_scr);
    /* Pos/Size set in update_layout */
    lv_image_set_inner_align(g_image_obj, LV_IMAGE_ALIGN_CENTER);
    
    g_controls_cont = lv_obj_create(g_scr);
    /* Pos/Size set in update_layout */
    
    lv_obj_set_style_bg_color(g_controls_cont, COLOR_NEUTRAL, 0);
    lv_obj_set_style_bg_opa(g_controls_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_controls_cont, 0, 0);
    lv_obj_set_style_radius(g_controls_cont, 0, 0);
    lv_obj_set_scrollbar_mode(g_controls_cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(g_controls_cont, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_set_flex_flow(g_controls_cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(g_controls_cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(g_controls_cont, 20, 0); /* Space between buttons */

    /* Persistent Home Button */
    lv_obj_t * btn_exit = lv_button_create(g_scr);
    lv_obj_set_size(btn_exit, 56, 40);
    lv_obj_align_to(btn_exit, g_header_info_box, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
    lv_obj_add_event_cb(btn_exit, on_btn_exit, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn_exit, COLOR_COMPLEMENTARY, 0);
    lv_obj_set_style_bg_opa(btn_exit, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn_exit, 0, 0);
    lv_obj_set_style_radius(btn_exit, 0, 0);
    lv_obj_set_style_shadow_width(btn_exit, 0, 0);

    lv_obj_t * lbl_exit = lv_label_create(btn_exit);
    lv_label_set_text(lbl_exit, "Home");
    lv_obj_set_style_text_color(lbl_exit, lv_color_white(), 0);
    lv_obj_set_style_text_font(lbl_exit, ui_font_small(), 0);
    lv_obj_center(lbl_exit);

    build_controls();
}

static bool g_capture_done = false;
static int g_async_timer_ticks = 0;

void ui_update_loop(void)
{
    /* Image Update Logic */
    char image_copy[64];
    bool image_dirty = false;
    pthread_mutex_lock(&g_ui_mutex);
    snprintf(image_copy, sizeof(image_copy), "%s", g_image_path);
    image_dirty = g_image_dirty;
    g_image_dirty = false;
    pthread_mutex_unlock(&g_ui_mutex);

    static char last_image[64] = "";
    if(image_copy[0] != '\0' && (image_dirty || strcmp(image_copy, last_image) != 0)) {
        downscale_and_update(image_copy);
        snprintf(last_image, sizeof(last_image), "%s", image_copy);

        /* Auto-submit after capture if we are in CHECKING state */
        /* Currently using g_capture_done to signify we triggered capture */
        
        if(g_current_state == STATE_DISPOSE_CHECKING) {
             /* Capture arrived */
             vision_trigger_submit();
        }
    }

    if(g_current_state == STATE_DISPOSE_CHECKING) {
        handle_vision_result();
    } else {
        g_capture_done = false;
    }

    /* Async State Logic */
    /* STATE_DISPOSE_INIT: Startup logic */
    if (g_current_state == STATE_DISPOSE_INIT) {
        if(++g_async_timer_ticks > 2) {
             g_selected_slot = hw_get_free_slot();
             if(g_selected_slot < 0) {
                 /* Bin is full - give TTS and visual feedback */
                 send_tts_request("The bin is full. Cannot accept more items.");
                 snprintf(g_last_error_msg, sizeof(g_last_error_msg),
                          "All %d slots are occupied.", MAX_SLOTS);
                 g_async_timer_ticks = 0;
                 switch_state(STATE_ERROR);
             } else {
                 hw_rotate_servo(g_selected_slot); /* Move to loading pos */
                 g_last_rotated_slot = g_selected_slot;
                 g_async_timer_ticks = 0;
                 switch_state(STATE_DISPOSE_PLACE_ITEM);
             }
        }
    }
    /* STATE_DISPOSE_CHECKING: Rotate to camera -> Capture -> Submit */
    else if (g_current_state == STATE_DISPOSE_CHECKING) {
         if(!g_capture_done && ++g_async_timer_ticks > 2) {
             hw_rotate_servo(CAMERA_POS);
             
             /* 2. Capture */
             vision_trigger_capture();
             g_capture_done = true; /* Mark we triggered it */
             g_async_timer_ticks = 0;
         }
         /* Note: vision thread will auto-submit after capture, then result comes back */
         /* We need to ensure text updates don't break logic. */
    }
    else if (g_current_state == STATE_DISPOSE_FINALIZE) {
        if(++g_async_timer_ticks > 5) {
            uint8_t * img = NULL;
            size_t sz = 0;
            vision_get_last_image(&img, &sz);

            hw_set_slot_item(g_selected_slot, g_last_item_name, g_last_item_condition, g_last_item_use_cases, img, sz);
            printf("[NET] Sending Item Added Request...\n");
            usleep(500000);

            /* Return servo to resting position */
            hw_servo_rest();

            char tts_slot_buf[96];
            snprintf(tts_slot_buf, sizeof(tts_slot_buf), "Thank you. Item stored in slot %d.", g_selected_slot);
            send_tts_request(tts_slot_buf);
            
            g_async_timer_ticks = 0;
            switch_state(STATE_START_MENU);
        }
    }
    else if (g_current_state == STATE_DISPOSE_RECLAIM) {
         hw_rotate_servo(g_selected_slot); /* Move to slot so user can reclaim */
         hw_clear_slot(g_selected_slot);
         hw_servo_rest(); /* Return to resting position */
    }
    else if (g_current_state == STATE_CLAIM_PROCESSING) {
         if(++g_async_timer_ticks > 5) {
            hw_rotate_servo(g_selected_slot); /* Rotate to claimed slot */
            hw_clear_slot(g_selected_slot);
            printf("[NET] Sending Item Taken Request...\n");
            send_tts_request("Please take your item.");
            hw_servo_rest(); /* Return to resting position */
            g_async_timer_ticks = 0;
            switch_state(STATE_CLAIM_DONE);
        }
    }
    else {
        g_async_timer_ticks = 0;
    }
}