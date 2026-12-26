#ifndef EASYJ2ME_LOGIC_H
#define EASYJ2ME_LOGIC_H

#include "settings.h"

#define LOGIC_MAX_EFFECTS 64

typedef enum AppScreen {
    APP_SCREEN_LIBRARY = 0,
    APP_SCREEN_RUNNING = 1
} AppScreen;

typedef enum OverlayKind {
    OVERLAY_NONE = 0,
    OVERLAY_ROOT_MENU,
    OVERLAY_DISPLAY_SETTINGS,
    OVERLAY_PHONE_SETTINGS,
    OVERLAY_MAPPING_LIST,
    OVERLAY_MAPPING_PICKER,
    OVERLAY_DIRECTORY_PICKER,
    OVERLAY_CONFIRM_EXIT_GAME,
    OVERLAY_CONFIRM_EXIT_APP,
    OVERLAY_CONFIRM_HOME,
    OVERLAY_PROGRAM_MENU,
    OVERLAY_PROGRAM_SORT,
    OVERLAY_CONFIRM_DELETE_PROGRAM,
    OVERLAY_GAME_CONFIG
} OverlayKind;

/* v0.1.7: library tabs (L2/R2 switch). */
typedef enum LibraryTab {
    LIBRARY_TAB_ALL = 0,
    LIBRARY_TAB_FAVORITES = 1,
    LIBRARY_TAB_HISTORY = 2,
    LIBRARY_TAB_COUNT = 3
} LibraryTab;

#define LOGIC_LIBRARY_PAGE_ROWS 5

typedef enum LogicEffectKind {
    LOGIC_EFFECT_LOAD_PROGRAM = 1,
    LOGIC_EFFECT_EXIT_GAME,
    LOGIC_EFFECT_EXIT_APP,
    LOGIC_EFFECT_DIRECTORY_OPEN,
    LOGIC_EFFECT_DIRECTORY_ACTIVATE,
    LOGIC_EFFECT_SAVE_SETTINGS,
    LOGIC_EFFECT_J2ME_EVENT,
    LOGIC_EFFECT_REFRESH_PROGRAMS,
    LOGIC_EFFECT_SET_FAVORITE,       /* value: 1 add, 0 remove */
    LOGIC_EFFECT_SET_PROGRAM_SORT,   /* value: ProgramSortMode */
    LOGIC_EFFECT_DELETE_PROGRAM,     /* value: program index */
    LOGIC_EFFECT_APPLY_DEVICE       /* phone layout / volume changed */,
    LOGIC_EFFECT_LIBRARY_TAB,       /* value: LibraryTab selected with L2/R2 */
    LOGIC_EFFECT_UNFAVORITE_FOCUSED, /* v0.2.4: X in the Favorites tab */
    LOGIC_EFFECT_CLEAR_HISTORY       /* v0.2.4: X in the History tab */
} LogicEffectKind;

typedef struct LogicEffect {
    LogicEffectKind kind;
    int value;      /* LOAD_PROGRAM: index; J2ME_EVENT: JDK key code */
    int pressed;    /* J2ME_EVENT: 1 press, 0 release */
} LogicEffect;

typedef struct LogicEffects {
    int count;
    LogicEffect items[LOGIC_MAX_EFFECTS];
} LogicEffects;

/* Root program menu rows, in screen order. */
/* v0.1.7: the J2ME directory picker row is gone - every start scans all
 * three fixed folders, so this menu has five rows. */
#define LOGIC_ROOT_ITEMS 5
enum { ROOT_DISPLAY = 0, ROOT_MAPPING = 1, ROOT_PHONE = 2, ROOT_ABOUT = 3, ROOT_EXIT = 4 };

/* A pure state machine.  SDL input, rendering, the JAR scanner and the Java
 * host are all outside this file, so every menu rule can be unit-tested. */
/* UI scale (EasyMrp logic): 1.0 equals the 640x480 design canvas; larger
 * screens multiply every design unit by this factor.  All logical sizes below
 * are design units at 1.0, so the same UI grows proportionally. */
#ifndef EASY_UI_SCALE
#define EASY_UI_SCALE 1.0f
#endif

/* Minimum readable font: never below 24 px on a 640x480 handheld (at 1.0). */
#define FONT_CAPTION 24
#define FONT_BODY 26
#define FONT_BUTTON 26
#define FONT_TITLE 34
#define FONT_HEADER 40
#define FONT_HERO 56

typedef struct AppLogic {
    Settings *settings;
    int screen;                 /* AppScreen */
    int overlay;                /* OverlayKind */
    int root_focus;             /* 0 display, 1 mapping, 2 phone, 3 about, 4 exit */
    int library_tab;            /* v0.1.7: LibraryTab (all / favourites / history) */
    int display_focus;          /* 0 position, 1 mode, 2 orientation, 3 frame rate */
    int mapping_focus;          /* source index */
    int picker_focus;           /* target choice, including J2ME_TARGET_NONE */
    int dir_focus;              /* directory row */
    int flags;                  /* RESERVED (unused) */
    int dir_count;              /* directory rows (special rows + subdirs) */
    int program_count;
    int program_focus;
    int program_menu_focus;
    int program_sort_focus;
    int game_config_focus;      /* 0 enable switch, 1 display settings, 2 key mapping */
    int game_config_enabled;    /* mirror of the focused game's profile switch */
    int overlay_back;           /* where B returns from display/mapping (0 = root menu) */
    int phone_focus;            /* 0 phone layout, 1 volume, 2 frame rate */
    bool pad_down[PAD_COUNT];
    bool mapped_source_down[MAP_SOURCE_COUNT];
    unsigned int source_order[MAP_SOURCE_COUNT];
    unsigned int next_source_order;
    int target_refs[J2ME_TARGET_CHOICE_COUNT];
    unsigned int target_order[J2ME_TARGET_CHOICE_COUNT];
} AppLogic;

void logic_init(AppLogic *logic, Settings *settings, int program_count, bool running);
void logic_set_library(AppLogic *logic, int program_count);
void logic_set_running(AppLogic *logic);
void logic_update_program_count(AppLogic *logic, int program_count);
void logic_set_directory_count(AppLogic *logic, int dir_count);
void logic_move_program_focus(AppLogic *logic, int delta);
void logic_handle_button(AppLogic *logic, int pad, bool pressed, LogicEffects *effects);
int logic_mapping_visible_first(const AppLogic *logic, int visible_rows);
int logic_display_visible_first(const AppLogic *logic, int visible_rows);
int logic_picker_visible_first(const AppLogic *logic, int visible_rows);
int logic_mapping_count(void);
int logic_picker_count(void);
/* Applies Gizlet OS's GIZLET_SWAP_AB convention before any menu or J2ME rule
 * sees the physical input.  Only A and B trade places. */
int logic_effective_pad(int pad, bool swap_ab);
/* SDL labels south as A and east as B; Gizlet OS labels east as A and south
 * as B.  Convert an SDL A/B face-button event to the Gizlet baseline. */
int logic_sdl_ab_to_pad(bool sdl_button_a);

/* 8-way direction synthesis: J2ME only knows four direction keys, so a
 * diagonal sends the two matching keys.  This resolves a physical direction
 * set into the keys a MIDlet should see, including the "only one direction at
 * a time" fallback used when a MIDlet drops diagonals. */
typedef struct DirectionState {
    bool committed[4];   /* up, down, left, right pressed physically */
    bool blocked;        /* MIDlet cannot take both axes at once */
} DirectionState;

/* Fills out[0..3] (up, down, left, right) with the directions to hold:
 * orthogonals both pass, opposites keep the newest, and while `blocked` only
 * the newest axis is kept. */
void logic_direction_keys(const DirectionState *state, const unsigned int order[4], bool out[4]);

#endif
