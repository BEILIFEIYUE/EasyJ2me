#ifndef EASYJ2ME_LAUNCH_H
#define EASYJ2ME_LAUNCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "host.h"

/*
 * Launches the Java host on the shared runtime-java and exchanges data with it.
 *
 * A small helper program runs inside the embedded Java runtime.  It prints
 * one status line on its stdout and then talks to this process through files
 * under <media_dir>:
 *
 *   frame.raw    little-endian RGB565 canvas (written ~60 Hz); its size is
 *                the MIDlet's LCD times the HD supersampling factor
 *   frame.seq    one byte, incremented after a complete frame
 *   frame.size   "W H" of the frame just written
 *   input.bin    commands appended by this process:
 *                  "K + <keycode>\n" press, "K - <keycode>\n" release
 *                  "S <1..4>\n"      virtual game clock speed
 *                  "P\n"             audio pump
 *   audio.pcm    signed 16-bit little-endian stereo PCM at 22050 Hz
 */
/* The Java host and this front end talk through text lines:
 *   host starts with no arguments and reads <media>/start.txt (paths in
 *   their own "PATH<TAB>..." line, so names may contain spaces or tabs):
 *       "JAR<TAB>LCD_WIDTH<TAB>LCD_HEIGHT<TAB>WORK_DIR<TAB>MEDIA_DIR"
 *       "PATH<TAB>absolute JAR path"
 *   every later command is appended to <media>/input.bin:
 *       "K <tab> + <tab> <keycode>", "K <tab> - <tab> <keycode>", "P"
 * No runtime value ever crosses a command line, so spaces and quotes in game
 * names or folders (Windows) cannot break the launch. */

#define HOST_LINE_MAX 2048
#define HOST_LCD_WIDTH 240
#define HOST_LCD_HEIGHT 320
/* Largest frame edge the Java host may write (LCD size times HD factor). */
#define HOST_LCD_MAX_WIDTH 2048
#define HOST_LCD_MAX_HEIGHT 2048
#define HOST_AUDIO_RATE 22050

typedef struct HostPaths {
    char java_bin[1024];
    char java_home[1024];      /* v0.3.0: runtime-java mount, exported as JAVA_HOME to the child */
    char classpath[2600];
    char main_class[128];
    char java_opts[256];       /* optional extra VM flags, space separated */
    char media_dir[1024];
    char work_dir[1024];
    char data_dir[1024];      /* v0.1.2: per-program writable data folder (name = JAR name) */
    char jar_path[1024];
    int lcd_width;
    int lcd_height;
    int game_speed;           /* 1..4: virtual game clock factor handed to the host */
    int hd_scale;             /* 1..4: supersampling factor of the game screen */
    char fontconfig[1024];   /* generated fontconfig file for the bundled AWT font (POSIX) */
    char fontdir[1024];      /* dir with the bundled TTF(s); passed as -Dsun.java2d.fontpath */
} HostPaths;

typedef struct HostStatus {
    bool ok;
    bool ready;
    char message[512];
    char midlet_name[256];
    int lcd_width;
    int lcd_height;
    int probes;               /* non-blocking reads attempted while polling */
} HostStatus;

bool host_start(const HostPaths *paths, HostStatus *status);
void host_stop(void);
bool host_running(void);

/* Tail of the Java host log for error reporting (single line). */
void host_log_tail(char *out, size_t out_size);

/* True when host.log holds an ok:false status; copies its decoded error text. */
bool host_status_error(char *out, size_t out_size);
void host_poll_status(HostStatus *status);
bool host_wait_output(int timeout_ms);
bool host_send_key(int keycode, bool press);
/* Changes the virtual game clock speed of the running MIDlet (1..4). */
bool host_send_speed(int factor);
void host_pump_audio(void);
/* Flushes appended commands to disk right after an input event. */
void host_flush_input(void);
/* Copies the newest frame into out (capacity in pixels) and reports its size. */
bool host_take_frame(uint16_t *out, size_t capacity_pixels, int *lcd_width, int *lcd_height);
void host_lcd_size(int *lcd_width, int *lcd_height);
int host_read_audio(unsigned char *out, int max_bytes);

/* Session directory holding start.txt, frame.raw, input.bin and audio.pcm. */
const char *host_media_dir(void);

#endif
