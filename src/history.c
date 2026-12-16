#include "history.h"
#include "session.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// line 1: reasoning_effort
// line 2: number of messages
// followings: one pair of string blocks per message: role, content
// A string block is composed of "<size>\n<raw bytes>\n".
// "-1\n" == a NULL string.
// Only role and content are kept.
// tool_calls, tool_result and token_status are discarded.

static char* read_string(FILE* fp) {
    char line[32];
    if(!fgets(line, sizeof(line), fp)) return NULL;

    long length = strtol(line, NULL, 10);
    if(length < 0) return NULL;

    char* s = (char*)malloc((size_t)length + 1);
    if(s == NULL) return NULL;

    fread(s, 1, length, fp);
    fgetc(fp);  // go to the new line
    s[length] = '\0';
    return s;
}

static void write_string(FILE* fp, const char* s) {
    if(s == NULL) {
        fprintf(fp, "-1\n");
        return;
    }

    size_t len = strlen(s);
    fprintf(fp, "%zu\n", len);
    fwrite(s, 1, len, fp);
    fputc('\n', fp);
}

static const char* role_literal(const char* role) {
    if(!strcmp(role, "system")) return "system";
    if(!strcmp(role, "assistant")) return "assistant";
    if(!strcmp(role, "tool")) return "tool";
    return "user";
}

Session create_history(const char* path, const Config* config) {
    if(path == NULL || config == NULL) return (Session){0};
    // case1 no file;  case2 no config

    Session session = create_session(config);
    session.path = copy_string(path);
    return session;
}

//written only by save_history
Session read_history(const char* path, const Config* config) {
    if(path == NULL || config == NULL) return (Session){0};

    FILE* fp = fopen(path, "rb");
    if(fp == NULL) return create_history(path, config);  // no history, create one

    Session session = create_session(config);
    session.path = copy_string(path);

    char line[256];
    if(!fgets(line, sizeof(line), fp)) {
        fclose(fp);
        return session;
    }
    line[strcspn(line, "\r\n")] = '\0';
    strncpy(session.reasoning_effort, line, sizeof(session.reasoning_effort) - 1);
    session.reasoning_effort[sizeof(session.reasoning_effort) - 1] = '\0';

    int count = 0;
    if(fgets(line, sizeof(line), fp)) count = strtol(line, NULL, 10);

    for(int i = 0; i < count && session.rounds < MAX_MSG_NUM; i++) {
        char* role = read_string(fp);
        if(role == NULL) break;

        Msg* msg = session.msgs + session.rounds;
        memset(msg, 0, sizeof(Msg));
        msg->role = role_literal(role);
        free(role);
        msg->msg = read_string(fp);
        session.rounds++;
    }

    fclose(fp);
    return session;
}

int save_history(const Session* session) {
    if(session == NULL || session->path == NULL) return 1;

    FILE* fp = fopen(session->path, "wb");
    if(fp == NULL) return 1;
    unsigned int count;
    if(session->rounds > 1) count = session->rounds - 1;
    else count = 0;

    fprintf(fp, "%s\n", session->reasoning_effort);
    fprintf(fp, "%u\n", count);
    for(unsigned int i = 0; i < count; i++) {
        write_string(fp, session->msgs[i + 1].role);
        write_string(fp, session->msgs[i + 1].msg);
    }

    return fclose(fp) == 0 ? 0 : 1;
}
