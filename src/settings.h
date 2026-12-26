#ifndef EASYJ2ME_SETTINGS_H
#define EASYJ2ME_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

/* Display position and scaling of the emulated phone screen. */
typedef enum DisplayPosition {
    DISPLAY_POSITION_TOP = 0,
    DISPLAY_POSITION_CENTER = 1,
    DISPLAY_POSITION_BOTTOM = 2,
    DISPLAY_POSITION_COUNT = 3
} DisplayPosition;

typedef enum DisplayMode {
    DISPLAY_MODE_AUTO = 0,
    DISPLAY_MODE_NATIVE = 1,
    DISPLAY_MODE_STRETCH = 2,
    DISPLAY_MODE_INTEGER_2X = 3,
    DISPLAY_MODE_INTEGER_3X = 4,
    DISPLAY_MODE_INTEGER_4X = 5,
    DISPLAY_MODE_INTEGER_5X = 6,
    DISPLAY_MODE_INTEGER_6X = 7,
    DISPLAY_MODE_COUNT = 8
} DisplayMode;

/* Emulated phone screen sizes (width x height) offered in Display settings. */
typedef enum ScreenSizePreset {
    SCREEN_SIZE_240X320 = 0,
    SCREEN_SIZE_320X240,
    SCREEN_SIZE_176X220,
    SCREEN_SIZE_176X208,
    SCREEN_SIZE_128X160,
    SCREEN_SIZE_128X128,
    SCREEN_SIZE_208X208,
    SCREEN_SIZE_240X400,
    SCREEN_SIZE_352X416,
    SCREEN_SIZE_360X640,
    SCREEN_SIZE_640X360,
    SCREEN_SIZE_480X800,
    SCREEN_SIZE_800X480,
    SCREEN_SIZE_CHOICE_COUNT
} ScreenSizePreset;

#define DISPLAY_FIELD_COUNT 8

typedef enum DisplayOrientation {
    DISPLAY_ORIENTATION_0 = 0,
    DISPLAY_ORIENTATION_90 = 1,
    DISPLAY_ORIENTATION_180 = 2,
    DISPLAY_ORIENTATION_270 = 3,
    DISPLAY_ORIENTATION_COUNT = 4
} DisplayOrientation;

/* Feature-phone key layouts handed to FreeJ2ME's input layer. */
typedef enum PhoneMode {
    PHONE_STANDARD = 0,
    PHONE_NOKIA = 1,
    PHONE_SIEMENS = 2,
    PHONE_MOTOROLA = 3,
    PHONE_GENERAL = 4,      /* "通用": J2ME Loader style feature-phone -1..-5 key codes (default) */
    PHONE_MODE_COUNT = 5
} PhoneMode;

/* Virtual game clock speed: the MIDlet's own clock, sleeps and timers run
 * this many times faster than real time (see VirtualClock.java). */
typedef enum GameSpeedSetting {
    GAME_SPEED_1X = 0,
    GAME_SPEED_2X,
    GAME_SPEED_3X,
    GAME_SPEED_4X,
    GAME_SPEED_CHOICE_COUNT
} GameSpeedSetting;

/* Whole-frame supersampling: the MIDlet screen is rendered at this many
 * times the phone resolution (text re-rasterised with anti-aliasing) and the
 * front end scales the frame down to the handheld screen. */
typedef enum HdRenderSetting {
    HD_RENDER_1X = 0,
    HD_RENDER_2X,
    HD_RENDER_3X,
    HD_RENDER_4X,
    HD_RENDER_CHOICE_COUNT
} HdRenderSetting;

/* Post-process picture filter: reconstructs logical game pixels with a
 * Catmull-Rom bicubic upscale (anti-aliased, crisp) while keeping the
 * supersampled HD text/vector cells untouched. */
typedef enum LcdFilterSetting {
    LCD_FILTER_OFF = 0,
    LCD_FILTER_SMOOTH,
    LCD_FILTER_CHOICE_COUNT
} LcdFilterSetting;

typedef enum FrameRateSetting {
    FRAME_RATE_AUTO = 0,
    FRAME_RATE_60 = 1,
    FRAME_RATE_30 = 2,
    FRAME_RATE_15 = 3,
    FRAME_RATE_CHOICE_COUNT = 4
} FrameRateSetting;

typedef enum ProgramSortMode {
    PROGRAM_SORT_NAME_ASC = 0,
    PROGRAM_SORT_NAME_DESC,
    PROGRAM_SORT_SIZE_ASC,
    PROGRAM_SORT_SIZE_DESC,
    PROGRAM_SORT_COUNT
} ProgramSortMode;

/* J2ME keypad events a physical input may be assigned to.  These are not the
 * emulator's own UI actions: the library, menus and prompts always read the
 * D-pad, A, B, X, SELECT and START directly. */
typedef enum J2meTarget {
    J2ME_TARGET_SOFTLEFT = 0,
    J2ME_TARGET_SOFTRIGHT = 1,
    J2ME_TARGET_OK = 2,
    J2ME_TARGET_UP = 3,
    J2ME_TARGET_DOWN = 4,
    J2ME_TARGET_LEFT = 5,
    J2ME_TARGET_RIGHT = 6,
    J2ME_TARGET_KEY_0 = 7,
    J2ME_TARGET_KEY_1 = 8,
    J2ME_TARGET_KEY_2 = 9,
    J2ME_TARGET_KEY_3 = 10,
    J2ME_TARGET_KEY_4 = 11,
    J2ME_TARGET_KEY_5 = 12,
    J2ME_TARGET_KEY_6 = 13,
    J2ME_TARGET_KEY_7 = 14,
    J2ME_TARGET_KEY_8 = 15,
    J2ME_TARGET_KEY_9 = 16,
    J2ME_TARGET_STAR = 17,
    J2ME_TARGET_POUND = 18,
    J2ME_TARGET_COUNT = 19,
    J2ME_TARGET_NONE = 19,
    J2ME_TARGET_CHOICE_COUNT = 20
} J2meTarget;

typedef enum PadButton {
    PAD_Y = 0,
    PAD_A,
    PAD_B,
    PAD_X,
    PAD_DPAD_UP,
    PAD_DPAD_DOWN,
    PAD_DPAD_LEFT,
    PAD_DPAD_RIGHT,
    PAD_LSTICK_UP,
    PAD_LSTICK_DOWN,
    PAD_LSTICK_LEFT,
    PAD_LSTICK_RIGHT,
    PAD_L3,
    PAD_L1,
    PAD_R1,
    PAD_L2,
    PAD_R2,
    PAD_RSTICK_LEFT,
    PAD_RSTICK_RIGHT,
    PAD_RSTICK_UP,
    PAD_RSTICK_DOWN,
    PAD_R3,
    PAD_SELECT,
    PAD_START,
    PAD_COUNT
} PadButton;

#define MAP_SOURCE_COUNT ((int)PAD_SELECT)
#define SETTINGS_DIR_MAX 960
#define SETTINGS_LAST_JAR_MAX 512

typedef struct Settings {
    int position;
    int mode;
    int screen_size;      /* ScreenSizePreset */
    int orientation;
    int sort_mode;
    int frame_rate;
    int speed;               /* GameSpeedSetting */
    int hd;                  /* HdRenderSetting */
    int lcd_filter;          /* LcdFilterSetting */
    int phone;
    int volume;              /* 0..100 */
    int mapping[MAP_SOURCE_COUNT];
    /* Empty means "use the default JAR directory" (/media/tf1/EasyJ2me on Gizlet OS). */
    char data_dir[SETTINGS_DIR_MAX];
    /* Relative path of the last started JAR, used to preselect the library. */
    char last_jar[SETTINGS_LAST_JAR_MAX];
} Settings;

void settings_defaults(Settings *settings);
bool settings_valid_position(int value);
bool settings_valid_mode(int value);
bool settings_valid_orientation(int value);
bool settings_valid_screen_size(int value);
int settings_step_screen_size(int value, int direction);
int settings_screen_width(int value);
int settings_screen_height(int value);
bool settings_valid_sort_mode(int value);
bool settings_valid_frame_rate(int value);
bool settings_valid_speed(int value);
/* 1..4: how many times faster than real time the MIDlet clock runs. */
int settings_speed_factor(int value);
bool settings_valid_hd(int value);
/* 1..4: supersampling factor of the game screen. */
int settings_hd_factor(int value);
bool settings_valid_lcd_filter(int value);
bool settings_valid_phone(int value);
bool settings_valid_mapping(int value);

/* Applies every valid field from the file; missing or invalid values keep the
 * current value.  Returns true when the file could be read. */
bool settings_load(Settings *settings, const char *path);
bool settings_save(const Settings *settings, const char *path);
void settings_reset_mappings(Settings *settings);

const char *settings_screen_size_label(int value);
const char *settings_position_label(int value, bool english);
const char *settings_mode_label(int value, bool english);
const char *settings_orientation_label(int value, bool english);
const char *settings_phone_label(int value, bool english);
const char *settings_frame_rate_label(int value, bool english);
const char *settings_speed_label(int value, bool english);
const char *settings_hd_label(int value, bool english);
const char *settings_lcd_filter_label(int value, bool english);
const char *settings_sort_label(int value, bool english);
const char *settings_source_label(int source, bool english);
const char *settings_target_label(int target, bool english);

int settings_selected_mapping(const Settings *settings, int source);
void settings_set_mapping(Settings *settings, int source, int target);
/* Maps a J2ME target to the key code sent to the Java host, according to the
 * selected phone model: 通用/Nokia -> -1..-5, 标准 -> KEY_NUM2/4/6/8/5,
 * Siemens -> -59..-62 (soft -1/-4), Motorola -> its own negative codes. */
int settings_target_keycode(const Settings *settings, int target);
/* Frames per second cap for the host; 0 means "follow the MIDlet". */
int settings_frame_cap(int value);

#endif
