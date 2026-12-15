#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <cJSON.h>

#define VERSION "v0.1.0"

// return a heap copy of src; caller must free it
// return NULL when src is NULL or allocation fails
char* copy_string(const char* src);

// remove all whitespace at the start and the end of the string
// in-place op
char* trim(char* str);

// return NULL if not found
const cJSON* find_key(const cJSON* node, const char* key);
const cJSON* find_index(const cJSON* node, size_t idx);

const char* get_home_path(void);

typedef struct StrBuf {
    char* str;
    size_t buf_size; // full capacity
    size_t buf_len; // space taken. '\0' not included
} StrBuf;

StrBuf strbuf_create(size_t init_size);
int strbuf_expand(StrBuf* buf);
// ensure capacity >= expected
// if already satisfied do nothing
// expected length does not include the trailing '\0'
// return non-zero if failing
int strbuf_require(StrBuf* buf, size_t expected);
// require + strcat
int strbuf_append(StrBuf* buf, const char* s);
// compact the buffer
void strbuf_compact(StrBuf* buf);

#if defined(__APPLE__) || defined(__linux__)
#define POSIX
#endif

#ifdef _WIN32
wchar_t* utf8_to_wide(const char* utf8, int* len);
#endif

#endif
