#include "skill.h"
#include "util.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#ifdef POSIX
#include <dirent.h>
#include <sys/stat.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static const char* skill_catalog_template =
    "## Skills\n\n"
    "A skill is a reusable bundle of task-specific instructions. You see only its name "
    "and summary here. To use one, call `load_skill` with the exact name and follow the "
    "returned instructions before acting.\n\n"
    "<available_skills>\n"
    "%s"
    "</available_skills>\n\n"
    "If a skill clearly matches the task, load it first. Do not infer instructions from "
    "a summary, and do not load unrelated skills.\n";

static const char* skill_load_template =
    "<skill_content name=\"%s\">\n"
    "<skill_resources>\n"
    "Base directory for this skill: %s\n"
    "Resolve relative paths mentioned by this skill against the base directory before using it.\n"
    "</skill_resources>\n\n"
    "<skill_instructions>\n%s</skill_instructions>\n</skill_content>\n";

typedef struct Skill {
    char* path;
    char* name;
    char* description;
    char* content;
} Skill;

#define MAX_SKILL_NUM 1024

static Skill skill_list[MAX_SKILL_NUM];
static size_t skill_num;

// --- markdown parsing ---

typedef struct Md {
    // `fm` is short for frontmatter
    char** fm_keys;
    char** fm_contents;
    size_t fm_size;
    char* md_content; // markdown body
} Md;

// currently limited support for frontmatter features, given the usual shape of SKILL.md's frontmatter
Md parse_md(const char* path) {
    Md res = {0};
    FILE* f = fopen(path, "r");
    if(!f) return res;
    StrBuf line = strbuf_create(1024);
    if(!fgets(line.str, line.buf_size, f)) {
        free(line.str);
        fclose(f);
        return res;
    }
    line.str = trim(line.str);
    if(!strcmp("---", line.str)) { // parse front format
#define MAX_FM_SIZE 1024
        // it is unlikely for a md file to have an enormous frontmatter so fixed buffer
        res.fm_keys = (char**)malloc(sizeof(char*) * MAX_FM_SIZE);
        res.fm_contents = (char**)malloc(sizeof(char*) * MAX_FM_SIZE);
        size_t fm_idx = 0;
        while(fm_idx < MAX_FM_SIZE && fgets(line.str, line.buf_size, f)) {
            line.buf_len = strlen(line.str);
            while(line.buf_len >= line.buf_size - 1 && !isspace((unsigned char)line.str[line.buf_len - 1])) {
                strbuf_expand(&line);
                fgets(line.str + line.buf_len, line.buf_size - line.buf_len, f);
                line.buf_len += strlen(line.str + line.buf_len);
            }
            line.str = trim(line.str);
            if(!strcmp("---", line.str)) break;
            char* p = strchr(line.str, ':');
            if(!p) continue; // skip lines missing `:`
            char* pt = p++;
            while(*p && isspace((unsigned char)*p)) ++p;
            *pt = '\0'; // truncate at `:` to get the key
            res.fm_keys[fm_idx] = malloc(strlen(line.str) + 1);
            res.fm_contents[fm_idx] = malloc(strlen(p) + 1);
            strcpy(res.fm_keys[fm_idx], line.str);
            strcpy(res.fm_contents[fm_idx], p);
            res.fm_keys[fm_idx] = trim(res.fm_keys[fm_idx]);
            // unquote fm content if needed
            // TODO: support unescaping when unquoting
            size_t fm_content_len = strlen(res.fm_contents[fm_idx]);
            if(fm_content_len > 1 && 
                (
                    (res.fm_contents[fm_idx][0] == '"' && res.fm_contents[fm_idx][fm_content_len - 1] == '"') ||
                    (res.fm_contents[fm_idx][0] == '\'' && res.fm_contents[fm_idx][fm_content_len - 1] == '\'')
                )
            ) {
                res.fm_contents[fm_idx][--fm_content_len] = '\0';
                memmove(res.fm_contents[fm_idx], res.fm_contents[fm_idx] + 1, fm_content_len + 1);
            }
            ++fm_idx;
        }
        res.fm_size = fm_idx;
        res.fm_keys = realloc(res.fm_keys, sizeof(char*) * res.fm_size);
        res.fm_contents = realloc(res.fm_contents, sizeof(char*) * res.fm_size);
    } else {
        rewind(f); // recover the first line if no frontmatter is found
    }
    StrBuf md_content = strbuf_create(1024);
    size_t n;
    while((n = fread(md_content.str + md_content.buf_len, 1, md_content.buf_size - md_content.buf_len, f)) >= md_content.buf_size - md_content.buf_len) {
        md_content.buf_len += n;
        strbuf_expand(&md_content);
    }
    md_content.buf_len += n;
    md_content.str[md_content.buf_len] = '\0';
    strbuf_compact(&md_content);
    res.md_content = md_content.str;
    fclose(f);
    return res;
}

// --- skill driver ---

int skill_init(void) {
    // always check ~/.agents/skills
    const char* home = get_home_path();
    const char* agents_skills = ".agents/skills";
    char skills_dir_path[2048];
    snprintf(skills_dir_path, sizeof(skills_dir_path), "%s/%s", home, agents_skills);
#ifdef POSIX
    DIR* skills_dir = opendir(skills_dir_path);
    // skills dir missing -- assume no global skill available
    if(!skills_dir) return 0;
    struct dirent* ent;
    while((ent = readdir(skills_dir)) != NULL) {
        const char* name = ent->d_name;
#elif defined(_WIN32)
    WIN32_FIND_DATAA fd;
    char skills_dir_path_finder[2048];
    snprintf(skills_dir_path_finder, sizeof(skills_dir_path_finder), "%s\\*", skills_dir_path);
    wchar_t* skills_dir_path_finder_w = utf8_to_wide(skills_dir_path_finder, NULL);
    if(!skills_dir_path_finder_w) return -1;
    HANDLE h = FindFirstFileW(skills_dir_path_finder_w, &fd);
    if(h == INVALID_HANDLE_VALUE) return 0;
    do {
        const char* name = fd.cFileName;
#endif
        if(!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char skill_path[2048];
        snprintf(skill_path, sizeof(skill_path), "%s/%s", skills_dir_path, name);
#ifdef POSIX
        struct stat skill_st;
        if(stat(skill_path, &skill_st)) continue;
        int is_dir = S_ISDIR(skill_st.st_mode);
        int is_reg = S_ISREG(skill_st.st_mode);
#elif defined(_WIN32)
        // TODO: deal with symlink on win
        int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        int is_reg = !is_dir;
#endif
        Skill skill = {0};
        char skill_md_path[2048];
        if(is_dir) {
            snprintf(skill_md_path, sizeof(skill_md_path), "%s/SKILL.md", skill_path);
            // test SKILL.md existence
            // fopen for better portability
            FILE* tmp = fopen(skill_md_path, "r");
            if(!tmp) continue; // not valid skill dir with SKILL.md missing; skip
            else fclose(tmp);
            // if the skill A is a directory i.e. the skill's in ~/.agents/skills/A/SKILL.md
            // skill.path is ~/.agents/skills/a
            skill.path = copy_string(skill_path);
        } else if(is_reg) {
            // if the skill A is a single file i.e. ~/.agent/skills/A.md
            // skill.path is ~/.agents/skills
            char* dot = strrchr(name, '.');
            if(!dot || (strcmp(dot, ".md") && strcmp(dot, ".MD"))) continue; // filter md files
            skill.path = copy_string(skills_dir_path);
            strcpy(skill_md_path, skill_path);
        }
        Md skill_md = parse_md(skill_md_path);
        for(size_t i = 0; i < skill_md.fm_size; ++i) {
            if(!strcmp(skill_md.fm_keys[i], "name")) {
                skill.name = skill_md.fm_contents[i];
            } else if(!strcmp(skill_md.fm_keys[i], "description")) {
                skill.description = skill_md.fm_contents[i];
            } else {
                // omit and free other metadata
                free(skill_md.fm_contents[i]);
            }
            free(skill_md.fm_keys[i]);
        }
        skill.content = skill_md.md_content;
        if(!skill.name || !skill.description || !*skill.name || skill_num >= MAX_SKILL_NUM) {
            // skip skills with incorrect frontmatter
            // or when skill list is filled
            free(skill.name);
            free(skill.description);
            free(skill.content);
            free(skill.path);
        } else {
            skill_list[skill_num++] = skill;
        }
#ifdef POSIX
    }
    closedir(skills_dir);
#elif defined(_WIN32)
    } while(FindNextFileA(h, &fd));
    FindClose(h);
#endif
    return 0;
}

int skill_close(void) {
    for(size_t i = 0; i < skill_num; ++i) {
        free(skill_list[i].path);
        free(skill_list[i].name);
        free(skill_list[i].description);
        free(skill_list[i].content);
    }
    return 0;
}

char* render_catalog(void) {
    // TODO: make this configurable
#define SKILL_DESC_CAP (500)
    StrBuf skill_catalog = strbuf_create(1024);
    char skill_desc[SKILL_DESC_CAP * 2];
    for(size_t i = 0; i < skill_num; ++i) {
        if(strlen(skill_list[i].description) > SKILL_DESC_CAP) {
            char capped_desc[SKILL_DESC_CAP + 1];
            capped_desc[SKILL_DESC_CAP] = '\0';
            memcpy(capped_desc, skill_list[i].description, SKILL_DESC_CAP);
            snprintf(skill_desc, SKILL_DESC_CAP * 2, "- `%s`: %s ...\n", skill_list[i].name, capped_desc);
        } else {
            snprintf(skill_desc, SKILL_DESC_CAP * 2, "- `%s`: %s\n", skill_list[i].name, skill_list[i].description);
        }
        strbuf_append(&skill_catalog, skill_desc);
    }
    size_t skill_catalog_template_len = strlen(skill_catalog_template) - 2; // `%s` not included
    size_t skill_catalog_wrapped_len = skill_catalog_template_len + skill_catalog.buf_len;
    char* skill_catalog_wrapped = malloc(skill_catalog_wrapped_len + 1);
    snprintf(skill_catalog_wrapped, skill_catalog_wrapped_len + 1, skill_catalog_template, skill_catalog.str);
    free(skill_catalog.str);
    return skill_catalog_wrapped;
}

int load_skill_tool_call(const cJSON* json, char** content) {
    const cJSON* name = find_key(json, "name");
    if(!name) {
        // TODO: unified, reusable error construction
        *content = copy_string("error: missing argument `name`");
        return -1;
    } else if(!cJSON_IsString(name)) {
        *content = copy_string("error: wrong type of argument `name`. string expected");
        return -1;
    }
    for(size_t i  = 0; i < skill_num; ++i) {
        if(!strcmp(skill_list[i].name, name->valuestring)) {
            size_t skill_load_template_len = strlen(skill_load_template) - 2 * 3;
            size_t skill_load_res_len = skill_load_template_len
                + strlen(name->valuestring)
                + strlen(skill_list[i].path)
                + strlen(skill_list[i].content);
            *content = malloc(skill_load_res_len + 1);
            snprintf(*content, skill_load_res_len + 1, skill_load_template, name->valuestring, skill_list[i].path, skill_list[i].content);
            return 0;
        }
    }
    // skill not found
    *content = copy_string("error: skill not found");
    return -1;
}