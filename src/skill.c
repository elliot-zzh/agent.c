#include "skill.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(__APPLE__) || defined(__linux__)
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

Md parse_md(const char* path) {
    FILE* f = fopen(path, "r");
    // TODO: process unexpected format
    // TODO: deal with line buffer overflow
    const size_t MAX_LINE_BUFFER = 4096;
    const size_t MD_CONTENT_BLOCK = 1024;
    char line[MAX_LINE_BUFFER];
    Md res = (Md) { 0, 0, 0, 0 };
    if(!fgets(line, MAX_LINE_BUFFER, f)) return res;
    if(!strcmp("---\n", line)) { // parse front format
        while(fgets(line, MAX_LINE_BUFFER, f)) {
            if(!strcmp("---\n", line)) break;
            ++res.fm_size;
        }
        rewind(f); // back to start
        fgets(line, MAX_LINE_BUFFER, f); // read `---` and discard
        res.fm_keys = (char**)malloc(sizeof(char*) * res.fm_size);
        res.fm_contents = (char**)malloc(sizeof(char*) * res.fm_size);
        size_t fm_idx = 0;
        while(fgets(line, MAX_LINE_BUFFER, f)) {
            if(!strcmp("---\n", line)) break;
            char* p = strchr(line, ':');
            char* pt = p++;
            // assume in the correct format
            while(*p && is_whitespace(*p)) ++p;
            *pt = '\0';
            res.fm_keys[fm_idx] = (char*)malloc(strlen(line) + 1);
            res.fm_contents[fm_idx] = (char*)malloc(strlen(p) + 1);
            strcpy(res.fm_keys[fm_idx], line);
            strcpy(res.fm_contents[fm_idx], p);
            res.fm_contents[fm_idx][strcspn(res.fm_contents[fm_idx], "\r\n")] = '\0';
            ++fm_idx;
        }
    }
    size_t md_content_size = MD_CONTENT_BLOCK; // full capacity
    size_t md_content_len = 0; // space taken up; '\0' not included
    res.md_content = (char*)malloc(MD_CONTENT_BLOCK);
    res.md_content[0] = '\0';
    while(fgets(line, MAX_LINE_BUFFER, f)) {
        size_t line_size = strlen(line);
        if(line_size + md_content_len + 1 > md_content_size) {
            size_t expand_blocks = (line_size + md_content_len + 1) / MD_CONTENT_BLOCK + 1;
            res.md_content = (char*)realloc(res.md_content, expand_blocks * MD_CONTENT_BLOCK);
            md_content_size = expand_blocks * MD_CONTENT_BLOCK;
        }
        strcat(res.md_content, line);
        md_content_len += line_size;
    }
    return res;
}

// --- skill driver ---

int skill_init() {
    // always check ~/.agents/skills
    const char* home = get_home_path();
    const char* agents_skills = ".agents/skills";
    char skills_dir_path[2048];
    snprintf(skills_dir_path, sizeof(skills_dir_path), "%s/%s", home, agents_skills);
#if defined(__APPLE__) || defined(__linux__)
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
    HANDLE h = FindFirstFileA(skills_dir_path_finder, &fd);
    if(h == INVALID_HANDLE_VALUE) return 0;
    do {
        const char* name = fd.cFileName;
#endif
        if(!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char skill_path[2048];
        snprintf(skill_path, sizeof(skill_path), "%s/%s", skills_dir_path, name);
#if defined(__APPLE__) || defined(__linux__)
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
            if(!dot || strcmp(dot, ".md") && strcmp(dot, ".MD")) continue; // filter md files
            skill.path = copy_string(skills_dir_path);
            strcpy(skill_md_path, skill_path);
        }
        Md skill_md = parse_md(skill_md_path);
        for(size_t i = 0; i < skill_md.fm_size; ++i) {
            if(!strcmp(skill_md.fm_keys[i], "name")) {
                skill.name = skill_md.fm_contents[i];
            } else if (!strcmp(skill_md.fm_keys[i], "description")) {
                skill.description = skill_md.fm_contents[i];
            } else {
                // omit and free other metadata
                free(skill_md.fm_contents[i]);
            }
            free(skill_md.fm_keys[i]);
        }
        skill.content = skill_md.md_content;
        skill_list[skill_num++] = skill;
#if defined(__APPLE__) || defined(__linux__)
    }
    closedir(skills_dir);
#elif defined(_WIN32)
    } while(FindNextFileA(h, &fd));
    FindClose(h);
#endif
    return 0;
}

int skill_close() {
    for(size_t i = 0; i < skill_num; ++i) {
        free(skill_list[i].path);
        free(skill_list[i].name);
        free(skill_list[i].description);
    }
    return 0;
}

char* render_catalog() {
    const size_t RENDER_BLOCK = 1024;
    const size_t SKILL_DESC_CAP = 500; // TODO: make this configurable
    size_t skill_catalog_size = RENDER_BLOCK;
    size_t skill_catalog_len = 0;
    char* skill_catalog = (char*)malloc(RENDER_BLOCK);
    skill_catalog[0] = '\0';
    for(size_t i = 0; i < skill_num; ++i) {
        // assume the length of briefing is less than SKILL_DESC_CAP * 2
        char* skill_desc = (char*)malloc(SKILL_DESC_CAP * 2);
        snprintf(skill_desc, SKILL_DESC_CAP * 2, "- `%s`: %s\n", skill_list[i].name, skill_list[i].description);
        size_t skill_desc_len = strlen(skill_desc);
        // TOOD: refactor: pick the expanding logic to utils
        if(skill_desc_len + skill_catalog_len + 1 > skill_catalog_size) {
            size_t expand_blocks = (skill_desc_len + skill_catalog_len + 1) / RENDER_BLOCK + 1;
            skill_catalog = (char*)realloc(skill_catalog, expand_blocks * RENDER_BLOCK);
            skill_catalog_size = expand_blocks * RENDER_BLOCK;
        }
        skill_catalog_len += skill_desc_len;
        strcat(skill_catalog, skill_desc);
    }
    size_t skill_catalog_template_len = strlen(skill_catalog_template) - 2; // `%s` not included
    size_t skill_catalog_wrapped_len = skill_catalog_template_len + skill_catalog_len;
    char* skill_catalog_wrapped = (char*)malloc(skill_catalog_wrapped_len + 1);
    snprintf(skill_catalog_wrapped, skill_catalog_wrapped_len + 1, skill_catalog_template, skill_catalog);
    free(skill_catalog);
    return skill_catalog_wrapped;
}

int load_skill_tool_call(const cJSON* json, char** content) {
    cJSON* name = find_key(json, "name");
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
            *content = (char*)malloc(skill_load_res_len + 1);
            snprintf(*content, skill_load_res_len + 1, skill_load_template, name->valuestring, skill_list[i].path, skill_list[i].content);
            return 0;
        }
    }
    // skill not found
    *content = copy_string("error: skill not found");
    return -1;
}