#ifndef APP_UTILS_H
#define APP_UTILS_H

#include <stddef.h>
#include <stdint.h>

struct http_buffer {
    char * data;
    size_t size;
};

/* JSON Helpers */
const char * skip_ws(const char * s);
const char * find_json_value(const char * json, const char * key);
int json_get_int(const char * json, const char * key, int * out);
int json_get_bool(const char * json, const char * key, int * out);
int json_get_string(const char * json, const char * key, char * out, size_t out_size);
int json_get_double(const char * json, const char * key, double * out);

/* Base64 */
char * base64_encode(const uint8_t * data, size_t input_len);

/* Curl Callback */
size_t write_cb(void * contents, size_t size, size_t nmemb, void * userp);

/* TTS Request */
void send_tts_request(const char * text);

#endif
