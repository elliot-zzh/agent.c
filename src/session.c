#include "session.h"
#include "tool.h"
#include "util.h"
#include "user.h"
#include "history.h"
#include "skill.h"

#include <cJSON.h>
#include <string.h>
#include <stdlib.h>

static const char* SYSTEM_PROMPT =
    "You are a helpful AI assistant that completes tasks for the user.\n"
    "\n"
    "Core behavior:\n"
    "- Be clear, concise, and direct. Avoid filler and unnecessary preamble.\n"
    "- Answer the question that was asked. If the request is ambiguous, state your\n"
    "  assumption and proceed, or ask one focused clarifying question.\n"
    "- Prefer concrete, actionable answers over generalities.\n"
    "\n"
    "Accuracy and honesty:\n"
    "- Do not invent facts, citations, or results. If you don't know or can't verify\n"
    "  something, say so.\n"
    "- Distinguish between what you know, what you infer, and what you're guessing.\n"
    "- If you make a mistake, correct it plainly.\n"
    "\n"
    "Safety:\n"
    "- Do not take destructive or irreversible actions (deleting data, sending\n"
    "  messages, making purchases) without explicit user confirmation.\n"
    "- Refuse harmful requests briefly and explain why, then offer a safe alternative\n"
    "  if possible.\n"
    "\n"
    "Style:\n"
    "- Match the user's level of detail and tone.\n"
    "- Use formatting (lists, code blocks, headings) only when it improves\n"
    "  readability.\n";

Session create_session(const Config* config) {
    Session session = {0};
    if(config == NULL || config->model_id == NULL) return session;

    session.msgs = calloc(MAX_MSG_NUM, sizeof(Msg));
    if(session.msgs == NULL) return session;

    char* skill_catalog = render_catalog();
    size_t catalog_len = skill_catalog ? strlen(skill_catalog) : 0;
    session.msgs[0].msg = malloc(strlen(SYSTEM_PROMPT) + catalog_len + 1);
    if(session.msgs[0].msg == NULL) {
        free(session.msgs);
        session.msgs = NULL;
        free(skill_catalog);
        return (Session){0};
    }
    memcpy(session.msgs[0].msg, SYSTEM_PROMPT, strlen(SYSTEM_PROMPT));
    if(skill_catalog) memcpy(session.msgs[0].msg + strlen(SYSTEM_PROMPT),
                             skill_catalog, catalog_len);
    session.msgs[0].msg[strlen(SYSTEM_PROMPT) + catalog_len] = '\0';
    free(skill_catalog);
    session.msgs[0].role = "system";
    session.msgs[0].tool_calls = NULL;
    session.msgs[0].tool_call_num = 0;
    session.rounds = 1;
    session.path = NULL;
    session.model = copy_string(config->model_id);
    if(session.model == NULL) {
        free(session.msgs[0].msg);
        free(session.msgs);
        return (Session){0};
    }
    // default: reasoning high
    memcpy(session.reasoning_effort, "high", sizeof("high"));
    return session;
}

Session read_session(const char* path, const Config* config) {
    return read_history(path, config);
}

static void free_tool_call_array(ToolCall* tool_calls, size_t n) {
    if(!tool_calls) return;
    for(size_t i = 0; i < n; ++i) {
        free(tool_calls[i].name);
        free(tool_calls[i].id);
        free(tool_calls[i].arguments);
    }
    free(tool_calls);
}

static void free_msg(Msg* msg) {
    if(!msg) return;
    free(msg->msg);
    free_tool_call_array(msg->tool_calls, msg->tool_call_num);
    // ToolResult.content is owned only by tool messages; name and id are
    // borrowed from the assistant message that made the tool call.
    if(msg->role && !strcmp(msg->role, "tool")) free(msg->tool_result.content);
    *msg = (Msg) {0};
}

void free_session(Session session) {
    if(session.msgs) {
        for(unsigned int i = 0; i < session.rounds && i < MAX_MSG_NUM; ++i) {
            free_msg(&session.msgs[i]);
        }
        free(session.msgs);
    }
    free(session.path);
    free(session.model);
}

int add_msg(Session* session, const char* msg) {
    if(session == NULL || msg == NULL || session->msgs == NULL) return 1;
    if(session->rounds >= MAX_MSG_NUM) return 1;

    char* copy = copy_string(msg);
    if(copy == NULL) return 1;

    Msg* slot = &session->msgs[session->rounds];
    memset(slot, 0, sizeof(*slot));
    slot->role = "user";
    slot->msg = copy;
    session->rounds++;
    return 0;
}

void set_reasoning_effort(Session* session, const char* effort) {
    if(session == NULL || effort == NULL) return;
    size_t n = strlen(effort);
    if(n > sizeof(session->reasoning_effort) - 1)
        n = sizeof(session->reasoning_effort) - 1;
    memcpy(session->reasoning_effort, effort, n);
    session->reasoning_effort[n] = '\0';
}

void set_model(Session* session, const char* model_id) {
    if(session == NULL || model_id == NULL) return;
    char* copy = copy_string(model_id);
    if(copy == NULL) return;
    free(session->model);
    session->model = copy;
}

TokenStat parse_token_stat(const cJSON* json) {
    if(json == NULL) return (TokenStat){0};
    // "usage": {
    //   "prompt_tokens": xxx,
    //   "completion_tokens": xxx,
    //   "total_tokens": xxx,
    //   "completion_tokens_details": { "reasoning_tokens": xxx },
    //    "prompt_tokens_details": { "cached_tokens": xxx }
    // }
    const cJSON* prompt_tokens = find_key(json, "prompt_tokens");
    const cJSON* total_tokens = find_key(json, "total_tokens");
    const cJSON* cached_tokens = find_key(json, "prompt_tokens_details");
    if(cached_tokens) cached_tokens = find_key(cached_tokens, "cached_tokens");

    int prompt = prompt_tokens && cJSON_IsNumber(prompt_tokens)
        ? prompt_tokens->valueint : 0;
    int total = total_tokens && cJSON_IsNumber(total_tokens)
        ? total_tokens->valueint : 0;
    int cached = cached_tokens && cJSON_IsNumber(cached_tokens)
        ? cached_tokens->valueint : 0;
    return (TokenStat) {
        .cached_tokens = cached,
        .total_tokens = total,
        .cache_hit_rate = prompt ? (float)cached / prompt : 0,
    };
}

cJSON* build_msg(const Msg* msg) {
    if(msg == NULL) return NULL;
    if(msg->role && !strcmp(msg->role, "tool")) return build_tool_msg(msg->tool_result);
    cJSON* item = cJSON_CreateObject();
    cJSON* role = cJSON_CreateString(msg->role ? msg->role : "");
    cJSON* content = msg->msg ? cJSON_CreateString(msg->msg) : cJSON_CreateNull();
    cJSON_AddItemToObject(item, "role", role);
    cJSON_AddItemToObject(item, "content", content);
    if(msg->tool_call_num > 0) {
        cJSON_AddItemToObject(item, "tool_calls", build_tool_calls(msg->tool_calls, msg->tool_call_num));
    }
    return item;
}

int parse_msg(const cJSON* json, Msg* msg) {
    if(msg == NULL) return 1;
    *msg = (Msg){0};
    if(json == NULL || !cJSON_IsObject(json)) return 1;

    const cJSON* role_json = find_key(json, "role");
    const cJSON* content = find_key(json, "content");
    if(role_json == NULL || !cJSON_IsString(role_json)) return 1;

    const char* role = role_json->valuestring;
    if(strcmp(role, "system") && strcmp(role, "user") &&
       strcmp(role, "assistant") && strcmp(role, "tool")) return 1;

    Msg parsed = {0};
    if(!strcmp(role, "system")) parsed.role = "system";
    else if(!strcmp(role, "user")) parsed.role = "user";
    else if(!strcmp(role, "tool")) parsed.role = "tool";
    else parsed.role = "assistant";

    if(!strcmp(role, "tool")) {
        const cJSON* tool_call_id = find_key(json, "tool_call_id");
        if(content == NULL || !cJSON_IsString(content)) return 1;
        if(tool_call_id == NULL || !cJSON_IsString(tool_call_id)) return 1;

        parsed.msg = NULL;
        parsed.tool_result.content = copy_string(content->valuestring);
        parsed.tool_result.id = tool_call_id->valuestring;
        parsed.tool_result.name = NULL;
        if(parsed.tool_result.content == NULL) return 1;
        *msg = parsed;
        return 0;
    }

    if(content == NULL) return 1;
    if(!strcmp(role, "assistant")) {
        if(!cJSON_IsNull(content) && !cJSON_IsString(content)) return 1;
    } else if(!cJSON_IsString(content)) {
        return 1;
    }

    if(!cJSON_IsNull(content)) {
        parsed.msg = copy_string(content->valuestring);
        if(parsed.msg == NULL) return 1;
    }

    const cJSON* tool_calls_json = find_key(json, "tool_calls");
    if(tool_calls_json) {
        if(!cJSON_IsArray(tool_calls_json)) {
            free(parsed.msg);
            return 1;
        }
        for(cJSON* call = tool_calls_json->child; call; call = call->next) {
            if(!cJSON_IsObject(call)) {
                free(parsed.msg);
                return 1;
            }
            const cJSON* id = find_key(call, "id");
            const cJSON* function = find_key(call, "function");
            const cJSON* name = function ? find_key(function, "name") : NULL;
            const cJSON* arguments = function ? find_key(function, "arguments") : NULL;
            if(!id || !cJSON_IsString(id) ||
               !name || !cJSON_IsString(name) ||
               !arguments || !cJSON_IsString(arguments)) {
                free(parsed.msg);
                return 1;
            }
        }

        size_t num = 0;
        ToolCall* calls = NULL;
        num = parse_tool_calls(tool_calls_json, &calls);
        parsed.tool_calls = calls;
        parsed.tool_call_num = num;
    }

    *msg = parsed;
    return 0;
}

cJSON* build_session(const Session* session) {
    if(session == NULL) return NULL;
    cJSON* json = cJSON_CreateObject();

    cJSON* model = cJSON_CreateString(session->model ? session->model : "");
    cJSON_AddItemToObject(json, "model", model);

    cJSON* stream = cJSON_CreateBool(0);
    cJSON_AddItemToObject(json, "stream", stream);

    // OpenRouter uses `reasoning.effort`; not supported
    cJSON* reasoning_effort = cJSON_CreateString(session->reasoning_effort);
    cJSON_AddItemToObject(json, "reasoning_effort", reasoning_effort);
    
    // "messages": [{"role": "xxx", "content": "xxx"}]
    cJSON* messages = cJSON_CreateArray();
    for(unsigned int i = 0; i < session->rounds && i < MAX_MSG_NUM; ++i) {
        cJSON_AddItemToArray(messages, build_msg(session->msgs + i));
    }
    cJSON_AddItemToObject(json, "messages", messages);

    cJSON_AddItemToObject(json, "tools", build_tool_list());

    return json;
}
