#ifndef MSG_H
#define MSG_H

#include "session.h"
#include "user.h"

#include <stdlib.h>
#include <curl/curl.h>
#include <cJSON.h>

int msg_init(void);
int msg_close(void);

// set msg to the incoming message produced by the model
// set token_stat to the current token consumption status
// return a string of containing the status code and the request body if not 200
// return a string of error desc if other error occurs
// return NULL on success
char* msg_send(const Session* session, const Config* config, Msg* msg, TokenStat* token_stat); 

#endif