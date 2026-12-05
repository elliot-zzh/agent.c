#include "term.h"
#include "util.h"
#include "user.h"
#include "session.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

const char* greeting_msg = "agent.c " VERSION "\n"
    "type `/help` to print user manual\n"
    "type `/new` to start a brand-new session\n"
    "type `/quit` or `/exit` to exit the app\n"
    "type `/thinking` to check the thinking level\n"
    "type `/model` to check the current model\n"
    "type `/thinking enabled` to turn on thinking\n"
    "type `/thinking disabled` to turn off thinking\n"
    "type `/thinking high` to set reasoning efforts to `high`\n"
    "type `/model model-id` to change the model used in this session\n"
    "type `/status` to inspect context information\n";

int term_loop(int argc, char** argv) {
    const char* config_path = NULL;
    const char* history_path = NULL;
    for(size_t i = 1; i < argc; ++i) {
        if(!strcmp(argv[i], "-c") || !strcmp(argv[i], "--config")) {
            if(i + 1 >= argc) {
                printf("error: missing value for argument `-c` or `--config`\n");
                return -1;
            }
            config_path = argv[++i];
        } else if(!strcmp(argv[i], "-r") || !strcmp(argv[i], "--resume")) {
            if(i + 1 >= argc) {
                printf("error: missing value for argument `-r` or `--resume`\n");
                return -1;
            }
            history_path = argv[++i];
        } else if(!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            // TODO: print help message
            return 0;
        } else if(!strcmp(argv[i], "-v") || !strcmp(argv[i], "--version")) {
            printf("%s\n", VERSION);
            return 0;
        } else {
            printf("warning: unknown argument `%s`. skipped\n", argv[i]);
        }
    }
    if(!config_path) {
        printf("error: must specify a config file via `-c` or `--config`\n");
        return -1;
    }
    printf("%s", greeting_msg);
    Config config = read_config(config_path);
    Session session = {0};
    if(history_path) {
        session = read_session(history_path);
    } else {
        session = create_session(&config);
    }
    char* input = NULL;
    while(1) {
        printf("> ");
        free(input);
        StrBuf buf = strbuf_create(1024);
        int c; // EOF == -1
        while((c = fgetc(stdin)) != '\n' && c != EOF) {
            strbuf_require(&buf, buf.buf_len + 2);
            buf.str[buf.buf_len++] = (char)c;
        }
        buf.str[buf.buf_len] = '\0';
        strbuf_compact(&buf);
        input = buf.str;
        if(c == EOF) goto end;
        if(!strcmp(input, "/help")) {
            // TODO: print help message
        } else if(!strcmp(input, "/new")) {
            free_session(session);
            session = create_session(&config);
        } else if(!strncmp(input, "/new", 4) && is_whitespace(input[4])) {
            printf("--- session switched ---\n");
            free_session(session);
            char* path = input + 4;
            while(is_whitespace(*path)) ++path;
            session = read_session(path);
        } else if(!strcmp(input, "/thinking")) {
            if(!session.thinking) printf("thinking: disabled\n");
            else printf("thinking: enabled; effort: %s\n", session.reasoning_effort);
        } else if(!strcmp(input, "/thinking enabled")) {
            thinking_on(&session);
        } else if(!strcmp(input, "/thinking disabled")) {
            thinking_off(&session);
        } else if(!strncmp(input, "/thinking", 9) && is_whitespace(input[9])) {
            char* level = input + 9;
            while(is_whitespace(*level)) ++level;
            strncpy(session.reasoning_effort, level, 7);
            session.reasoning_effort[7] = '\0';
        } else if(!strcmp(input, "/model")) {
            printf("model: %s\n", session.model);
        } else if(!strncmp(input, "/model", 6) && is_whitespace(input[6])) {
            if(strlen(input) == 6)
                printf("error: missing argument for `/model`\n");
            else {
                char* model_id = input + 6;
                while(is_whitespace(*model_id)) ++model_id;
                free(session.model);
                session.model = copy_string(model_id);
            }
        } else if(!strcmp(input, "/quit") || !strcmp(input, "/exit")) {
            goto end;
        } else if(!strcmp(input, "/status")) {
            printf("tokens: %.1fk; cache hit: %.1f%%\n", (float)session.token_stat.total_tokens / 1000, session.token_stat.cache_hit_rate * 100);
        } else {
            add_msg(&session, input);
        }
    }
end:
    free(input);
    free_session(session);
    free_config(config);
    return 0;
}