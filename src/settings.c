#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS_HEADER "# EasyJ2me settings v1"

/* Defaults mirror what a Nokia-style feature phone sent to J2ME games:
 * Y/A/B send the two softkeys and OK, the D-pad sends real direction keys,
 * the left stick doubles as the 2/4/6/8 keypad and L1/R1 are * and #. */
void settings_defaults(Settings *settings)
{
    memset(settings, 0, sizeof(*settings));
    settings->position = DISPLAY_POSITION_CENTER;
    settings->mode = DISPLAY_MODE_AUTO;
    settings->screen_size = SCREEN_SIZE_240X320;
    settings->orientation = DISPLAY_ORIENTATION_0;
    settings->sort_mode = PROGRAM_SORT_NAME_ASC;
    settings->frame_rate = FRAME_RATE_AUTO;
    settings->speed = GAME_SPEED_1X;
    settings->hd = HD_RENDER_2X;
    settings->lcd_filter = LCD_FILTER_SMOOTH;
    settings->phone = PHONE_GENERAL;   /* J2ME Loader style: feature-phone -1..-5 codes */
    settings->volume = 100;
    settings_reset_mappings(settings);
}

void settings_reset_mappings(Settings *settings)
{
    for (int i = 0; i < MAP_SOURCE_COUNT; ++i) settings->mapping[i] = J2ME_TARGET_NONE;
    settings->mapping[PAD_Y] = J2ME_TARGET_SOFTLEFT;
    settings->mapping[PAD_A] = J2ME_TARGET_SOFTRIGHT;
    settings->mapping[PAD_B] = J2ME_TARGET_OK;
    settings->mapping[PAD_X] = J2ME_TARGET_KEY_0;
    settings->mapping[PAD_DPAD_UP] = J2ME_TARGET_UP;
    settings->mapping[PAD_DPAD_DOWN] = J2ME_TARGET_DOWN;
    settings->mapping[PAD_DPAD_LEFT] = J2ME_TARGET_LEFT;
    settings->mapping[PAD_DPAD_RIGHT] = J2ME_TARGET_RIGHT;
    settings->mapping[PAD_LSTICK_UP] = J2ME_TARGET_KEY_2;
    settings->mapping[PAD_LSTICK_DOWN] = J2ME_TARGET_KEY_8;
    settings->mapping[PAD_LSTICK_LEFT] = J2ME_TARGET_KEY_4;
    settings->mapping[PAD_LSTICK_RIGHT] = J2ME_TARGET_KEY_6;
    settings->mapping[PAD_L3] = J2ME_TARGET_KEY_5;
    settings->mapping[PAD_L1] = J2ME_TARGET_KEY_1;
    settings->mapping[PAD_R1] = J2ME_TARGET_KEY_3;
    settings->mapping[PAD_L2] = J2ME_TARGET_KEY_7;
    settings->mapping[PAD_R2] = J2ME_TARGET_KEY_9;
    settings->mapping[PAD_RSTICK_LEFT] = J2ME_TARGET_STAR;
    settings->mapping[PAD_RSTICK_RIGHT] = J2ME_TARGET_POUND;
}

bool settings_valid_position(int value) { return value >= 0 && value < DISPLAY_POSITION_COUNT; }
bool settings_valid_mode(int value) { return value >= 0 && value < DISPLAY_MODE_COUNT; }
bool settings_valid_orientation(int value) { return value >= 0 && value < DISPLAY_ORIENTATION_COUNT; }
bool settings_valid_screen_size(int value) { return value >= 0 && value < SCREEN_SIZE_CHOICE_COUNT; }

/* Display settings cycles the presets: 240x320 -> 320x240 -> ... -> 800x480 -> 240x320. */
int settings_step_screen_size(int value, int direction)
{
    if (direction == 0) return value;
    if (!settings_valid_screen_size(value)) value = SCREEN_SIZE_240X320;
    int next = value + (direction > 0 ? 1 : -1);
    if (next >= SCREEN_SIZE_CHOICE_COUNT) next = 0;
    if (next < 0) next = SCREEN_SIZE_CHOICE_COUNT - 1;
    return next;
}


static const int kScreenWidths[SCREEN_SIZE_CHOICE_COUNT] = {
    240, 320, 176, 176, 128, 128, 208, 240, 352, 360, 640, 480, 800
};
static const int kScreenHeights[SCREEN_SIZE_CHOICE_COUNT] = {
    320, 240, 220, 208, 160, 128, 208, 400, 416, 640, 360, 800, 480
};
static const char *const kScreenLabels[SCREEN_SIZE_CHOICE_COUNT] = {
    "240\u00d7320", "320\u00d7240", "176\u00d7220", "176\u00d7208", "128\u00d7160", "128\u00d7128",
    "208\u00d7208", "240\u00d7400", "352\u00d7416", "360\u00d7640", "640\u00d7360", "480\u00d7800", "800\u00d7480"
};
int settings_screen_width(int value) { return value >= 0 && value < SCREEN_SIZE_CHOICE_COUNT ? kScreenWidths[value] : 240; }
int settings_screen_height(int value) { return value >= 0 && value < SCREEN_SIZE_CHOICE_COUNT ? kScreenHeights[value] : 320; }
const char *settings_screen_size_label(int value)
{
    return value >= 0 && value < SCREEN_SIZE_CHOICE_COUNT ? kScreenLabels[value] : kScreenLabels[0];
}
bool settings_valid_sort_mode(int value) { return value >= 0 && value < PROGRAM_SORT_COUNT; }
bool settings_valid_frame_rate(int value) { return value >= 0 && value < FRAME_RATE_CHOICE_COUNT; }
bool settings_valid_speed(int value) { return value >= 0 && value < GAME_SPEED_CHOICE_COUNT; }
int settings_speed_factor(int value) { return settings_valid_speed(value) ? value + 1 : 1; }
bool settings_valid_hd(int value) { return value >= 0 && value < HD_RENDER_CHOICE_COUNT; }
int settings_hd_factor(int value) { return settings_valid_hd(value) ? value + 1 : 1; }
bool settings_valid_lcd_filter(int value) { return value >= 0 && value < LCD_FILTER_CHOICE_COUNT; }
bool settings_valid_phone(int value) { return value >= 0 && value < PHONE_MODE_COUNT; }
bool settings_valid_mapping(int value) { return value >= 0 && value < J2ME_TARGET_CHOICE_COUNT; }

static char *trim(char *text)
{
    while (*text == ' ' || *text == '\t') ++text;
    size_t n = strlen(text);
    while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r' || text[n - 1] == ' ' || text[n - 1] == '\t')) {
        text[--n] = '\0';
    }
    return text;
}

static int parse_int(const char *text, int fallback)
{
    char *end = NULL;
    long value = strtol(text, &end, 10);
    if (end == text) return fallback;
    return (int)value;
}

bool settings_load(Settings *settings, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    char line[1200];
    int mapping_version = 0;
    while (fgets(line, sizeof(line), file)) {
        char *text = trim(line);
        if (!*text || *text == '#') continue;
        char *eq = strchr(text, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(text);
        char *value = trim(eq + 1);
        int number = parse_int(value, 0);
        if (strcmp(key, "mapping_version") == 0) mapping_version = number;
        else if (strcmp(key, "position") == 0 && settings_valid_position(number)) settings->position = number;
        else if (strcmp(key, "mode") == 0 && settings_valid_mode(number)) settings->mode = number;
        else if (strcmp(key, "screen_size") == 0 && settings_valid_screen_size(number)) settings->screen_size = number;
        else if (strcmp(key, "orientation") == 0 && settings_valid_orientation(number)) settings->orientation = number;
        else if (strcmp(key, "sort") == 0 && settings_valid_sort_mode(number)) settings->sort_mode = number;
        else if (strcmp(key, "frame_rate") == 0 && settings_valid_frame_rate(number)) settings->frame_rate = number;
        else if (strcmp(key, "speed") == 0 && settings_valid_speed(number)) settings->speed = number;
        else if (strcmp(key, "hd") == 0 && settings_valid_hd(number)) settings->hd = number;
        else if (strcmp(key, "lcd_filter") == 0 && settings_valid_lcd_filter(number)) settings->lcd_filter = number;
        else if (strcmp(key, "phone") == 0 && settings_valid_phone(number)) settings->phone = number;
        else if (strcmp(key, "volume") == 0) {
            if (number < 0) number = 0;
            if (number > 100) number = 100;
            settings->volume = number;
        } else if (strcmp(key, "data_dir") == 0) {
            snprintf(settings->data_dir, sizeof(settings->data_dir), "%s", value);
        } else if (strcmp(key, "last_jar") == 0) {
            snprintf(settings->last_jar, sizeof(settings->last_jar), "%s", value);
        } else if (strncmp(key, "map_", 4) == 0) {
            int source = parse_int(key + 4, -1);
            if (source >= 0 && source < MAP_SOURCE_COUNT && settings_valid_mapping(number)) {
                settings->mapping[source] = number;
            }
        }
    }
    fclose(file);
    /* Migration from the first default map (L2=1, R2=3, right stick 7/9) to
     * the current one (L2=7, R2=9, right stick left/right = * and #).  Only
     * untouched defaults are converted, so a custom mapping is never lost. */
    if (mapping_version < 2) {
        if (settings->mapping[PAD_L2] == J2ME_TARGET_KEY_1) settings->mapping[PAD_L2] = J2ME_TARGET_KEY_7;
        if (settings->mapping[PAD_R2] == J2ME_TARGET_KEY_3) settings->mapping[PAD_R2] = J2ME_TARGET_KEY_9;
        if (settings->mapping[PAD_RSTICK_LEFT] == J2ME_TARGET_KEY_7) settings->mapping[PAD_RSTICK_LEFT] = J2ME_TARGET_STAR;
        if (settings->mapping[PAD_RSTICK_RIGHT] == J2ME_TARGET_KEY_9) settings->mapping[PAD_RSTICK_RIGHT] = J2ME_TARGET_POUND;
    }
    if (mapping_version < 3) {
        /* v1.5.4: L1/R1 default to the 1 and 3 number keys (were * and #). */
        if (settings->mapping[PAD_L1] == J2ME_TARGET_STAR) settings->mapping[PAD_L1] = J2ME_TARGET_KEY_1;
        if (settings->mapping[PAD_R1] == J2ME_TARGET_POUND) settings->mapping[PAD_R1] = J2ME_TARGET_KEY_3;
    }
    if (mapping_version < 5) {
        /* v1.5.18: key codes now follow the phone model; the new 通用 (GENERAL)
         * model is the default and sends the J2ME Loader style -1..-5 codes.
         * The separate "key compat" option is gone. */
        settings->phone = PHONE_GENERAL;
    }
    return true;
}

bool settings_save(const Settings *settings, const char *path)
{
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    fprintf(file, "%s\n", SETTINGS_HEADER);
    fprintf(file, "position=%d\n", settings->position);
    fprintf(file, "mode=%d\n", settings->mode);
    fprintf(file, "screen_size=%d\n", settings->screen_size);
    fprintf(file, "orientation=%d\n", settings->orientation);
    fprintf(file, "sort=%d\n", settings->sort_mode);
    fprintf(file, "frame_rate=%d\n", settings->frame_rate);
    fprintf(file, "speed=%d\n", settings_valid_speed(settings->speed) ? settings->speed : GAME_SPEED_1X);
    fprintf(file, "hd=%d\n", settings_valid_hd(settings->hd) ? settings->hd : HD_RENDER_2X);
    fprintf(file, "lcd_filter=%d\n", settings_valid_lcd_filter(settings->lcd_filter) ? settings->lcd_filter : LCD_FILTER_SMOOTH);
    fprintf(file, "phone=%d\n", settings->phone);
    fprintf(file, "volume=%d\n", settings->volume);
    fprintf(file, "mapping_version=%d\n", 5);
    fprintf(file, "data_dir=%s\n", settings->data_dir);
    fprintf(file, "last_jar=%s\n", settings->last_jar);
    for (int i = 0; i < MAP_SOURCE_COUNT; ++i) {
        fprintf(file, "map_%d=%d\n", i, settings_valid_mapping(settings->mapping[i]) ? settings->mapping[i] : J2ME_TARGET_NONE);
    }
    return fclose(file) == 0;
}

const char *settings_position_label(int value, bool english)
{
    switch (value) {
        case DISPLAY_POSITION_TOP: return english ? "Top" : "顶部";
        case DISPLAY_POSITION_BOTTOM: return english ? "Bottom" : "底部";
        default: return english ? "Center" : "居中";
    }
}

/* Display modes are shown as technical tokens, which stay legible at the
 * R36S resolution in both UI languages. */
const char *settings_mode_label(int value, bool english)
{
    (void)english;
    switch (value) {
        case DISPLAY_MODE_NATIVE: return "1x";
        case DISPLAY_MODE_STRETCH: return "FULL";
        case DISPLAY_MODE_INTEGER_2X: return "2x";
        case DISPLAY_MODE_INTEGER_3X: return "3x";
        case DISPLAY_MODE_INTEGER_4X: return "4x";
        case DISPLAY_MODE_INTEGER_5X: return "5x";
        case DISPLAY_MODE_INTEGER_6X: return "6x";
        default: return "AUTO";
    }
}

const char *settings_orientation_label(int value, bool english)
{
    (void)english;
    switch (value) {
        case DISPLAY_ORIENTATION_90: return "90°";
        case DISPLAY_ORIENTATION_180: return "180°";
        case DISPLAY_ORIENTATION_270: return "270°";
        default: return "0°";
    }
}

const char *settings_phone_label(int value, bool english)
{
    switch (value) {
        case PHONE_NOKIA: return english ? "Nokia" : "诺基亚";
        case PHONE_SIEMENS: return english ? "Siemens" : "西门子";
        case PHONE_MOTOROLA: return english ? "Motorola" : "摩托罗拉";
        case PHONE_GENERAL: return english ? "General" : "通用";
        default: return english ? "Standard" : "标准";
    }
}

const char *settings_frame_rate_label(int value, bool english)
{
    switch (value) {
        case FRAME_RATE_60: return "60 FPS";
        case FRAME_RATE_30: return "30 FPS";
        case FRAME_RATE_15: return "15 FPS";
        default: return english ? "Auto" : "自动";
    }
}

const char *settings_speed_label(int value, bool english)
{
    (void)english;
    switch (value) {
        case GAME_SPEED_2X: return "2x";
        case GAME_SPEED_3X: return "3x";
        case GAME_SPEED_4X: return "4x";
        default: return "1x";
    }
}

const char *settings_hd_label(int value, bool english)
{
    (void)english;
    switch (value) {
        case HD_RENDER_2X: return "2x";
        case HD_RENDER_3X: return "3x";
        case HD_RENDER_4X: return "4x";
        default: return "1x";
    }
}

const char *settings_lcd_filter_label(int value, bool english)
{
    switch (value) {
        case LCD_FILTER_SMOOTH: return english ? "Smooth" : "细腻";
        default: return english ? "Off" : "关";
    }
}

const char *settings_sort_label(int value, bool english)
{
    switch (value) {
        case PROGRAM_SORT_NAME_DESC: return english ? "Name ↓" : "按名称↓";
        case PROGRAM_SORT_SIZE_ASC: return english ? "Size ↑" : "按大小↑";
        case PROGRAM_SORT_SIZE_DESC: return english ? "Size ↓" : "按大小↓";
        default: return english ? "Name ↑" : "按名称↑";
    }
}

const char *settings_source_label(int source, bool english)
{
    static const char *en[] = {
        "Y button", "A button", "B button", "X button",
        "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right",
        "Left stick Up", "Left stick Down", "Left stick Left", "Left stick Right", "Left stick press",
        "L1", "R1", "L2", "R2",
        "Right stick Left", "Right stick Right", "Right stick Up", "Right stick Down", "Right stick press"
    };
    static const char *zh[] = {
        "Y 键", "A 键", "B 键", "X 键",
        "十字键 上", "十字键 下", "十字键 左", "十字键 右",
        "左摇杆 上", "左摇杆 下", "左摇杆 左", "左摇杆 右", "左摇杆按下",
        "L1", "R1", "L2", "R2",
        "右摇杆 左", "右摇杆 右", "右摇杆 上", "右摇杆 下", "右摇杆按下"
    };
    if (source < 0 || source >= MAP_SOURCE_COUNT) return english ? "Button" : "按键";
    return english ? en[source] : zh[source];
}

const char *settings_target_label(int target, bool english)
{
    static const char *en[] = {
        "Left softkey", "Right softkey", "OK key", "Up", "Down", "Left", "Right",
        "Key 0", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9",
        "*", "#", "Unmapped"
    };
    static const char *zh[] = {
        "左软键", "右软键", "OK 键", "方向键 上", "方向键 下", "方向键 左", "方向键 右",
        "数字 0", "数字 1", "数字 2", "数字 3", "数字 4", "数字 5", "数字 6", "数字 7", "数字 8", "数字 9",
        "*", "#", "未映射"
    };
    if (target < 0 || target >= J2ME_TARGET_CHOICE_COUNT) return english ? "Unmapped" : "未映射";
    return english ? en[target] : zh[target];
}

int settings_selected_mapping(const Settings *settings, int source)
{
    if (source < 0 || source >= MAP_SOURCE_COUNT) return J2ME_TARGET_NONE;
    int value = settings->mapping[source];
    return settings_valid_mapping(value) ? value : J2ME_TARGET_NONE;
}

void settings_set_mapping(Settings *settings, int source, int target)
{
    if (source < 0 || source >= MAP_SOURCE_COUNT) return;
    settings->mapping[source] = settings_valid_mapping(target) ? target : J2ME_TARGET_NONE;
}

/* Key codes are chosen by the phone model (see settings_target_keycode). */
int settings_target_keycode(const Settings *settings, int target)
{
    int phone = settings ? settings->phone : PHONE_GENERAL;
    switch (target) {
        case J2ME_TARGET_SOFTLEFT:
            if (phone == PHONE_SIEMENS) return -1;
            if (phone == PHONE_MOTOROLA) return -21;
            return -6;
        case J2ME_TARGET_SOFTRIGHT:
            if (phone == PHONE_SIEMENS) return -4;
            if (phone == PHONE_MOTOROLA) return -22;
            return -7;
        case J2ME_TARGET_OK:
            if (phone == PHONE_STANDARD) return 53;
            if (phone == PHONE_MOTOROLA) return -20;
            return -5;
        case J2ME_TARGET_UP:
            if (phone == PHONE_STANDARD) return 50;
            if (phone == PHONE_SIEMENS) return -59;
            return -1;
        case J2ME_TARGET_DOWN:
            if (phone == PHONE_STANDARD) return 56;
            if (phone == PHONE_SIEMENS) return -60;
            if (phone == PHONE_MOTOROLA) return -6;
            return -2;
        case J2ME_TARGET_LEFT:
            if (phone == PHONE_STANDARD) return 52;
            if (phone == PHONE_SIEMENS) return -61;
            if (phone == PHONE_MOTOROLA) return -2;
            return -3;
        case J2ME_TARGET_RIGHT:
            if (phone == PHONE_STANDARD) return 54;
            if (phone == PHONE_SIEMENS) return -62;
            if (phone == PHONE_MOTOROLA) return -5;
            return -4;
        case J2ME_TARGET_KEY_0: return '0';
        case J2ME_TARGET_KEY_1: return '1';
        case J2ME_TARGET_KEY_2: return '2';
        case J2ME_TARGET_KEY_3: return '3';
        case J2ME_TARGET_KEY_4: return '4';
        case J2ME_TARGET_KEY_5: return '5';
        case J2ME_TARGET_KEY_6: return '6';
        case J2ME_TARGET_KEY_7: return '7';
        case J2ME_TARGET_KEY_8: return '8';
        case J2ME_TARGET_KEY_9: return '9';
        case J2ME_TARGET_STAR: return 42;
        case J2ME_TARGET_POUND: return 35;
        default: return 0;
    }
}

int settings_frame_cap(int value)
{
    switch (value) {
        case FRAME_RATE_60: return 60;
        case FRAME_RATE_30: return 30;
        case FRAME_RATE_15: return 15;
        default: return 0;
    }
}
