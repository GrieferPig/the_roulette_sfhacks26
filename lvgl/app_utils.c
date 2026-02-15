#include "app_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char * skip_ws(const char * s)
{
    while(s && (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')) s++;
    return s;
}

const char * find_json_value(const char * json, const char * key)
{
    if(!json || !key) return NULL;
    char needle[96];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char * pos = strstr(json, needle);
    if(!pos) return NULL;
    pos = strchr(pos, ':');
    if(!pos) return NULL;
    return skip_ws(pos + 1);
}

int json_get_int(const char * json, const char * key, int * out)
{
    const char * v = find_json_value(json, key);
    if(!v) return 0;
    char * end = NULL;
    long parsed = strtol(v, &end, 10);
    if(end == v) return 0;
    *out = (int)parsed;
    return 1;
}

int json_get_bool(const char * json, const char * key, int * out)
{
    const char * v = find_json_value(json, key);
    if(!v) return 0;
    if(strncmp(v, "true", 4) == 0) {
        *out = 1;
        return 1;
    }
    if(strncmp(v, "false", 5) == 0) {
        *out = 0;
        return 1;
    }
    if(*v == '1') {
        *out = 1;
        return 1;
    }
    if(*v == '0') {
        *out = 0;
        return 1;
    }
    return 0;
}

int json_get_string(const char * json, const char * key, char * out, size_t out_size)
{
    const char * v = find_json_value(json, key);
    if(!v || *v != '"') return 0;
    v++;

    size_t j = 0;
    int escaped = 0;
    while(*v && j + 1 < out_size) {
        if(!escaped && *v == '"') break;
        if(!escaped && *v == '\\') {
            escaped = 1;
            v++;
            continue;
        }
        out[j++] = *v;
        escaped = 0;
        v++;
    }
    out[j] = '\0';
    return j > 0;
}

int json_get_double(const char * json, const char * key, double * out)
{
    const char * v = find_json_value(json, key);
    if(!v) return 0;
    char * end = NULL;
    double parsed = strtod(v, &end);
    if(end == v) return 0;
    *out = parsed;
    return 1;
}

char * base64_encode(const uint8_t * data, size_t input_len)
{
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t output_len = 4 * ((input_len + 2) / 3);
    char * out = malloc(output_len + 1);
    if(!out) return NULL;

    size_t in_i = 0;
    size_t out_i = 0;
    while(in_i < input_len) {
        uint32_t octet_a = in_i < input_len ? data[in_i++] : 0;
        uint32_t octet_b = in_i < input_len ? data[in_i++] : 0;
        uint32_t octet_c = in_i < input_len ? data[in_i++] : 0;
        uint32_t triple = (octet_a << 16) | (octet_b << 8) | octet_c;

        out[out_i++] = table[(triple >> 18) & 0x3F];
        out[out_i++] = table[(triple >> 12) & 0x3F];
        out[out_i++] = table[(triple >> 6) & 0x3F];
        out[out_i++] = table[triple & 0x3F];
    }

    size_t mod = input_len % 3;
    if(mod > 0) out[output_len - 1] = '=';
    if(mod == 1) out[output_len - 2] = '=';
    out[output_len] = '\0';
    return out;
}

size_t write_cb(void * contents, size_t size, size_t nmemb, void * userp)
{
    size_t total = size * nmemb;
    struct http_buffer * buffer = (struct http_buffer *)userp;

    char * next = realloc(buffer->data, buffer->size + total + 1);
    if(!next) return 0;

    buffer->data = next;
    memcpy(buffer->data + buffer->size, contents, total);
    buffer->size += total;
    buffer->data[buffer->size] = '\0';
    return total;
}

void send_tts_request(const char * text)
{
    if(!text || !text[0]) return;
    
    /* Naive escape for double quotes and removing single quotes for shell safety */
    char escaped[512];
    int j = 0;
    for(int i = 0; text[i] && j < 510; i++) {
        if(text[i] == '"') {
             escaped[j++] = '\\';
             escaped[j++] = '"';
        } else if(text[i] != '\'') {
             escaped[j++] = text[i];
        }
    }
    escaped[j] = '\0';

    char cmd[1024];
    /* Using --max-time 30 as requested for long timeout, and & for non-blocking UI */
    snprintf(cmd, sizeof(cmd), 
        "curl -X POST \"http://localhost:8000/tts\" "
        "-H \"Content-Type: application/json\" "
        "-d '{\"text\": \"%s\"}' "
        "--connect-timeout 5 --max-time 30 > /dev/null 2>&1 &", 
        escaped);
        
    system(cmd);
}
