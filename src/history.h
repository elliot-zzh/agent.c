#ifndef HISTORY_H
#define HISTORY_H

#include "session.h"

// create an empty session bound to `path`; path and config are borrowed
Session create_history(const char* path, const Config* config);


// return an empty session if the file does not exist
Session read_history(const char* path,const Config* config);

// returns 0 on success, non-zero when the file cannot be written
int save_history(const Session* session);

#endif
