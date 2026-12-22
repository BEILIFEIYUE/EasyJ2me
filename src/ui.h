#ifndef EASYJ2ME_UI_H
#define EASYJ2ME_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "settings.h"
#include "logic.h"

#define EASYJ2ME_MAX_PROGRAMS 8192
#define EASYJ2ME_MAX_PATH 1024
/* v0.1.7: visible library rows (5) - also the L1/R1 page size. */
#define EASYJ2ME_LIBRARY_VISIBLE 5

typedef struct Program {
    char path[EASYJ2ME_MAX_PATH];
    char rel_path[EASYJ2ME_MAX_PATH];
    char name[256];
    char display_name[256];       /* MIDlet-1 name saved after the game was installed */
    char folder[128];
    long size;
} Program;

typedef struct ProgramList {
    Program items[EASYJ2ME_MAX_PROGRAMS];
    int count;
} ProgramList;

typedef struct J2meUi {
    void *renderer;              /* SDL_Renderer*; SDL types stay out of tests */
    int width;
    int height;
    float scale;
    float vw;
    float vh;
    bool english;
    unsigned char *font_data;
    size_t font_size;
    bool font_ready;
    int font_offset;             /* stbtt offset */
    void *texts;                 /* cache list */
    int text_count;
    void *app_icon;              /* SDL_Texture* */
    void *icons;                 /* IconTexture* cache for installed JAR icons */
    void *bg_cache;              /* SDL_Texture* cached background for (width,height) - v1.5.19 */
    int bg_cache_width;
    int bg_cache_height;
} J2meUi;

typedef enum DirectoryEntryKind {
    DIRECTORY_ENTRY_APPLY = 0,
    DIRECTORY_ENTRY_PARENT,
    DIRECTORY_ENTRY_DEFAULT,
    DIRECTORY_ENTRY_SUBDIR,
    DIRECTORY_ENTRY_PRESET        /* v0.1.2: one of the three fixed program install locations */
} DirectoryEntryKind;

typedef struct DirectoryEntry {
    int kind;
    char name[256];
    char path[EASYJ2ME_MAX_PATH];
} DirectoryEntry;

#define DIRECTORY_MAX_ENTRIES 80

typedef struct DirectoryBrowser {
    char current[EASYJ2ME_MAX_PATH];
    char error[192];
    DirectoryEntry entries[DIRECTORY_MAX_ENTRIES];
    int count;
} DirectoryBrowser;

/* The views need only the slice of application state they draw. */
typedef struct UiScene {
    const Settings *settings;
    const AppLogic *logic;
    const ProgramList *programs;
    const DirectoryBrowser *directory;
    const char *favorites;        /* newline separated relative paths */
    int library_first;            /* v0.1.7: first visible library row (sticky scroll) */
    const char *data_root;
    const char *default_data_root;
    const char *installed_root;   /* <save_dir>/j2me-data: installed name/icon cache */
    const char *version;
    const char *toast;
    bool toast_visible;
    bool starting_program;
    const char *starting_name;
    bool runtime_ready;           /* shared runtime-java + Java host files are present */
    bool about_overlay;           /* the About page (reuses OVERLAY_ROOT_MENU) */
    const char *runtime_error;
    int focus_media;              /* -1 none, else game screen drawn behind */
    void *lcd_texture;            /* SDL_Texture* of the MIDlet LCD */
    int lcd_width;
    int lcd_height;
    bool lcd_frame_valid;         /* v0.1.11: only draw the game screen once a real frame exists */
    int lcd_scale_w;              /* physical window the layout is computed for */
    int lcd_scale_h;
    int lcd_angle;
    int lcd_dst_x;
    int lcd_dst_y;
    int lcd_dst_w;
    int lcd_dst_h;
    int lcd_center_x;
    int lcd_center_y;
} UiScene;

/* Program list helpers (pure, unit-tested). */
void programs_scan(const char *root, ProgramList *list);
void programs_scan_append(const char *root, ProgramList *list);   /* v0.1.7: scan a second root, skip same file names */
void programs_sort(ProgramList *list, int mode);
bool program_is_favorite(const char *favorites, const Program *program);
int program_find_relative(const ProgramList *list, const char *relative);
void format_size(long bytes, char *out, size_t out_size);
void program_display_name(const char *filename, char *out, size_t out_size);

/* Lifecycle. */
bool ui_load_font(J2meUi *ui, const char *app_dir);
bool ui_load_app_icon(J2meUi *ui, const char *app_dir);
void ui_shutdown(J2meUi *ui);

/* Screens. */
void ui_draw_scene(J2meUi *ui, const UiScene *scene);
void ui_draw_library(J2meUi *ui, const UiScene *scene);
void ui_draw_overlay(J2meUi *ui, const UiScene *scene);
void ui_draw_loading(J2meUi *ui, const UiScene *scene);

#endif
