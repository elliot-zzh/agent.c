#ifndef SKILL_H
#define SKILL_H

#include "util.h"

#define LOAD_SKILL_TOOL_DESC ("Load the full instructions for one skill listed in the skill catalog."  \
    " Call this before acting on any task that matches a skill's description, using the skill name exactly as listed.")

#define LOAD_SKILL_TOOL_PARAM ("{" \
      "\"type\": \"object\"," \
      "\"properties\": {" \
        "\"name\": {" \
          "\"type\": \"string\"," \
          "\"description\": \"Exact skill name from the catalog, kebab-case, e.g. \\\"office-docx\\\".\"" \
        "}" \
      "}," \
      "\"required\": [\"name\"]," \
      "\"additionalProperties\": false" \
    "})")

int skill_init();
int skill_close();
char* render_catalog();
int load_skill_tool_call(const cJSON* json, char** content);

#endif