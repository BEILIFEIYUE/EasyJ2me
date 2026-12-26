#include "host.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <fcntl.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

typedef struct HostState {
    bool running;
    int pid;
#ifdef _WIN32
    HANDLE process;
    HANDLE out_read;
#endif
    int out_fd;
    int input_fd;       /* input.bin, appended by this process */
    int frame_fd;
    int seq_fd;
    int size_fd;
    int audio_fd;
    long long audio_bytes_read;   /* v0.1.9: position feedback for the Java synth */
    long long audio_pos_written;
    int last_seq;
    int lcd_width;
    int lcd_height;
    char media_dir[1024];
    char out_buf[8192];
    size_t out_len;
    bool status_seen;
    long status_checked_size;   /* host.log size at the last status_error() read */
} HostState;

static HostState g_host;

static bool host_open_input(void);

#ifdef _WIN32
static void append_quoted(char *dst, size_t cap, size_t *used, const char *arg);
#endif

static int json_int_value(const char *json, const char *key, int fallback)
{
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (!p) return fallback;
    p += strlen(pattern);
    return atoi(p);
}

static void json_string_value(const char *json, const char *key, char *out, size_t out_size)
{
    if (out_size == 0) return;
    out[0] = '\0';
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return;
    p += strlen(pattern);
    size_t o = 0;
    while (*p && *p != '"' && o + 5 < out_size) {
        if (*p == '\\' && p[1]) {
            ++p;
            if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
                unsigned int v = 0;
                for (int k = 1; k <= 4; ++k) {
                    char c = p[k];
                    v <<= 4;
                    if (c >= '0' && c <= '9') v |= (unsigned int)(c - '0');
                    else if (c >= 'a' && c <= 'f') v |= (unsigned int)(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') v |= (unsigned int)(c - 'A' + 10);
                }
                o += u8_encode(v, out + o);
                p += 5;
                continue;
            }
            if (*p == 'n') out[o++] = '\n';
            else if (*p == 't') out[o++] = '\t';
            else if (*p == 'r') out[o++] = '\r';
            else out[o++] = *p;
            ++p;
        } else {
            out[o++] = *p++;
        }
    }
    out[o] = '\0';
}

static bool handle_status_line(const char *line, HostStatus *status)
{
    if (!status || !strstr(line, "\"ok\":")) return false;
    status->ready = true;
    status->ok = strstr(line, "\"ok\":true") != NULL;
    status->message[0] = '\0';
    status->midlet_name[0] = '\0';
    status->lcd_width = json_int_value(line, "width", HOST_LCD_WIDTH);
    status->lcd_height = json_int_value(line, "height", HOST_LCD_HEIGHT);
    json_string_value(line, "name", status->midlet_name, sizeof(status->midlet_name));
    if (!status->ok) json_string_value(line, "error", status->message, sizeof(status->message));
    g_host.status_seen = true;
    return true;
}

static void host_reset_state(void)
{
    memset(&g_host, 0, sizeof(g_host));
    g_host.pid = -1;
    g_host.out_fd = -1;
    g_host.input_fd = -1;
    g_host.frame_fd = -1;
    g_host.seq_fd = -1;
    g_host.size_fd = -1;
    g_host.audio_fd = -1;
    g_host.last_seq = -1;
    g_host.lcd_width = HOST_LCD_WIDTH;
    g_host.lcd_height = HOST_LCD_HEIGHT;
}

const char *host_media_dir(void) { return g_host.media_dir; }

bool host_running(void)
{
    if (!g_host.running) return false;
#ifdef _WIN32
    if (g_host.process) {
        if (WaitForSingleObject(g_host.process, 0) == WAIT_OBJECT_0) {
            g_host.running = false;
            return false;
        }
    }
#else
    if (g_host.pid > 0) {
        int status = 0;
        pid_t r = waitpid((pid_t)g_host.pid, &status, WNOHANG);
        if (r == (pid_t)g_host.pid) {
            g_host.pid = -1;
            g_host.running = false;
            return false;
        }
    }
#endif
    return g_host.running;
}

/* Blocks up to timeout_ms for the Java host to write anything on stdout. */
bool host_wait_output(int timeout_ms)
{
    if (g_host.out_fd < 0) {
        if (timeout_ms > 0) easy_sleep_ms(timeout_ms);
        return false;
    }
#ifdef _WIN32
    HANDLE handle = (HANDLE)_get_osfhandle(g_host.out_fd);
    DWORD got = WaitForSingleObject(handle, timeout_ms > 0 ? (DWORD)timeout_ms : 0);
    return got == WAIT_OBJECT_0;
#else
    fd_set set;
    FD_ZERO(&set);
    FD_SET(g_host.out_fd, &set);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    int r = select(g_host.out_fd + 1, &set, NULL, NULL, timeout_ms > 0 ? &tv : NULL);
    return r > 0;
#endif
}

void host_poll_status(HostStatus *status)
{
    if (g_host.out_fd < 0 || (status && status->ready)) return;
    for (;;) {
        if (g_host.out_len + 1 >= sizeof(g_host.out_buf)) g_host.out_len = 0;
#ifdef _WIN32
        int n = _read(g_host.out_fd, g_host.out_buf + g_host.out_len, (unsigned int)(sizeof(g_host.out_buf) - 1 - g_host.out_len));
#else
        ssize_t n = read(g_host.out_fd, g_host.out_buf + g_host.out_len, sizeof(g_host.out_buf) - 1 - g_host.out_len);
#endif
        if (n <= 0) break;
        g_host.out_len += (size_t)n;
        g_host.out_buf[g_host.out_len] = '\0';
        char *start = g_host.out_buf;
        char *newline;
        while ((newline = strchr(start, '\n')) != NULL) {
            *newline = '\0';
            if (*start && !g_host.status_seen && strstr(start, "\"ok\":")) {
                handle_status_line(start, status);
            } else if (*start) {
                fprintf(stderr, "j2me: %s\n", start);
            }
            start = newline + 1;
        }
        size_t used = (size_t)(start - g_host.out_buf);
        if (used > 0) {
            memmove(g_host.out_buf, start, g_host.out_len - used + 1);
            g_host.out_len -= used;
        }
        if (status && status->ready) return;
    }
}

#ifdef _WIN32
static void append_quoted(char *dst, size_t cap, size_t *used, const char *arg)
{
    if (*used) {
        if (*used + 2 < cap) dst[(*used)++] = ' ';
    }
    bool needs = false;
    for (const char *p = arg; *p; ++p) {
        if (*p == ' ' || *p == '\t') { needs = true; break; }
    }
    if (!needs) {
        size_t n = strlen(arg);
        if (*used + n + 1 < cap) {
            memcpy(dst + *used, arg, n);
            *used += n;
        }
    } else {
        if (*used + 2 < cap) dst[(*used)++] = '"';
        for (const char *p = arg; *p && *used + 2 < cap; ++p) {
            dst[(*used)++] = *p;
            if (*p == '"' && *used + 2 < cap) dst[(*used)++] = '\\';
        }
        if (*used + 2 < cap) dst[(*used)++] = '"';
    }
    dst[*used] = '\0';
}
#endif

/* Writes the tab separated start file the Java host reads at boot. */
static bool host_write_start_file(const HostPaths *paths)
{
    char path[1200];
    snprintf(path, sizeof(path), "%s/start.txt", paths->media_dir);
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    /* One tag per line: WIDTH and HEIGHT are numbers, PATH is the JAR and
     * WORK is the MIDlet's working directory.  The Java host ignores lines
     * that do not start with a known tag, so a game path containing spaces,
     * tabs or leading whitespace cannot shift the fields. */
    bool ok = fprintf(file, "WIDTH\t%d\nHEIGHT\t%d\n", 
                      paths->lcd_width > 0 ? paths->lcd_width : HOST_LCD_WIDTH,
                      paths->lcd_height > 0 ? paths->lcd_height : HOST_LCD_HEIGHT) > 0;
    if (ok) {
        ok = fprintf(file, "SPEED\t%d\n", paths->game_speed > 0 ? paths->game_speed : 1) > 0;
    }
    if (ok) {
        ok = fprintf(file, "HD\t%d\n", paths->hd_scale > 0 ? paths->hd_scale : 1) > 0;
    }
    if (ok) {
        ok = fprintf(file, "WORK\t%s\n", paths->work_dir) > 0;
    }
    if (ok && paths->data_dir[0]) {
        ok = fprintf(file, "DATA\t%s\n", paths->data_dir) > 0;
    }
    if (ok) {
        char jar[8192];
        snprintf(jar, sizeof(jar), "%s", paths->jar_path);
        ok = fprintf(file, "PATH\t%s\n", jar) > 0;
    }
    if (fclose(file) != 0) ok = false;
    return ok;
}

bool host_start(const HostPaths *paths, HostStatus *status)
{
    host_reset_state();
    memset(status, 0, sizeof(*status));
    snprintf(g_host.media_dir, sizeof(g_host.media_dir), "%s", paths->media_dir);
    if (!host_write_start_file(paths)) {
        snprintf(status->message, sizeof(status->message), "Could not write the session start file");
        return false;
    }
    const char *main_class = paths->main_class[0] ? paths->main_class : "org.recompile.freej2me.EasyJ2meHost";
    /* Only fixed tokens go on the command line: the JRE, optional VM flags,
     * the class path and the main class. */
    char opts[8][128];
    int opt_count = 0;
    {
        const char *p = paths->java_opts;
        while (*p && opt_count < 8) {
            while (*p == ' ') ++p;
            if (!*p) break;
            size_t n = 0;
            while (p[n] && p[n] != ' ' && n + 1 < sizeof(opts[0])) {
                opts[opt_count][n] = p[n];
                ++n;
            }
            opts[opt_count][n] = '\0';
            opt_count++;
            p += n;
        }
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE out_write = NULL;
    if (!CreatePipe(&g_host.out_read, &out_write, &sa, 0)) {
        snprintf(status->message, sizeof(status->message), "Could not create the Java output pipe");
        return false;
    }
    SetHandleInformation(g_host.out_read, HANDLE_FLAG_INHERIT, 0);
    HANDLE in_null = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);

    /* Java diagnostics go to a log file rather than to a pipe nobody drains:
     * a full pipe would block the JVM, and the front end can show the log when
     * the runtime exits before creating its session files. */
    char log_path[1300];
    snprintf(log_path, sizeof(log_path), "%s/host.log", paths->media_dir);
    HANDLE log_handle = CreateFileA(log_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log_handle != INVALID_HANDLE_VALUE) {
        char header[2600];
        int n = snprintf(header, sizeof(header), "easyj2me host launch\r\n java: %s\r\n jar: %s\r\n",
                         paths->java_bin, paths->jar_path);
        DWORD written = 0;
        if (n > 0) WriteFile(log_handle, header, (DWORD)n, &written, NULL);
        n = snprintf(header, sizeof(header), " classpath: %s\r\n", paths->classpath);
        if (n > 0) WriteFile(log_handle, header, (DWORD)n, &written, NULL);
    }

    char cmd[4096];
    size_t used = 0;
    cmd[0] = '\0';
    append_quoted(cmd, sizeof(cmd), &used, paths->java_bin);
    append_quoted(cmd, sizeof(cmd), &used, "-Xmx512m");
    for (int i = 0; i < opt_count; ++i) append_quoted(cmd, sizeof(cmd), &used, opts[i]);
    append_quoted(cmd, sizeof(cmd), &used, "-cp");
    append_quoted(cmd, sizeof(cmd), &used, paths->classpath);
    append_quoted(cmd, sizeof(cmd), &used, main_class);

    STARTUPINFOA si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = (log_handle != INVALID_HANDLE_VALUE) ? log_handle : out_write;
    si.hStdError = (log_handle != INVALID_HANDLE_VALUE) ? log_handle : out_write;
    si.hStdInput = (in_null != INVALID_HANDLE_VALUE && in_null) ? in_null : NULL;
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    /* Start in the media directory so start.txt can be found regardless of
     * the game folder name; the Java host switches to the work dir itself. */
    char work[1100];
    snprintf(work, sizeof(work), "%s", paths->media_dir);
    BOOL ok = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, work[0] ? work : NULL, &si, &pi);
    CloseHandle(out_write);
    if (log_handle != INVALID_HANDLE_VALUE) CloseHandle(log_handle);
    if (in_null && in_null != INVALID_HANDLE_VALUE) CloseHandle(in_null);
    if (!ok) {
        CloseHandle(g_host.out_read);
        g_host.out_read = NULL;
        snprintf(status->message, sizeof(status->message), "The Java runtime could not be started (error %lu)", (unsigned long)GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    g_host.process = pi.hProcess;
    g_host.pid = (int)pi.dwProcessId;
    g_host.out_fd = _open_osfhandle((intptr_t)g_host.out_read, _O_RDONLY | _O_BINARY);
#else
    int out_pipe[2];
    if (pipe(out_pipe) != 0) {
        snprintf(status->message, sizeof(status->message), "pipe failed");
        return false;
    }
    char *argv[24];
    int argc = 0;
    argv[argc++] = paths->java_bin;
    argv[argc++] = "-Xmx512m";
    /* The JAR path travels as text; force UTF-8.  -Dsun.jnu.encoding is only a
     * best-effort for older JREs: OpenJDK 21 takes the filename encoding from
     * the locale, so the POSIX child also sets LC_ALL=C.UTF-8 below. */
    argv[argc++] = "-Dfile.encoding=UTF-8";
    argv[argc++] = "-Dsun.jnu.encoding=UTF-8";
    /* v0.3.0: the shared runtime-java (OpenJDK 21) is used headlessly; the
     * emulator draws only to BufferedImages.  This also avoids AWT trying to
     * reach a display on Gizlet OS. */
    argv[argc++] = "-Djava.awt.headless=true";
    /* v1.5.9: on the handheld fontconfig yields no fonts (FONTCONFIG_FILE alone
     * did not help in 1.5.8), so give the JDK its own font search path.  The
     * SunFontManager reads "sun.java2d.fontpath" on Linux and scans that
     * directory directly with registerFontsInDir(). */
    static char fontpath_opt[1200];
    if (paths->fontdir[0]) {
        snprintf(fontpath_opt, sizeof(fontpath_opt), "-Dsun.java2d.fontpath=%s", paths->fontdir);
        argv[argc++] = fontpath_opt;
    }
    for (int i = 0; i < opt_count; ++i) argv[argc++] = opts[i];
    argv[argc++] = "-cp";
    argv[argc++] = paths->classpath;
    argv[argc++] = main_class;
    argv[argc] = NULL;
    fflush(NULL);
    /* Java output goes to <session>/host.log.  A pipe that nobody drains would
     * eventually fill and block the JVM, and when the JVM cannot start at all
     * its error text is the only clue the front end can show. */
    char log_path[1300];
    snprintf(log_path, sizeof(log_path), "%s/host.log", paths->media_dir);
    int log_fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (log_fd >= 0) {
        char header[2600];
        int hn = snprintf(header, sizeof(header),
                          "easyj2me host launch\n java: %s\n jar: %s\n",
                          paths->java_bin, paths->jar_path);
        if (hn > 0) {
            ssize_t ignored = write(log_fd, header, (size_t)hn);
            (void)ignored;
        }
        hn = snprintf(header, sizeof(header), " classpath: %s\n", paths->classpath);
        if (hn > 0) {
            ssize_t ignored = write(log_fd, header, (size_t)hn);
            (void)ignored;
        }
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        if (log_fd >= 0) close(log_fd);
        snprintf(status->message, sizeof(status->message), "fork failed");
        return false;
    }
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        if (log_fd >= 0) {
            dup2(log_fd, STDOUT_FILENO);
            dup2(log_fd, STDERR_FILENO);
        } else {
            dup2(out_pipe[1], STDOUT_FILENO);
            dup2(out_pipe[1], STDERR_FILENO);
        }
        close(out_pipe[0]);
        close(out_pipe[1]);
        if (log_fd > 2) close(log_fd);
        if (paths->media_dir[0]) {
            if (chdir(paths->media_dir) != 0) { /* keep the inherited directory */ }
        }
        /* v1.5.8: on Gizlet OS there are no system fonts, so AWT's
         * SunFontManager threw "No fonts found" for any game that creates a
         * Font.  Point fontconfig at the font bundled with the app. */
        if (paths->fontconfig[0]) setenv("FONTCONFIG_FILE", paths->fontconfig, 1);
        /* v0.3.0: runtime-java expects JAVA_HOME to point at its mount; this
         * also lets a MIDlet or JDK tool find the same runtime. */
        if (paths->java_home[0]) setenv("JAVA_HOME", paths->java_home, 1);
        /* v0.3.0 fix: OpenJDK 21 ignores -Dsun.jnu.encoding and derives the
         * filename encoding from the locale.  Gizlet OS starts apps in a
         * C/POSIX locale, which made non-ASCII paths (j2me-data/<game>)
         * throw InvalidPathException.  glibc has C.UTF-8 built in. */
        setenv("LC_ALL", "C.UTF-8", 1);
        setenv("LANG", "C.UTF-8", 1);
        execv(paths->java_bin, argv);
        {
            char failure[1024];
            int n = snprintf(failure, sizeof(failure), "execv(%s) failed: %s\n",
                             paths->java_bin, strerror(errno));
            if (n > 0) {
                ssize_t ignored = write(STDERR_FILENO, failure, (size_t)n);
                (void)ignored;
            }
        }
        _exit(127);
    }
    close(out_pipe[1]);
    if (log_fd >= 0) close(log_fd);
    g_host.out_fd = out_pipe[0];
    g_host.pid = (int)pid;
#endif
    g_host.running = true;
    g_host.status_seen = false;
    g_host.out_len = 0;

    /* Input is appended once the host has created input.bin. */
    char path[1200];
    for (int i = 0; i < 20 && g_host.input_fd < 0; ++i) {
        if (host_open_input()) break;
        easy_sleep_ms(4);
    }
    return true;
}

/* Appends one UTF-8 encoded code point to dst (capacity cap, used index *used). */
static void append_utf8_cp(char *dst, size_t cap, size_t *used, unsigned int cp)
{
    char tmp[4];
    size_t n = 0;
    if (cp < 0x80) { tmp[n++] = (char)cp; }
    else if (cp < 0x800) {
        tmp[n++] = (char)(0xC0 | (cp >> 6));
        tmp[n++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        tmp[n++] = (char)(0xE0 | (cp >> 12));
        tmp[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[n++] = (char)(0x80 | (cp & 0x3F));
    } else {
        tmp[n++] = (char)(0xF0 | (cp >> 18));
        tmp[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        tmp[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[n++] = (char)(0x80 | (cp & 0x3F));
    }
    if (*used + n < cap) {
        memcpy(dst + *used, tmp, n);
        *used += n;
    }
}

static unsigned int hex4(const char *s)
{
    unsigned int v = 0;
    for (int i = 0; i < 4; ++i) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned int)(c - 'A' + 10);
    }
    return v;
}

/* Copies the interesting part of <session>/host.log as one line (newlines
 * become " | ") so the front end can show why the Java runtime did not start.
 * The launch header (java path / classpath) is skipped: those lines are long
 * and never the reason.  If the Java host reported a JSON status with an
 * "error" field, that decoded message is shown first (the JSON has non-ASCII
 * text as \uXXXX escapes); any following stack-trace lines come after it. */
void host_log_tail(char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    out[0] = '\0';
    char path[1300];
    snprintf(path, sizeof(path), "%s/host.log", g_host.media_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size < 0) size = 0;
    char raw[2400];
    long want = size > (long)sizeof(raw) - 1 ? (long)sizeof(raw) - 1 : size;
    long start = size - want;
    fseek(f, start, SEEK_SET);
    size_t n = fread(raw, 1, (size_t)want, f);
    fclose(f);
    raw[n] = '\0';

    /* Keep the non-header lines, dropping the first (possibly partial) line
     * when the read started in the middle of the file. */
    char filtered[2000];
    size_t fo = 0;
    const char *p = raw;
    bool first = start > 0;
    while (*p && fo + 2 < sizeof(filtered)) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > 0 && p[len - 1] == '\r') --len;
        bool header = (len >= 20 && strncmp(p, "easyj2me host launch", 20) == 0) ||
                      (len >= 6 && strncmp(p, " java:", 6) == 0) ||
                      (len >= 11 && strncmp(p, " classpath:", 11) == 0) ||
                      (len >= 5 && strncmp(p, " jar:", 5) == 0);
        if (!first && !header && len > 0) {
            if (fo) filtered[fo++] = '\n';
            size_t copy = len;
            if (fo + copy >= sizeof(filtered)) copy = sizeof(filtered) - fo - 1;
            memcpy(filtered + fo, p, copy);
            fo += copy;
        }
        first = false;
        if (!e) break;
        p = e + 1;
    }
    filtered[fo] = '\0';

    char combined[1600];
    size_t co = 0;
    char *status = strstr(filtered, "EASYJ2ME {");
    char *ep = status ? strstr(status, "\"error\":\"") : NULL;
    if (status && ep) {
        char *after = strchr(status, '\n');
        if (after) *after = '\0';
        const char *q = ep + 9;
        while (*q && *q != '"' && co + 8 < sizeof(combined)) {
            if (*q == '\\' && q[1]) {
                ++q;
                char c = *q++;
                if (c == 'n') c = '\n';
                else if (c == 'r') c = '\r';
                else if (c == 't') c = '\t';
                else if (c == 'u' && q[0] && q[1] && q[2] && q[3]) {
                    unsigned int cp = hex4(q);
                    q += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && q[0] == '\\' && q[1] == 'u') {
                        unsigned int low = hex4(q + 2);
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            q += 6;
                        }
                    }
                    append_utf8_cp(combined, sizeof(combined), &co, cp);
                    continue;
                }
                combined[co++] = c;
            } else {
                combined[co++] = *q++;
            }
        }
        combined[co] = '\0';
        if (after && after[1]) {
            size_t rest_len = strlen(after + 1);
            while (rest_len > 0 && (after[1 + rest_len - 1] == '\n' || after[1 + rest_len - 1] == '\r'))
                after[1 + --rest_len] = '\0';
            if (rest_len > 0 && co + 4 < sizeof(combined)) {
                combined[co++] = '\n';
                size_t copy = rest_len;
                if (co + copy >= sizeof(combined)) copy = sizeof(combined) - co - 1;
                memcpy(combined + co, after + 1, copy);
                co += copy;
                combined[co] = '\0';
            }
        }
    } else if (status) {
        /* The host started fine and reported ok:true.  Keep the other lines
         * (messages printed by the MIDlet or a JVM crash report) but drop the
         * status JSON itself: it is noise in a toast. */
        size_t pre = (size_t)(status - filtered);
        if (pre > 0 && filtered[pre - 1] == '\n') --pre;
        if (pre >= sizeof(combined)) pre = sizeof(combined) - 1;
        memcpy(combined, filtered, pre);
        co = pre;
        char *after = strchr(status, '\n');
        if (after && after[1] && co + 2 < sizeof(combined)) {
            if (co) combined[co++] = '\n';
            size_t rest_len = strlen(after + 1);
            size_t copy = rest_len;
            if (co + copy >= sizeof(combined)) copy = sizeof(combined) - co - 1;
            memcpy(combined + co, after + 1, copy);
            co += copy;
        }
        combined[co] = '\0';
    } else {
        size_t copy = fo;
        if (copy >= sizeof(combined)) copy = sizeof(combined) - 1;
        memcpy(combined, filtered, copy);
        combined[copy] = '\0';
    }

    size_t o = 0;
    for (size_t i = 0; combined[i] && o + 1 < out_size; ++i) {
        char c = combined[i];
        if (c == '\n' || c == '\r') {
            if (o == 0 || out[o - 1] == ' ') continue;
            if (o + 4 >= out_size) break;
            out[o++] = ' ';
            out[o++] = '|';
            out[o++] = ' ';
        } else {
            out[o++] = c;
        }
    }
    out[o] = '\0';
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '\t')) out[--o] = '\0';
}

/* Looks for EASYJ2ME {"ok":false,...,"error":"..."} in the log and decodes
 * that error text.  Returns true when such a status line is present.  Used
 * while the game is running: a MIDlet crash is reported through the status
 * line but the Java process stays alive (its main thread sleeps), which would
 * otherwise leave the screen frozen on the last frame. */
bool host_status_error(char *out, size_t out_size)
{
    if (!out || out_size == 0) return false;
    out[0] = '\0';
    char path[1300];
    snprintf(path, sizeof(path), "%s/host.log", g_host.media_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size < 0) size = 0;
    /* v1.5.20: host.log only grows (the status line is written once).  If its
     * size has not changed since the previous check there is nothing new to
     * find - skip the 64 KB tail read + malloc done every 400 ms. */
    if (size == g_host.status_checked_size) { fclose(f); return false; }
    g_host.status_checked_size = size;
    long start = size > 65536 ? size - 65536 : 0;
    fseek(f, start, SEEK_SET);
    size_t cap = (size_t)(size - start) + 1;
    char *buf = (char *)malloc(cap);
    if (!buf) { fclose(f); return false; }
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';

    char *status = strstr(buf, "EASYJ2ME {");
    while (status) {
        char *next = strstr(status + 1, "EASYJ2ME {");
        if (!next) break;
        status = next;
    }
    char *ep = status ? strstr(status, "\"error\":\"") : NULL;
    if (!status || !ep || !strstr(status, "\"ok\":false")) { free(buf); return false; }
    const char *q = ep + 9;
    size_t o = 0;
    while (*q && *q != '"' && o + 8 < out_size) {
        if (*q == '\\' && q[1]) {
            ++q;
            char c = *q++;
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'u' && q[0] && q[1] && q[2] && q[3]) {
                unsigned int cp = hex4(q);
                q += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && q[0] == '\\' && q[1] == 'u') {
                    unsigned int low = hex4(q + 2);
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        q += 6;
                    }
                }
                append_utf8_cp(out, out_size, &o, cp);
                continue;
            }
            out[o++] = c;
        } else {
            out[o++] = *q++;
        }
    }
    out[o] = '\0';
    free(buf);
    return o > 0;
}

void host_stop(void)
{
    host_running();
    if (g_host.input_fd >= 0) {
#ifdef _WIN32
        _close(g_host.input_fd);
#else
        close(g_host.input_fd);
#endif
        g_host.input_fd = -1;
    }
    if (g_host.frame_fd >= 0) { easy_close(g_host.frame_fd); g_host.frame_fd = -1; }
    if (g_host.seq_fd >= 0) { easy_close(g_host.seq_fd); g_host.seq_fd = -1; }
    if (g_host.size_fd >= 0) { easy_close(g_host.size_fd); g_host.size_fd = -1; }
    if (g_host.audio_fd >= 0) {
#ifdef _WIN32
        _close(g_host.audio_fd);
#else
        close(g_host.audio_fd);
#endif
        g_host.audio_fd = -1;
    }
#ifdef _WIN32
    if (g_host.process) {
        if (WaitForSingleObject(g_host.process, 50) != WAIT_OBJECT_0) {
            TerminateProcess(g_host.process, 0);
            WaitForSingleObject(g_host.process, 2000);
        }
        CloseHandle(g_host.process);
        g_host.process = NULL;
    }
    if (g_host.out_fd >= 0) { _close(g_host.out_fd); g_host.out_fd = -1; }
    g_host.out_read = NULL;
#else
    if (g_host.pid > 0) {
        kill((pid_t)g_host.pid, SIGTERM);
        int status = 0;
        bool reaped = false;
        for (int i = 0; i < 20; ++i) {
            if (waitpid((pid_t)g_host.pid, &status, WNOHANG) == (pid_t)g_host.pid) { reaped = true; break; }
            easy_sleep_ms(25);
        }
        if (!reaped) {
            kill((pid_t)g_host.pid, SIGKILL);
            waitpid((pid_t)g_host.pid, &status, 0);
        }
        g_host.pid = -1;
    }
    if (g_host.out_fd >= 0) { close(g_host.out_fd); g_host.out_fd = -1; }
#endif
    g_host.running = false;
}

/* Opens <session>/input.bin for appending if that has not happened yet.
 * host_start() only tries for a short while after the fork: on a slow handheld
 * the JVM can take many seconds before it creates input.bin.  Opening lazily
 * on the first send means key presses still work when that window was missed
 * (before this, every in-game key was silently dropped on such devices). */
static bool host_open_input(void)
{
    if (g_host.input_fd >= 0) return true;
    if (!g_host.media_dir[0]) return false;
    char path[1300];
    snprintf(path, sizeof(path), "%s/input.bin", g_host.media_dir);
#ifdef _WIN32
    g_host.input_fd = _open(path, _O_WRONLY | _O_APPEND | _O_BINARY);
#else
    g_host.input_fd = open(path, O_WRONLY | O_APPEND);
#endif
    return g_host.input_fd >= 0;
}

static bool host_append_input(const char *line)
{
    if (g_host.input_fd < 0 && !host_open_input()) return false;
    char buffer[HOST_LINE_MAX];
    int n = snprintf(buffer, sizeof(buffer), "%s\n", line);
    if (n <= 0 || n >= (int)sizeof(buffer)) return false;
#ifdef _WIN32
    return _write(g_host.input_fd, buffer, (unsigned int)n) == n;
#else
    return write(g_host.input_fd, buffer, (size_t)n) == n;
#endif
}

bool host_send_key(int keycode, bool press)
{
    char line[64];
    snprintf(line, sizeof(line), "K %c %d", press ? '+' : '-', keycode);
    /* v1.5.19: write() already made the line visible to the Java reader through
     * the page cache; the fsync() after every press and release only added
     * storage latency to input handling. */
    return host_append_input(line);
}

bool host_send_speed(int factor)
{
    if (factor < 1) factor = 1;
    if (factor > 4) factor = 4;
    char line[32];
    snprintf(line, sizeof(line), "S %d", factor);
    return host_append_input(line);
}

void host_flush_input(void)
{
    /* v1.5.19: nothing to flush - host_append_input writes directly and the
     * reader sees it in the page cache (no fsync/_commit any more). */
}

void host_pump_audio(void)
{
    host_append_input("P");
}

void host_lcd_size(int *lcd_width, int *lcd_height)
{
    if (g_host.size_fd < 0) {
        char path[1200];
        snprintf(path, sizeof(path), "%s/frame.size", g_host.media_dir);
        g_host.size_fd = easy_open_read(path);
        if (g_host.size_fd < 0) return;
    }
    char text[32];
    if (easy_seek(g_host.size_fd, 0, 0) != 0) return;
    ssize_t n = easy_read(g_host.size_fd, text, (int)sizeof(text) - 1);
    if (n <= 0) return;
    text[n] = '\0';
    int w = 0, h = 0;
    if (sscanf(text, "%d %d", &w, &h) == 2 && w > 0 && h > 0 && w <= HOST_LCD_MAX_WIDTH && h <= HOST_LCD_MAX_HEIGHT) {
        g_host.lcd_width = w;
        g_host.lcd_height = h;
    }
    if (lcd_width) *lcd_width = g_host.lcd_width;
    if (lcd_height) *lcd_height = g_host.lcd_height;
}

bool host_take_frame(uint16_t *out, size_t capacity_pixels, int *lcd_width, int *lcd_height)
{
    if (!out || capacity_pixels == 0) return false;
    if (g_host.frame_fd < 0 || g_host.seq_fd < 0) {
        char path[1200];
        if (g_host.frame_fd < 0) {
            snprintf(path, sizeof(path), "%s/frame.raw", g_host.media_dir);
            g_host.frame_fd = easy_open_read(path);
        }
        if (g_host.seq_fd < 0) {
            snprintf(path, sizeof(path), "%s/frame.seq", g_host.media_dir);
            g_host.seq_fd = easy_open_read(path);
        }
        if (g_host.frame_fd < 0 || g_host.seq_fd < 0) return false;
    }
    unsigned char seq = 0;
    if (easy_seek(g_host.seq_fd, 0, 0) != 0) return false;
    if (easy_read(g_host.seq_fd, &seq, 1) != 1) return false;
    if ((int)seq == g_host.last_seq) return false;
    g_host.last_seq = (int)seq;
    /* The LCD size is chosen per emulated phone (320x240, 240x320, ...) and the
     * frame is supersampled by the HD factor, so the frame file is w*h
     * little-endian RGB565 with w from frame.size.  The Java host writes
     * frame.size BEFORE bumping frame.seq, so the two always agree. */
    host_lcd_size(lcd_width, lcd_height);
    int w = g_host.lcd_width, h = g_host.lcd_height;
    if (w <= 0 || h <= 0 || w > HOST_LCD_MAX_WIDTH || h > HOST_LCD_MAX_HEIGHT) return false;
    if ((size_t)w * (size_t)h > capacity_pixels) return false;
    size_t want = (size_t)w * (size_t)h * 2;
    if (easy_seek(g_host.frame_fd, 0, 0) != 0) return false;
    unsigned char *bytes = (unsigned char *)out;
    size_t got = 0;
    while (got < want) {
        ssize_t n = easy_read(g_host.frame_fd, bytes + got, (int)(want - got));
        if (n <= 0) break;
        got += (size_t)n;
    }
    if (got < want) return false;
    if (lcd_width) *lcd_width = w;
    if (lcd_height) *lcd_height = h;
    return true;
}

int host_read_audio(unsigned char *out, int max_bytes)
{
    if (!out || max_bytes <= 0) return 0;
    if (g_host.audio_fd < 0) {
        char path[1200];
        snprintf(path, sizeof(path), "%s/audio.pcm", g_host.media_dir);
#ifdef _WIN32
        g_host.audio_fd = _open(path, _O_RDONLY | _O_BINARY);
#else
        g_host.audio_fd = open(path, O_RDONLY);
#endif
        if (g_host.audio_fd < 0) return 0;
    }
    size_t total = 0;
    while (total < (size_t)max_bytes) {
#ifdef _WIN32
        int n = _read(g_host.audio_fd, out + total, (unsigned int)(max_bytes - total));
#else
        int n = (int)read(g_host.audio_fd, out + total, (size_t)(max_bytes - total));
#endif
        if (n <= 0) break;
        total += (size_t)n;
    }
    /* v0.1.9: tell the Java synthesizer how many bytes the sound device has
     * consumed.  It only produces up to a small buffer ahead of this, which
     * removes the clock drift (out-of-sync audio) and the underruns that made
     * the sound stutter. */
    if (total > 0) {
        g_host.audio_bytes_read += (long long)total;
        char pospath[1200];
        snprintf(pospath, sizeof(pospath), "%s/audio.pos", g_host.media_dir);
        FILE *pf = fopen(pospath, "wb");
        if (pf) {
            fprintf(pf, "%lld\n", g_host.audio_bytes_read);
            fclose(pf);
            g_host.audio_pos_written = g_host.audio_bytes_read;
        }
    }
    return (int)total;
}
