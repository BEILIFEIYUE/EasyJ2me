#ifndef EASYJ2ME_PORT_H
#define EASYJ2ME_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Cross-platform shims so the same C11 code builds with Zig for the Gizlet
 * OS handheld (aarch64-unknown-linux-gnu) and for the Windows capture/preview
 * binary (x86_64-windows-gnu).
 */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <direct.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <windows.h>
#ifndef _A_REPARSE_POINT
#define _A_REPARSE_POINT 0x0400
#endif
typedef int64_t easy_off_t;
typedef struct _finddata_t easy_dir_ent;
#define easy_mkdir(path) _mkdir(path)
#define easy_chdir(path) _chdir(path)
#define easy_rmdir(path) _rmdir(path)
#define easy_getcwd(buf, size) _getcwd((buf), (int)(size))
#define easy_strcasecmp _stricmp
#define easy_realpath(buf, size, path) _fullpath((buf), (path), (size))
#define easy_fileno _fileno
#define easy_write _write
#define easy_access(path, mode) _access((path), (mode))
#define easy_stat _stat64
#define easy_stat_t struct _stat64
#define easy_open_read(path) _open((path), _O_RDONLY | _O_BINARY)
#define easy_stdout_is_tty() _isatty(_fileno(stdout))
#define easy_set_binary_mode() (_setmode(_fileno(stdout), _O_BINARY), _setmode(_fileno(stdin), _O_BINARY))
static inline int easy_sleep_ms(int ms) { Sleep((DWORD)ms); return 0; }
#define easy_seek(fd, off, whence) _lseeki64((fd), (off), (whence))
#define easy_read(fd, buf, n) _read((fd), (buf), (unsigned int)(n))
#define easy_close(fd) _close(fd)
#define easy_unlink(path) _unlink(path)
#else
#include <dirent.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <time.h>
typedef off_t easy_off_t;
#define easy_mkdir(path) mkdir((path), 0777)
#define easy_chdir(path) chdir((path))
#define easy_rmdir(path) rmdir((path))
#define easy_getcwd(buf, size) getcwd((buf), (size))
#define easy_strcasecmp strcasecmp
#define easy_realpath(buf, size, path) realpath((path), (buf))
#define easy_fileno fileno
#define easy_write write
#define easy_access(path, mode) access((path), (mode))
#define easy_stat stat
#define easy_stat_t struct stat
#define easy_open_read(path) open((path), O_RDONLY)
#define easy_stdout_is_tty() isatty(fileno(stdout))
#define easy_set_binary_mode() ((void)0)
static inline int easy_sleep_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
    return 0;
}
#define easy_seek(fd, off, whence) lseek((fd), (off), (whence))
#define easy_read(fd, buf, n) read((fd), (buf), (size_t)(n))
#define easy_close(fd) close(fd)
#define easy_unlink(path) unlink((path))
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif
#ifndef F_OK
#define F_OK 0
#endif

/* UTF-8 helpers shared by the settings, scanner and UI layers. */
size_t u8_decode(const char *s, uint32_t *cp);
size_t u8_encode(uint32_t cp, char *out);
size_t u8_advance(const char *s, size_t count);
void u8_truncate(const char *in, char *out, size_t out_size, size_t max_chars);
const char *u8_ellipsis(void);
void native_to_utf8(const char *name, char *out, size_t out_size);
size_t str_lower_copy(const char *in, char *out, size_t out_size);


/* Fills out with the Java launcher inside a POSIX JRE tree (bin/java on POSIX,
 * bin/java.exe when present on Windows). Returns true when the file is readable. */
static inline bool easy_java_exe_path(const char *jre_dir, char *out, size_t out_size)
{
    FILE *probe;
#ifdef _WIN32
    snprintf(out, out_size, "%s/bin/java.exe", jre_dir);
    probe = fopen(out, "rb");
    if (probe) { fclose(probe); return true; }
#endif
    snprintf(out, out_size, "%s/bin/java", jre_dir);
    probe = fopen(out, "rb");
    if (probe) { fclose(probe); return true; }
    return false;
}

#endif
