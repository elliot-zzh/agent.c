#include "msg.h"
#include "user.h"
#include "session.h"
#include "util.h"

#include <curl/curl.h>
#include <cJSON.h>
#include <string.h>

int msg_init(void) {
    CURLcode result = curl_global_init(CURL_GLOBAL_ALL);
    if(result != CURLE_OK) return (int)result;
    return 0;
}

int msg_close(void) {
    curl_global_cleanup();
    return 0;
}

static char* build_body(const Session* session) {
    cJSON* json = build_session(session);

    char* body = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    return body;
}

static size_t write_cb(char* contents, size_t size, size_t nmemb, void* userp) {
    size_t real_size = size * nmemb;
    StrBuf* buf = (StrBuf*)userp;
    int rc = strbuf_require(buf, buf->buf_len + real_size + 1);
    if(rc) return 0;
    memcpy(buf->str, contents, real_size);
    buf->buf_len += real_size;
    buf->str[buf->buf_len] = '\0'; // ensure 0-termination
    return real_size;
}

// return non-zero on failing
static int parse_response(char* contents, Msg* msg, TokenStat* token_stat) {
    char* end;
    cJSON* json = cJSON_ParseWithOpts(contents, &end, 1);
    if(!json || end != contents + strlen(contents)) {
        cJSON_Delete(json);
        return 1;
    }

    // find choices[0].message
    const cJSON* message = find_key(json, "choices");
    message = find_index(message, 0);
    message = find_key(message, "message");
    parse_msg(message, msg);

    // parse token usage stat
    cJSON* usage = find_key(json, "usage");
    if(usage) {
        *token_stat = parse_token_stat(usage);
    }

    cJSON_Delete(json);

    return 0;
}

int msg_send(const Session* session, const Config* config, Msg* msg, TokenStat* token_stat) {
    int return_value = 0;

    if(!config->api_key) return 1;

    CURL* curl;
    CURLcode result;
    curl = curl_easy_init();
    if(!curl) return 1;

    char url[512];
    strcpy(url, config->base_url);
    strcat(url, "v1/chat/completions");

    char api_key_header[512 + 256];
    strcpy(api_key_header, "Authorization: Bearer ");
    strcat(api_key_header, config->api_key);

    // build header
    struct curl_slist* headers = NULL;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, api_key_header);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "libcurl-agent/1.0");

    StrBuf buf = strbuf_create(2048);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void*)(&buf));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);

    // handle possible redirections
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);

    // set timeout
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);

    // set body
    char* json_body = build_body(session);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)strlen(json_body));

    result = curl_easy_perform(curl);
    if(result != CURLE_OK) {
        return_value = 1;
        goto end;
    }

    long status_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
    // TODO: better error handling
    if(status_code != 200) {
        return_value = 1;
        goto end;
    }

    if(parse_response(buf.str, msg, token_stat))
        return_value = 1;

end:
    free(json_body);
    free(buf.str);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    return return_value;
}