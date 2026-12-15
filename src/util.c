#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <cJSON.h>
#include <ctype.h>

char* copy_string(const char* src) {
    if(!src) return NULL;
    char* dst = malloc(strlen(src) + 1);
    if(!dst) return NULL;
    strcpy(dst, src);
    return dst;
}

char* trim(char* str) {
    char* start = str;
    if(!*start) return start;
    while(isspace((unsigned char)*start)) ++start;
    char* end = str + strlen(str) - 1;
    while(end > start && isspace((unsigned char)*end)) --end;
    end[1] = '\0';
    memmove(str, start, end - start + 2);
    return str;
}

const cJSON* find_key(const cJSON* node, const char* key) {
    if(!node) return NULL;
    // we assume *node is an Object
    for(cJSON* i = node->child; i; i = i->next) {
        if(!strcmp(i->string, key)) return i;
    }
    return NULL;
}

const cJSON* find_index(const cJSON* node, size_t idx) {
    if(!node) return NULL;
    node = node->child;
    for(size_t i = 0; node && i < idx; i++) node = node->next;
    return node;
}

#ifdef POSIX
#include <unistd.h>
#include <pwd.h>
const char* get_home_path(void) {
    const char* home = getenv("HOME");
    if(home) return home;
    return getpwuid(getuid())->pw_dir;
}
#elif defined(_WIN32)
#include <windows.h>
const char* get_home_path() {
    return getenv("USERPROFILE");
}

wchar_t* utf8_to_wide(const char* utf8, int* len) {
    // extract length for malloc
    int len_ = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, NULL, 0);
    if(len_ == 0) return NULL;
    wchar_t* wide = malloc(sizeof(wchar_t) * len_);
    if(!wide) return NULL;
    if(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, wide, len_) == 0) {
        free(wide);
        return NULL;
    }
    if(len) *len = len_;
    return wide;
}
#endif

StrBuf strbuf_create(size_t init_size) {
    StrBuf res = {
        .str = malloc(init_size),
        .buf_size = init_size,
        .buf_len = 0,
    };
    res.str[0] = '\0';
    return res;
}
int strbuf_expand(StrBuf* buf) {
    size_t size = buf->buf_size * 2;
    char* ptr = realloc(buf->str, size);
    if(!ptr) return -1;
    buf->str = ptr;
    buf->buf_size = size;
    return 0;
}
int strbuf_require(StrBuf* buf, size_t expected) {
    if(expected + 1 <= buf->buf_size) return 0;
    size_t size = buf->buf_size * 2;
    while(expected + 1 > size) size *= 2;
    char* ptr = realloc(buf->str, size);
    if(!ptr) return -1;
    buf->str = ptr;
    buf->buf_size = size;
    return 0;
}
int strbuf_append(StrBuf* buf, const char* s) {
    size_t s_len = strlen(s);
    int rc = strbuf_require(buf, s_len + buf->buf_len);
    if(rc) return rc;
    memcpy(buf->str + buf->buf_len, s, s_len + 1);
    buf->buf_len += s_len;
    return 0;
}
void strbuf_compact(StrBuf* buf) {
    buf->buf_size = buf->buf_len + 1;
    buf->str = realloc(buf->str, buf->buf_size);
}
