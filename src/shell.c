#ifdef __APPLE__
#define DEFAULT_SHELL "/bin/zsh"
// _POSIX_C_SOURCE is required to pass compilation under strict c11
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef __linux__
#define DEFAULT_SHELL "/bin/bash"
#define _POSIX_C_SOURCE 200809L
#endif

#include "shell.h"
#include "util.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef POSIX

#include <poll.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>

int run_shell(const char* command, char** res, size_t* res_len, int timeout_ms) {
    int fds[2];
    if(pipe(fds) == -1) return -1;

    pid_t pid = fork();
    if(pid == -1) return -1;

    if(pid == 0) { // child process
        setpgid(0, 0);
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        execl(DEFAULT_SHELL, DEFAULT_SHELL, "-c", command, (char*)NULL);
        _exit(127);
    }

    setpgid(pid, pid);
    // main process read output from cmd
    close(fds[1]);
    StrBuf buf = strbuf_create(1024);
    ssize_t n;
    struct timespec start;
    if(timeout_ms > 0) clock_gettime(CLOCK_MONOTONIC, &start);
    int timedout = 0;
    for(;;) {
        if(timeout_ms > 0) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            double left = timeout_ms / 1000.0 - now.tv_sec + start.tv_sec - (now.tv_nsec - start.tv_nsec) / 1e9;
            if(left <= 0) {
                timedout = 1;
                break;
            }
            struct pollfd p = { .fd = fds[0], .events = POLLIN };
            int poll_status = poll(&p, 1, (int)(left * 1000) + 1);
            if(poll_status == 0) {
                timedout = 1;
                break;
            }
            if(poll_status < 0) {
                if(errno == EINTR) continue;
                break;
            }
        }
        n = read(fds[0], buf.str + buf.buf_len, buf.buf_size - buf.buf_len - 1);
        if(n <= 0) break;
        buf.buf_len += n;
        strbuf_require(&buf, buf.buf_len + 1);
    }
    buf.str[buf.buf_len] = '\0';
    close(fds[0]);

    if(timedout) kill(-pid, SIGKILL);

    int status;
    waitpid(pid, &status, 0);
    *res = buf.str;
    *res_len = buf.buf_len;
    
    if(timedout) return -2;
    if(WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

#endif

#ifdef _WIN32

#include <windows.h>
#include <wchar.h>

typedef struct ReaderCtx {
    HANDLE pipe_read;
    StrBuf buf;
} ReaderCtx;

static DWORD WINAPI reader_thread(LPVOID arg) {
    ReaderCtx* ctx = (ReaderCtx*)arg;
    DWORD n = 0;
    for(;;) {
        if(!ReadFile(ctx->pipe_read, ctx->buf.str + ctx->buf.buf_len, ctx->buf.buf_size - ctx->buf.buf_len, &n, NULL)) break;
        ctx->buf.buf_len += n;
        strbuf_require(&ctx->buf, ctx->buf.buf_len + 1);
    }
    ctx->buf.str[ctx->buf.buf_len] = '\0';
    return 0;
}

static const char base64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char* char_to_base64(const unsigned char* in, int len) {
    size_t i, j = 0;

    char* out = malloc((4 * ((len + 2) / 3) + 1) * sizeof(wchar_t));

    for (i = 0; i + 2 < len; i += 3) {
        unsigned v = (in[i] << 16) | (in[i + 1] << 8) | in[i + 2];
        out[j++] = base64_table[(v >> 18) & 63];
        out[j++] = base64_table[(v >> 12) & 63];
        out[j++] = base64_table[(v >> 6) & 63];
        out[j++] = base64_table[v & 63];
    }

    size_t rem = len - i;
    if (rem == 1) {
        unsigned v = in[i] << 16;
        out[j++] = base64_table[(v >> 18) & 63];
        out[j++] = base64_table[(v >> 12) & 63];
        out[j++] = '=';
        out[j++] = '=';
    } else if (rem == 2) {
        unsigned v = (in[i] << 16) | (in[i + 1] << 8);
        out[j++] = base64_table[(v >> 18) & 63];
        out[j++] = base64_table[(v >> 12) & 63];
        out[j++] = base64_table[(v >> 6) & 63];
        out[j++] = '=';
    }
    out[j] = '\0';
    return out;
}

static wchar_t* cmd_builder(const char* cmd) {
    // ensure UTF-8 output processing
    // remove `#< CLIXML...` junk
    const char* cmd_wrapper = "[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
        "$ProgressPreference='SilentlyContinue';"
        // trade-off: exit 1 if any error was recorded, even if the command handled it with try/catch.
        "$Error.Clear(); & {\n%s\n} *>&1 | Out-String; if($Error.Count -gt 0) { exit 1 }";
    size_t wrapper_len = strlen(cmd_wrapper) - 2;
    char* cmd_wrapped = malloc(wrapper_len + strlen(cmd) + 1);
    sprintf(cmd_wrapped, cmd_wrapper, cmd);
    int cmd_w_len;
    wchar_t* cmd_w = utf8_to_wide(cmd_wrapped, &cmd_w_len);
    if(!cmd_w) return NULL;
    char* cmd_w_base64 = char_to_base64((unsigned char*)cmd_w, (cmd_w_len - 1) * sizeof(wchar_t));
    free(cmd_w);
    free(cmd_wrapped);
    const char* template = "\"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive -EncodedCommand %s";
    char* res = malloc(strlen(template) - 2 + strlen(cmd_w_base64) + 1);
    sprintf(res, template, cmd_w_base64);
    wchar_t* out = utf8_to_wide(res, NULL);
    free(res);
    free(cmd_w_base64);
    return out;
}

// TODO: implement shell runner for Windows
int run_shell(const char* command, char** res, size_t* res_len, int timeout_ms) {
    int rc = -1, timedout = 0;
    DWORD exit_code = 0;

    HANDLE pipe_read = NULL, pipe_write = NULL;
    HANDLE job = NULL, reader = NULL;
    PROCESS_INFORMATION pi = {0};
    SECURITY_ATTRIBUTES sa = {
        .nLength = sizeof(sa),
        .bInheritHandle = TRUE,
        .lpSecurityDescriptor = NULL,
    };
    wchar_t* cmd_w = NULL;
    ReaderCtx ctx = { .pipe_read = NULL, .buf = strbuf_create(1024) };
    STARTUPINFOW si = {0};
    HANDLE nul_device = NULL;

    cmd_w = cmd_builder(command);
    if(!cmd_w) goto end;

    if(!CreatePipe(&pipe_read, &pipe_write, &sa, 0)) goto end;
    SetHandleInformation(pipe_read, HANDLE_FLAG_INHERIT, 0);

    // nul device to ensure the child process does not wait on stdin
    nul_device = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if(nul_device == INVALID_HANDLE_VALUE) goto end;

    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul_device;
    si.hStdOutput = pipe_write;
    si.hStdError = pipe_write;

    job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) goto end;

    // suspend the process before adding it to the process group
    if(!CreateProcessW(
        NULL, cmd_w, NULL, NULL,
        TRUE, // inherit handles
        CREATE_SUSPENDED | CREATE_NO_WINDOW,
        NULL, NULL,
        &si, &pi
    ))
        goto end;
    CloseHandle(pipe_write);
    pipe_write = NULL;

    if(!AssignProcessToJobObject(job, pi.hProcess)) {
        TerminateProcess(pi.hProcess, 1);
        goto end;
    }
    ResumeThread(pi.hThread);

    ctx.pipe_read = pipe_read;
    reader = CreateThread(NULL, 0, reader_thread, &ctx, 0, NULL);
    if(!reader) {
        TerminateJobObject(job, 1);
        goto end;
    }

    DWORD timeout_ms_w = timeout_ms > 0 ? (DWORD)timeout_ms : INFINITE;
    ULONGLONG deadline = timeout_ms > 0 ? GetTickCount64() + (ULONGLONG)timeout_ms : 0;
    if(WaitForSingleObject(reader, timeout_ms_w) == WAIT_TIMEOUT) {
        timedout = 1;
        TerminateJobObject(job, 1);
    }
    WaitForSingleObject(reader, INFINITE); // wait for reader termination

    // the job might still be running after the pipe's closed
    // wait for the process to finish
    // wait for the time remaining
    if(timeout_ms > 0 && WaitForSingleObject(pi.hProcess, deadline > GetTickCount64() ? deadline - GetTickCount64() : 0) == WAIT_TIMEOUT) {
        timedout = 1;
        TerminateJobObject(job, 1);
    }
    WaitForSingleObject(pi.hProcess, INFINITE); // wait for process termination

    GetExitCodeProcess(pi.hProcess, &exit_code);
    rc = timedout ? -2 : (int)exit_code;
    *res = ctx.buf.str;
    *res_len = ctx.buf.buf_len;
    ctx.buf.str = NULL; // remove ownership

end:
    if(pipe_write) CloseHandle(pipe_write);
    if(pipe_read) CloseHandle(pipe_read);
    if(nul_device && nul_device != INVALID_HANDLE_VALUE) CloseHandle(nul_device);
    if(reader) CloseHandle(reader);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(pi.hProcess) CloseHandle(pi.hProcess);
    if(job) CloseHandle(job);
    free(cmd_w);
    free(ctx.buf.str);
    return rc;
}

#endif

#define ERR_SHELL_TIMEOUT ("\ntime out\n")

int shell_tool_call(const cJSON* json, char** content) {
    const cJSON* command = find_key(json, "command");
    if(!command) {
        *content = copy_string("error: missing argument `command`");
        return -1;
    } else if(!cJSON_IsString(command)) {
        *content = copy_string("error: wrong type of argument `command`. string expected");
        return -1;
    }
    const cJSON* timeout = find_key(json, "timeout");
    int timeout_ms = timeout ? timeout->valueint : -1;
    char* out = NULL;
    size_t out_len;
    int rc = run_shell(command->valuestring, &out, &out_len, timeout_ms);
    if(rc == -1) {
        free(out);
        *content = copy_string("error: command failed to run or was killed by a signal");
        return rc;
    } else if(rc == -2) { // timeout
        size_t err_len = strlen(ERR_SHELL_TIMEOUT);
        *content = (char*)malloc(out_len + err_len + 1);
        memcpy(*content, out, out_len);
        memcpy(*content + out_len, ERR_SHELL_TIMEOUT, err_len + 1);
    } else {
        char head[32];
        int n = snprintf(head, sizeof(head), "\nexit code: %d\n", rc);
        *content = (char*)malloc(out_len + n + 1);
        memcpy(*content, out, out_len);
        memcpy(*content + out_len, head, n + 1);
    }
    free(out);
    return rc;
}
