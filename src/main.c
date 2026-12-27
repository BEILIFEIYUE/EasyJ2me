/*
 * EasyJ2me: a button-first J2ME (MIDP 2.0 / CLDC) game player for Gizlet OS.
 *
 * This file owns the SDL window, controller/keyboard input, the program
 * library, the EasyMrp-style menus, the shared Java host lifetime and audio
 * output.  The J2ME engine runs inside the embedded FreeJ2ME host in the
 * shared Gizlet runtime-java (OpenJDK 21); src/host.c describes the exchange protocol.
 */
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <pthread.h>
#endif

#include "host.h"
#include "layout.h"
#include "logic.h"
#include "port.h"
#include "settings.h"
#include "ui.h"

#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>

#define EASYJ2ME_VERSION "0.3.0"
#define MAX_PATH_LEN 1024
#define FAVORITES_MAX 16384
/* 8-way pad synthesis: the D-pad and the left stick are merged into one
 * logical 8-way direction set for the MIDlet (J2ME itself only has 4-way key
 * codes, so a diagonal sends the two matching direction keys).  A short hold
 * gate keeps two accidental adjacent buttons pressed within one frame from
 * turning into a diagonal, and a MIDlet that only understands one direction at
 * a time still gets the newest one instead of losing both. */
#define DIR_GATE_MS 55
#define DIR_NO_DIAG_MS 110
#define DIR_FRAME_MS 16

#define GAME_PROFILE_MAX 32

/* Per-game configuration ("游戏专属配置"), keyed by the JAR's relative path.
 * enabled == 0 means the game uses the global Settings; enabled == 1 means the
 * per-game display settings and key mapping below are used instead. */
typedef struct GameProfile {
    char rel_path[512];
    int enabled;
    int screen_size;
    int position;
    int mode;
    int orientation;
    int frame_rate;
    int speed;
    int hd;
    int lcd_filter;
    int mapping[MAP_SOURCE_COUNT];
} GameProfile;

typedef struct App {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *lcd_texture;
    SDL_GameController *controller;
    SDL_AudioDeviceID audio_dev;
    int window_width;
    int window_height;
    bool running;
    bool dirty;
    bool capture_mode;
    bool english;
    bool swap_ab;

    J2meUi ui;
    Settings settings;
    GameProfile profiles[GAME_PROFILE_MAX];
    int profile_count;
    Settings game_settings;      /* edit buffer / effective settings of an enabled profile */
    int editing_profile;         /* profile being edited in the game-config menu, -1 none */
    int active_profile;          /* enabled profile of the running game, -1 none */
    AppLogic logic;
    ProgramList programs;
    char favorites[FAVORITES_MAX];
    char history[8192];            /* v0.1.7: most recent first, absolute rel_path keys */
    DirectoryBrowser directory;
    int library_first;             /* v0.1.7: sticky scroll offset of the library list */
    int lib_repeat_pad;            /* v0.1.7: library direction auto-repeat state */
    Uint64 lib_repeat_start_ms;
    Uint64 lib_repeat_next_ms;

    char app_dir[MAX_PATH_LEN];
    char save_dir[MAX_PATH_LEN];
    char settings_path[MAX_PATH_LEN];
    char java_bin[MAX_PATH_LEN];
    char toolset_dir[MAX_PATH_LEN];
    char java_resolved_tmp[MAX_PATH_LEN];
    char data_dir[MAX_PATH_LEN];
    char classpath[2600];
    char data_root[MAX_PATH_LEN];
    char default_data_root[MAX_PATH_LEN];
    char jar_root[MAX_PATH_LEN];
    char forced_root[MAX_PATH_LEN];
    char capture_dir[MAX_PATH_LEN];
    char scenario[64];
    char font_override[MAX_PATH_LEN];

    bool host_started;
    bool host_failed;
    bool host_status_ready;
    bool host_status_ok;
    char host_error[512];
    Uint64 host_start_ms;
    Uint64 host_status_check_ms;
    int sent_speed;              /* virtual clock speed last sent to the host */
    char host_media_dir[MAX_PATH_LEN];
    HostStatus host_status;

    int pending_load_index;
    bool starting_program;
    char starting_name[256];
    char starting_rel[512];
    bool host_wait_start;          /* host launched, waiting for session files (non-blocking) */
    Uint64 host_wait_deadline;
    bool runtime_available;
    bool about_overlay;
    char runtime_error[512];

    uint16_t *lcd_pixels;          /* newest frame, device resolution, RGB565 */
    size_t lcd_pixels_cap;         /* capacity of lcd_pixels in pixels */
    int lcd_width;                 /* logical LCD size the MIDlet sees */
    int lcd_height;
    int frame_width;               /* frame file size = logical size * hd_scale */
    int frame_height;
    int hd_scale;                  /* supersampling factor handed to the host */
    bool frame_dirty;
    bool lcd_frame_valid;          /* v0.1.11: a real frame has arrived for this game */

    bool source_down[MAP_SOURCE_COUNT];
    int source_key[MAP_SOURCE_COUNT];
    /* logical 8-way directions: physical D-pad / stick requests + what is sent */
    bool dir_req[4];              /* up, down, left, right held on any input */
    unsigned int dir_req_time[4];
    bool dir_pending[4];          /* press waiting for the gate (paired press) */
    bool dir_committed[4];        /* set currently pressed as physical directions */
    bool dir_sent[4];             /* direction keys actually sent to the MIDlet */
    bool dir_ignore[4];           /* suppressed by the no-diagonal guard */
    bool dir_blocked;             /* guard active: only one axis is sent */
    bool dir_tick_active;         /* a pending press still needs a tick */
    bool dir_guard;               /* watching a just-committed direction */
    unsigned int dir_guard_until;
    int left_sector;
    int right_sector;
    Sint16 left_ax_x, left_ax_y, right_ax_x, right_ax_y;
    Uint64 focus_release_deadline_ms;
    Uint64 last_present_ms;
    int frame_cap;

    SDL_Texture *shader_texture;
    int shader_w;
    int shader_h;
    uint32_t *shader_pixels;
    size_t shader_capacity;
    uint32_t *shader_tmp;
    size_t shader_tmp_capacity;
    uint32_t *shader_logical;
    size_t shader_logical_capacity;
    unsigned char *shader_detail;
    size_t shader_detail_capacity;

    char toast[512];
    Uint32 toast_until;
} App;

/* per-game profile helpers, defined further below */
static const Settings *app_cur_settings(const App *app);
static void app_end_active_profile(App *app);
static void profile_save(App *app);
static void app_tick_maintenance(App *app);
static bool app_ensure_frame_buffer(App *app, int width, int height);

static App *g_app = NULL;

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------- */

static bool file_exists(const char *path)
{
    easy_stat_t st;
    return path && *path && easy_stat(path, &st) == 0;
}

static bool directory_exists(const char *path)
{
    easy_stat_t st;
    if (!path || !*path) return false;
    if (easy_stat(path, &st) != 0) return false;
#ifdef _WIN32
    return (st.st_mode & _S_IFDIR) != 0;
#else
    return S_ISDIR(st.st_mode);
#endif
}

static void join_path(char *out, size_t out_size, const char *a, const char *b)
{
    if (!b || !*b) { snprintf(out, out_size, "%s", a); return; }
    size_t n = a ? strlen(a) : 0;
    if (n > 0 && (a[n - 1] == '/' || a[n - 1] == '\\')) snprintf(out, out_size, "%s%s", a, b);
    else snprintf(out, out_size, "%s/%s", a ? a : "", b);
}

static bool ensure_dir(const char *path)
{
    if (directory_exists(path)) return true;
    char work[MAX_PATH_LEN];
    snprintf(work, sizeof(work), "%s", path);
    size_t n = strlen(work);
    while (n > 1 && (work[n - 1] == '/' || work[n - 1] == '\\')) work[--n] = '\0';
    for (char *p = work + 1; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            bool drive = (strlen(work) == 2 && work[1] == ':');
            if (!drive && !directory_exists(work)) easy_mkdir(work);
            *p = saved;
        }
    }
    if (!directory_exists(work)) easy_mkdir(work);
    return directory_exists(work);
}

static bool remove_tree(const char *path)
{
    if (!directory_exists(path)) return true;
#ifdef _WIN32
    char pattern[MAX_PATH_LEN + 4];
    snprintf(pattern, sizeof(pattern), "%s/*", path);
    struct _finddata_t data;
    intptr_t handle = _findfirst(pattern, &data);
    if (handle != -1) {
        do {
            if (strcmp(data.name, ".") == 0 || strcmp(data.name, "..") == 0) continue;
            char child[MAX_PATH_LEN];
            join_path(child, sizeof(child), path, data.name);
            if (data.attrib & _A_SUBDIR) remove_tree(child);
            else remove(child);
        } while (_findnext(handle, &data) == 0);
        _findclose(handle);
    }
    return easy_rmdir(path) == 0;
#else
    DIR *dir = opendir(path);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            char child[MAX_PATH_LEN];
            join_path(child, sizeof(child), path, entry->d_name);
            struct stat st;
            if (lstat(child, &st) == 0) {
                if (S_ISDIR(st.st_mode)) remove_tree(child);
                else easy_unlink(child);
            }
        }
        closedir(dir);
    }
    return easy_rmdir(path) == 0;
#endif
}

static const char *tr(bool english, const char *zh, const char *en)
{
    return english ? en : zh;
}

static void app_set_toast(App *app, const char *message, Uint32 duration_ms)
{
    /* v0.1.9: every toast is shown for two seconds (the callers' duration hint
     * is ignored). */
    (void)duration_ms;
    snprintf(app->toast, sizeof(app->toast), "%s", message ? message : "");
    app->toast_until = SDL_GetTicks() + 2000;
    app->dirty = true;
}

static void app_favorites_path(const App *app, char *out, size_t out_size)
{
    join_path(out, out_size, app->save_dir, "favorites.txt");
}

static void app_load_favorites(App *app)
{
    app->favorites[0] = '\0';
    char path[MAX_PATH_LEN];
    app_favorites_path(app, path, sizeof(path));
    FILE *file = fopen(path, "rb");
    if (!file) return;
    size_t got = fread(app->favorites, 1, sizeof(app->favorites) - 1, file);
    app->favorites[got] = '\0';
    fclose(file);
}

static void app_write_favorites(const App *app)
{
    char path[MAX_PATH_LEN];
    app_favorites_path(app, path, sizeof(path));
    FILE *file = fopen(path, "wb");
    if (!file) return;
    size_t length = strlen(app->favorites);
    fwrite(app->favorites, 1, length, file);
    fclose(file);
}

static void favorites_remove(App *app, const char *relative)
{
    char next[FAVORITES_MAX];
    next[0] = '\0';
    size_t used = 0;
    size_t target = strlen(relative);
    const char *p = app->favorites;
    while (*p) {
        const char *newline = strchr(p, '\n');
        size_t length = newline ? (size_t)(newline - p) : strlen(p);
        if (!(length == target && strncmp(p, relative, length) == 0)) {
            if (used + length + 2 < sizeof(next)) {
                memcpy(next + used, p, length);
                used += length;
                next[used++] = '\n';
                next[used] = '\0';
            }
        }
        if (!newline) break;
        p = newline + 1;
    }
    snprintf(app->favorites, sizeof(app->favorites), "%s", next);
    app_write_favorites(app);
}

static void app_toggle_favorite(App *app, bool add)
{
    if (app->logic.program_focus < 0 || app->logic.program_focus >= app->programs.count) return;
    const Program *program = &app->programs.items[app->logic.program_focus];
    bool present = program_is_favorite(app->favorites, program);
    char message[512];
    if (add && present) {
        snprintf(message, sizeof(message), tr(app->english, "“%s”已在收藏中", "\"%s\" is already a favorite"), program->name);
        app_set_toast(app, message, 2000);
        return;
    }
    if (!add && !present) {
        snprintf(message, sizeof(message), tr(app->english, "“%s”尚未收藏", "\"%s\" is not a favorite"), program->name);
        app_set_toast(app, message, 2000);
        return;
    }
    if (add) {
        size_t used = strlen(app->favorites);
        size_t need = strlen(program->rel_path) + 1;
        if (used + need + 1 >= sizeof(app->favorites)) {
            app_set_toast(app, tr(app->english, "收藏列表已满", "Favorites list is full"), 2500);
            return;
        }
        memcpy(app->favorites + used, program->rel_path, need - 1);
        app->favorites[used + need - 1] = '\n';
        app->favorites[used + need] = '\0';
        app_write_favorites(app);
    } else {
        favorites_remove(app, program->rel_path);
    }
    snprintf(message, sizeof(message), add ? tr(app->english, "已收藏“%s”", "Added \"%s\" to favorites")
                                          : tr(app->english, "已取消收藏“%s”", "Removed \"%s\" from favorites"),
             program->name);
    app_set_toast(app, message, 2200);
}

/* v0.1.7: recent-play history (the "历史" library tab).  One absolute JAR key per
 * line, most recent first. */
static void app_history_path(const App *app, char *out, size_t out_size)
{
    join_path(out, out_size, app->save_dir, "history.txt");
}

static void app_load_history(App *app)
{
    app->history[0] = '\0';
    char path[MAX_PATH_LEN];
    app_history_path(app, path, sizeof(path));
    FILE *file = fopen(path, "rb");
    if (!file) return;
    size_t got = fread(app->history, 1, sizeof(app->history) - 1, file);
    app->history[got] = '\0';
    fclose(file);
}

static void app_write_history(const App *app)
{
    char path[MAX_PATH_LEN];
    app_history_path(app, path, sizeof(path));
    FILE *file = fopen(path, "wb");
    if (!file) return;
    fwrite(app->history, 1, strlen(app->history), file);
    fclose(file);
}

static void history_remove(App *app, const char *key)
{
    char next[8192];
    next[0] = '\0';
    size_t used = 0, target = strlen(key);
    const char *p = app->history;
    while (*p) {
        const char *newline = strchr(p, '\n');
        size_t length = newline ? (size_t)(newline - p) : strlen(p);
        if (!(length == target && strncmp(p, key, length) == 0)) {
            if (used + length + 2 < sizeof(next)) {
                memcpy(next + used, p, length);
                used += length;
                next[used++] = '\n';
                next[used] = '\0';
            }
        }
        if (!newline) break;
        p = newline + 1;
    }
    snprintf(app->history, sizeof(app->history), "%s", next);
    app_write_history(app);
}

static void app_history_add(App *app, const char *key)
{
    if (!key || !*key) return;
    char next[8192];
    int used = snprintf(next, sizeof(next), "%s\n", key);
    if (used <= 0 || (size_t)used >= sizeof(next)) return;
    size_t target = strlen(key);
    const char *p = app->history;
    while (*p) {
        const char *newline = strchr(p, '\n');
        size_t length = newline ? (size_t)(newline - p) : strlen(p);
        if (!(length == target && strncmp(p, key, length) == 0) &&
            (size_t)used + length + 2 < sizeof(next)) {
            memcpy(next + used, p, length);
            used += (int)length;
            next[used++] = '\n';
            next[used] = '\0';
        }
        if (!newline) break;
        p = newline + 1;
    }
    snprintf(app->history, sizeof(app->history), "%s", next);
    app_write_history(app);
}

/* v0.1.2: every program gets its own writable data folder, named after the JAR
 * file (without the .jar suffix), inside the app's own data area:
 *   <save_dir>/j2me-data/<jar name>/
 * The Java host uses it as MobilePlatform.dataPath, so RecordStore data of the
 * game lands there.  The same folder is removed together with the JAR. */
static void app_game_data_dir(const App *app, const char *jar_path, char *out, size_t out_size)
{
    const char *base = jar_path ? jar_path : "";
    const char *slash = strrchr(base, '/');
    const char *bslash = strrchr(base, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (slash) base = slash + 1;
    char stem[300];
    snprintf(stem, sizeof(stem), "%s", base);
    size_t n = strlen(stem);
    if (n > 4 && easy_strcasecmp(stem + n - 4, ".jar") == 0) stem[n - 4] = '\0';
    for (char *c = stem; *c; ++c) { if (*c == '/' || *c == '\\') *c = '_'; }
    if (!stem[0]) snprintf(stem, sizeof(stem), "%s", "game");
    char home[1024];
    join_path(home, sizeof(home), app->save_dir, "j2me-data");
    join_path(out, out_size, home, stem);
}

/* v0.3.0: the Java host saves the MIDlet-1 name and its JAR icon when a game
 * is installed.  Load that name for the list (the identity/path name stays
 * the JAR file stem, so installed folders and favourites keep working). */
static void app_apply_installed_metadata(App *app)
{
    for (int i = 0; i < app->programs.count; ++i) {
        Program *p = &app->programs.items[i];
        if (!p->display_name[0]) snprintf(p->display_name, sizeof(p->display_name), "%s", p->name);
        char game_dir[MAX_PATH_LEN];
        app_game_data_dir(app, p->path, game_dir, sizeof(game_dir));
        char meta_path[MAX_PATH_LEN + 32];
        join_path(meta_path, sizeof(meta_path), game_dir, "easyj2me-name.txt");
        FILE *f = fopen(meta_path, "rb");
        if (!f) continue;
        char value[256];
        size_t n = fread(value, 1, sizeof(value) - 1, f);
        fclose(f);
        while (n > 0 && (value[n - 1] == '\r' || value[n - 1] == '\n' ||
                         value[n - 1] == ' ' || value[n - 1] == '\t')) --n;
        if (n == 0) continue;
        value[n] = '\0';
        snprintf(p->display_name, sizeof(p->display_name), "%s", value);
    }
}

static const char *app_program_label(const Program *p)
{
    return p && p->display_name[0] ? p->display_name : (p ? p->name : "");
}

static void app_delete_program(App *app, int index)
{
    if (index < 0 || index >= app->programs.count) return;
    Program program = app->programs.items[index];
    if (remove(program.path) != 0) {
        char message[512];
        snprintf(message, sizeof(message), tr(app->english, "无法删除 %s", "Could not delete %s"), program.name);
        app_set_toast(app, message, 3500);
        return;
    }
    favorites_remove(app, program.rel_path);
    history_remove(app, program.rel_path);
    {
        char game_data[1024];
        app_game_data_dir(app, program.path, game_data, sizeof(game_data));
        remove_tree(game_data);
    }
    char message[512];
    snprintf(message, sizeof(message), tr(app->english, "已删除 %s", "Deleted %s"), program.name);
    app_set_toast(app, message, 2600);
}

static void discover_programs(App *app)
{
    /* v0.1.7: every start merges the JARs of the three player folders and of the
     * app's own installed/data folder (j2me-data).  No directory setting. */
    memset(&app->programs, 0, sizeof(app->programs));
    if (app->forced_root[0]) {
        snprintf(app->jar_root, sizeof(app->jar_root), "%s", app->forced_root);
        programs_scan_append(app->forced_root, &app->programs);
    } else if (getenv("GIZLET_APP_DIR")) {
        static const char *const roots[] = { "/home/EasyJ2me", "/media/tf1/EasyJ2me", "/media/tf2/EasyJ2me" };
        for (int i = 0; i < 3; ++i) programs_scan_append(roots[i], &app->programs);
        snprintf(app->jar_root, sizeof(app->jar_root), "%s", roots[0]);
    } else {
        char dev_root[MAX_PATH_LEN];
        join_path(dev_root, sizeof(dev_root), app->save_dir, "j2me");
        snprintf(app->jar_root, sizeof(app->jar_root), "%s", dev_root);
        programs_scan_append(dev_root, &app->programs);
    }
    {
        char installed[MAX_PATH_LEN];
        join_path(installed, sizeof(installed), app->save_dir, "j2me-data");
        programs_scan_append(installed, &app->programs);
    }
    app_apply_installed_metadata(app);
    programs_sort(&app->programs, app->settings.sort_mode);
}

/* v0.1.7: favourites, game profiles and last_jar used to store the path relative
 * to one root ("games/Game.jar").  The merged library uses the absolute path as
 * the key; translate an old relative key by a path-suffix match. */
static const Program *app_program_by_legacy_key(App *app, const char *key)
{
    if (!key || !*key) return NULL;
    for (int i = 0; i < app->programs.count; ++i) {
        if (strcmp(app->programs.items[i].rel_path, key) == 0) return &app->programs.items[i];
    }
    size_t lk = strlen(key);
    for (int i = 0; i < app->programs.count; ++i) {
        const char *pp = app->programs.items[i].path;
        size_t lp = strlen(pp);
        if (lp > lk && (pp[lp - lk - 1] == '/' || pp[lp - lk - 1] == '\\') &&
            strcmp(pp + lp - lk, key) == 0) return &app->programs.items[i];
    }
    return NULL;
}

static void app_migrate_legacy_keys(App *app)
{
    bool fav_changed = false;
    char fav[16384];
    size_t fo = 0;
    const char *p = app->favorites;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && len < 1024) {
            char key[1024];
            memcpy(key, p, len);
            key[len] = '\0';
            const Program *found = app_program_by_legacy_key(app, key);
            const char *use = found ? found->rel_path : key;
            size_t un = strlen(use);
            if (fo + un + 2 < sizeof(fav)) {
                memcpy(fav + fo, use, un);
                fo += un;
                fav[fo++] = '\n';
                if (strcmp(use, key) != 0) fav_changed = true;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    fav[fo] = '\0';
    if (fav_changed) {
        snprintf(app->favorites, sizeof(app->favorites), "%s", fav);
        app_write_favorites(app);
    }
    bool prof_changed = false;
    for (int i = 0; i < app->profile_count; ++i) {
        const Program *found = app_program_by_legacy_key(app, app->profiles[i].rel_path);
        if (found && strcmp(found->rel_path, app->profiles[i].rel_path) != 0) {
            snprintf(app->profiles[i].rel_path, sizeof(app->profiles[i].rel_path), "%s", found->rel_path);
            prof_changed = true;
        }
    }
    if (prof_changed) profile_save(app);
    if (app->settings.last_jar[0]) {
        const Program *found = app_program_by_legacy_key(app, app->settings.last_jar);
        if (found && strcmp(found->rel_path, app->settings.last_jar) != 0) {
            snprintf(app->settings.last_jar, sizeof(app->settings.last_jar), "%s", found->rel_path);
            settings_save(&app->settings, app->settings_path);
        }
    }
}

/* v0.1.7: the library view of the selected tab.  The merged list stays in sort
 * order for 全部/收藏; 历史 is ordered by history.txt (most recent first). */
static void app_filter_programs(App *app)
{
    int tab = app->logic.library_tab;
    if (tab == LIBRARY_TAB_FAVORITES) {
        int w = 0;
        for (int i = 0; i < app->programs.count; ++i) {
            if (program_is_favorite(app->favorites, &app->programs.items[i])) {
                if (w != i) app->programs.items[w] = app->programs.items[i];
                ++w;
            }
        }
        app->programs.count = w;
    } else if (tab == LIBRARY_TAB_HISTORY) {
        ProgramList *tmp = (ProgramList *)malloc(sizeof(ProgramList));
        if (!tmp) { app->programs.count = 0; return; }
        tmp->count = 0;
        const char *p = app->history;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            if (len > 0 && len < 1024) {
                char key[1024];
                memcpy(key, p, len);
                key[len] = '\0';
                int idx = program_find_relative(&app->programs, key);
                if (idx >= 0 && tmp->count < EASYJ2ME_MAX_PROGRAMS)
                    tmp->items[tmp->count++] = app->programs.items[idx];
            }
            if (!nl) break;
            p = nl + 1;
        }
        if (tmp->count > 0) memcpy(app->programs.items, tmp->items, (size_t)tmp->count * sizeof(Program));
        app->programs.count = tmp->count;
        free(tmp);
    }
}

/* v0.1.7: sticky scroll - the window only moves when the focus reaches the top
 * or bottom row (no more "focus always on the third line"). */
static void app_sync_library_scroll(App *app)
{
    int total = app->programs.count;
    int visible = EASYJ2ME_LIBRARY_VISIBLE;
    int focus = app->logic.program_focus;
    if (total <= 0) { app->library_first = 0; return; }
    int max_first = total > visible ? total - visible : 0;
    if (app->library_first < 0) app->library_first = 0;
    if (app->library_first > max_first) app->library_first = max_first;
    if (focus < app->library_first) app->library_first = focus;
    if (focus >= app->library_first + visible) app->library_first = focus - visible + 1;
    if (app->library_first < 0) app->library_first = 0;
    if (app->library_first > max_first) app->library_first = max_first;
}

static int find_last_program(const App *app)
{
    if (!app->settings.last_jar[0]) return -1;
    int idx = program_find_relative(&app->programs, app->settings.last_jar);
    if (idx >= 0) return idx;
    const char *base = strrchr(app->settings.last_jar, '/');
    base = base ? base + 1 : app->settings.last_jar;
    for (int i = 0; i < app->programs.count; ++i) {
        if (strcmp(app->programs.items[i].name, base) == 0) return i;
    }
    return -1;
}

static void app_refresh_programs(App *app, bool keep_focus)
{
    char kept[512];
    kept[0] = '\0';
    if (keep_focus && app->logic.program_focus >= 0 && app->logic.program_focus < app->programs.count) {
        snprintf(kept, sizeof(kept), "%s", app->programs.items[app->logic.program_focus].rel_path);
    }
    discover_programs(app);
    app_filter_programs(app);
    int focus = kept[0] ? program_find_relative(&app->programs, kept) : -1;
    if (focus < 0) focus = find_last_program(app);
    if (focus < 0) focus = 0;
    logic_update_program_count(&app->logic, app->programs.count);
    app->logic.program_focus = focus;
    app_sync_library_scroll(app);
}

#ifdef _WIN32
#define EASY_EXE_SUFFIX ".exe"
#else
#define EASY_EXE_SUFFIX ""
#endif

/* ------------------------------------------------------------------------- */
/* Paths, settings and the shared Java runtime                               */
/* ------------------------------------------------------------------------- */

/* v0.3.0: EasyJ2me no longer bundles OpenJDK 8.  It declares the shared
 * Gizlet runtime github.com/gizlet/runtime-java (OpenJDK 21 JRE) in gizlet.toml;
 * Gizlet OS mounts it read-only and describes it in GIZLET_RUNTIMES_JSON:
 *   [{"id":"io.gizlet.runtime-java","mount_names":[...],"path":"/run/gizlet/mnt/..."}]
 * Locate that path and run <path>/bin/java. */
static const char *json_skip_space(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    return p;
}

/* Extracts a string field from one JSON object (start..end).  Handles the
 * simple backslash escapes; Gizlet runtime paths contain none in practice. */
static bool json_object_string(const char *start, const char *end, const char *key, char *out, size_t out_size)
{
    if (!start || !end || !out || out_size == 0) return false;
    out[0] = '\0';
    char pattern[48];
    int pn = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    if (pn <= 0 || (size_t)pn >= sizeof(pattern)) return false;
    const char *p = start;
    while (p < end) {
        const char *k = strstr(p, pattern);
        if (!k || k + pn > end) return false;
        const char *q = json_skip_space(k + pn, end);
        if (q < end && *q == ':') {
            q = json_skip_space(q + 1, end);
            if (q < end && *q == '"') {
                ++q;
                size_t o = 0;
                while (q < end && *q != '"') {
                    char ch = *q++;
                    if (ch == '\\' && q < end) {
                        char esc = *q++;
                        if (esc == 'n') ch = '\n';
                        else if (esc == 't') ch = '\t';
                        else if (esc == 'r') ch = '\r';
                        else ch = esc;
                    }
                    if (o + 1 < out_size) out[o++] = ch;
                }
                out[o] = '\0';
                return true;
            }
        }
        p = k + 1;
    }
    return false;
}

/* Finds the mount path of runtime-java in GIZLET_RUNTIMES_JSON. */
static bool runtime_java_mount_path(char *out, size_t out_size)
{
    const char *json = getenv("GIZLET_RUNTIMES_JSON");
    if (!json || !*json || !out || out_size == 0) return false;
    const char *p = json;
    while ((p = strchr(p, '{')) != NULL) {
        const char *end = strchr(p, '}');
        if (!end) break;
        char id[128];
        char path[MAX_PATH_LEN];
        if (json_object_string(p, end, "id", id, sizeof(id)) &&
            json_object_string(p, end, "path", path, sizeof(path)) &&
            (strcmp(id, "io.gizlet.runtime-java") == 0 ||
             strcmp(id, "github.com/gizlet/runtime-java") == 0)) {
            snprintf(out, out_size, "%s", path);
            return true;
        }
        p = end + 1;
    }
    return false;
}

/* Derives JAVA_HOME from <home>/bin/java[.exe]; empty when it is not a JRE. */
static void java_home_from_bin(const char *java_bin, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!java_bin || !*java_bin) return;
    char temp[MAX_PATH_LEN];
    snprintf(temp, sizeof(temp), "%s", java_bin);
    char *slash = strrchr(temp, '/');
    char *backslash = strrchr(temp, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (!slash) return;
    *slash = '\0';
    slash = strrchr(temp, '/');
    backslash = strrchr(temp, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (!slash || strcmp(slash + 1, "bin") != 0) return;
    *slash = '\0';
    snprintf(out, out_size, "%s", temp);
}

/* Finds the Java launcher.  Order: EASYJ2ME_JAVA (workstation override), the
 * shared runtime-java mount from GIZLET_RUNTIMES_JSON, JAVA_HOME,
 * GIZLET_TOOLSET_* mounts, PATH (development workstations only). */
static void app_resolve_java(App *app)
{
    char candidate[MAX_PATH_LEN];
    if (!app->toolset_dir[0]) snprintf(app->toolset_dir, sizeof(app->toolset_dir), "%s/runtime", app->app_dir);

    const char *env_java = getenv("EASYJ2ME_JAVA");
    if (!app->java_bin[0] && env_java && *env_java && file_exists(env_java))
        snprintf(app->java_bin, sizeof(app->java_bin), "%s", env_java);

    if (!app->java_bin[0]) {
        char mount[MAX_PATH_LEN];
        if (runtime_java_mount_path(mount, sizeof(mount))) {
#ifdef _WIN32
            join_path(candidate, sizeof(candidate), mount, "bin/java.exe");
#else
            join_path(candidate, sizeof(candidate), mount, "bin/java");
#endif
            if (file_exists(candidate)) snprintf(app->java_bin, sizeof(app->java_bin), "%s", candidate);
        }
    }

    if (!app->java_bin[0]) {
        const char *home = getenv("JAVA_HOME");
        if (home && *home) {
#ifdef _WIN32
            snprintf(candidate, sizeof(candidate), "%s/bin/java.exe", home);
#else
            snprintf(candidate, sizeof(candidate), "%s/bin/java", home);
#endif
            if (file_exists(candidate)) snprintf(app->java_bin, sizeof(app->java_bin), "%s", candidate);
        }
    }
    if (!app->java_bin[0]) {
        for (char **env = environ; env && *env; ++env) {
            if (strncmp(*env, "GIZLET_TOOLSET_", 15) != 0) continue;
            const char *value = strchr(*env, '=');
            if (!value || !value[1]) continue;
#ifdef _WIN32
            snprintf(candidate, sizeof(candidate), "%s\\bin\\java.exe", value + 1);
#else
            snprintf(candidate, sizeof(candidate), "%s/bin/java", value + 1);
#endif
            if (file_exists(candidate)) {
                snprintf(app->java_bin, sizeof(app->java_bin), "%s", candidate);
                snprintf(app->toolset_dir, sizeof(app->toolset_dir), "%s", value + 1);
                break;
            }
        }
    }
    if (!app->java_bin[0]) {
        const char *path = getenv("PATH");
        while (path && *path && !app->java_bin[0]) {
            size_t n = strcspn(path, ";:");
            if (n > 0 && n + 16 < sizeof(candidate)) {
                memcpy(candidate, path, n);
                candidate[n] = '\0';
#ifdef _WIN32
                join_path(app->java_resolved_tmp, sizeof(app->java_resolved_tmp), candidate, "java.exe");
#else
                join_path(app->java_resolved_tmp, sizeof(app->java_resolved_tmp), candidate, "java");
#endif
                if (file_exists(app->java_resolved_tmp)) {
                    snprintf(app->java_bin, sizeof(app->java_bin), "%s", app->java_resolved_tmp);
                }
            }
            path += n;
            while (*path == ';' || *path == ':') ++path;
        }
    }
}

/* Counts .jar files (recursively, up to depth 4) below dir; 0 on any error. */
static int count_jars_in(const char *dir, int depth)
{
#ifdef _WIN32
    (void)dir; (void)depth; return 0;
#else
    DIR *d = opendir(dir);
    if (!d) return 0;
    int count = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[MAX_PATH_LEN];
        join_path(path, sizeof(path), dir, e->d_name);
        struct stat st;
        if (lstat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 4) count += count_jars_in(path, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            size_t n = strlen(e->d_name);
            if (n > 4 && easy_strcasecmp(e->d_name + n - 4, ".jar") == 0) ++count;
        }
        if (count > 0) break;
    }
    closedir(d);
    return count;
#endif
}

/* One-time move of the library: when the new TF-card default has no JARs yet
 * but the old /home/EasyJ2me default does, copy them over (the old folder is
 * left untouched).  A marker in the save dir makes this run only once, so a
 * game the player later deletes from the new folder is not resurrected. */
static void migrate_legacy_jars_once(App *app, const char *new_root)
{
#ifndef _WIN32
    char marker[MAX_PATH_LEN];
    join_path(marker, sizeof(marker), app->save_dir, ".migrated-tf1");
    if (file_exists(marker)) return;
    const char *legacy = "/home/EasyJ2me";
    if (strcmp(new_root, legacy) != 0 && count_jars_in(new_root, 0) == 0 && count_jars_in(legacy, 0) > 0) {
        char cmd[MAX_PATH_LEN * 2 + 64];
        snprintf(cmd, sizeof(cmd), "cp -R -n \"%s/.\" \"%s/\" >/dev/null 2>&1", legacy, new_root);
        int rc = system(cmd);
        (void)rc;
    }
    FILE *m = fopen(marker, "wb");
    if (m) { fputs("1\\n", m); fclose(m); }
#else
    (void)app; (void)new_root;
#endif
}

static void app_initialize_paths(App *app, const char *save_dir_arg)
{
    char cwd[MAX_PATH_LEN];
    if (!easy_getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), ".");

    const char *app_env = getenv("GIZLET_APP_DIR");
    if (app_env && *app_env) {
        char resolved[4096];
        if (easy_realpath(resolved, sizeof(resolved), app_env)) snprintf(app->app_dir, sizeof(app->app_dir), "%s", resolved);
        else snprintf(app->app_dir, sizeof(app->app_dir), "%s", app_env);
    } else {
        snprintf(app->app_dir, sizeof(app->app_dir), "%s", cwd);
    }

    if (save_dir_arg && *save_dir_arg) {
        snprintf(app->save_dir, sizeof(app->save_dir), "%s", save_dir_arg);
    } else {
        const char *env_save = getenv("GIZLET_SAVE_DIR");
        if (env_save && *env_save) snprintf(app->save_dir, sizeof(app->save_dir), "%s", env_save);
        else join_path(app->save_dir, sizeof(app->save_dir), cwd, "save");
    }
    ensure_dir(app->save_dir);
    snprintf(app->data_dir, sizeof(app->data_dir), "%s", app->save_dir);
    join_path(app->settings_path, sizeof(app->settings_path), app->save_dir, "settings.ini");

    /* J2ME games are read from a writable folder the player controls:
     * EASYJ2ME_DATA_DIR, a -d/--data-dir argument, or the default directory.
     * On Gizlet OS the candidates are tried in this order (v1.5.22):
     *   /media/tf2/EasyJ2me  (the player's TF2 card)
     *   /media/tf1/EasyJ2me  (TF1's GIZLETDATA partition, read-only bind mount)
     *   /home/EasyJ2me
     * Each is created when missing.  On Gizlet OS those two /media mounts are
     * read-only to apps by design (Gizlet OS docs: TF2 folders are root 0755,
     * /media/tf1 is a globally read-only bind mount), so mkdir/write usually
     * fails there; an existing readable folder is still accepted (games can be
     * read from it) and the writable data (RMS etc.) falls back to the session
     * dir.  If none exists, <save_dir>/j2me is the final fallback. */
    /* v0.1.7: every start scans all three player folders (and j2me-data).  There
     * is no selected directory any more; the player manages the folders by hand. */
    bool device = getenv("GIZLET_APP_DIR") != NULL;
    if (device) {
        static const char *const roots[] = { "/home/EasyJ2me", "/media/tf1/EasyJ2me", "/media/tf2/EasyJ2me" };
        for (int r = 0; r < 3; ++r) ensure_dir(roots[r]);
        snprintf(app->default_data_root, sizeof(app->default_data_root), "%s", roots[0]);
    } else {
        join_path(app->default_data_root, sizeof(app->default_data_root), app->save_dir, "j2me");
    }

    /* Java comes from the shared runtime the Gizlet runner mounts
     * (github.com/gizlet/runtime-java): PATH for bin/java, GIZLET_TOOLSET_* for
     * mount points, then the local development tree.  EASYJ2ME_JAVA wins. */
    app_resolve_java(app);
    char host_jar[MAX_PATH_LEN];
    char api_jar[MAX_PATH_LEN];
#ifdef _WIN32
    join_path(host_jar, sizeof(host_jar), app->app_dir, "runtime/easyj2me-host.jar");
    join_path(api_jar, sizeof(api_jar), app->app_dir, "runtime/j2me-cli.jar");
    snprintf(app->classpath, sizeof(app->classpath), "%s;%s", host_jar, api_jar);
#else
    join_path(host_jar, sizeof(host_jar), app->toolset_dir, "easyj2me-host.jar");
    join_path(api_jar, sizeof(api_jar), app->toolset_dir, "j2me-cli.jar");
    snprintf(app->classpath, sizeof(app->classpath), "%s:%s", host_jar, api_jar);
#endif
}

static void app_resolve_data_root(App *app, const char *data_dir_arg, bool force_default)
{
    if (data_dir_arg && *data_dir_arg) {
        if (ensure_dir(data_dir_arg)) snprintf(app->data_root, sizeof(app->data_root), "%s", data_dir_arg);
    } else if (!force_default && getenv("EASYJ2ME_DATA_DIR") && *getenv("EASYJ2ME_DATA_DIR")) {
        if (ensure_dir(getenv("EASYJ2ME_DATA_DIR"))) snprintf(app->data_root, sizeof(app->data_root), "%s", getenv("EASYJ2ME_DATA_DIR"));
    } else if (!force_default && app->settings.data_dir[0] && directory_exists(app->settings.data_dir)) {
        snprintf(app->data_root, sizeof(app->data_root), "%s", app->settings.data_dir);
    }
    if (!app->data_root[0] || !directory_exists(app->data_root)) {
        snprintf(app->data_root, sizeof(app->data_root), "%s", app->default_data_root);
    }
    ensure_dir(app->data_root);
    ensure_dir(app->default_data_root);
    snprintf(app->settings.data_dir, sizeof(app->settings.data_dir), "%s",
             strcmp(app->data_root, app->default_data_root) == 0 ? "" : app->data_root);
}

static void app_check_runtime(App *app)
{
    char host_jar[MAX_PATH_LEN];
    join_path(host_jar, sizeof(host_jar), app->app_dir, "runtime/easyj2me-host.jar");
    char api_jar[MAX_PATH_LEN];
    join_path(api_jar, sizeof(api_jar), app->app_dir, "runtime/j2me-cli.jar");
    app->runtime_available = app->java_bin[0] != '\0' && file_exists(app->java_bin) && file_exists(host_jar) && file_exists(api_jar);
    if (!app->runtime_available) {
        snprintf(app->runtime_error, sizeof(app->runtime_error), "%s%s%s\n%s",
                 file_exists(app->java_bin) ? "" : tr(app->english, "缺少 Java 运行时（请在 Gizlet 商店安装 OpenJDK 21 Java 运行时）；", "missing Java runtime (install OpenJDK 21 Java Runtime from the Gizlet Store); "),
                 file_exists(host_jar) ? "" : tr(app->english, "缺少模拟器核心；", "missing host jar; "),
                 file_exists(api_jar) ? "" : tr(app->english, "缺少 J2ME 类库", "missing J2ME library"),
                 app->app_dir);
    }
}

/* ------------------------------------------------------------------------- */
/* Java host lifetime                                                        */
/* ------------------------------------------------------------------------- */

static void host_clear_all(App *app)
{
    if (app->host_started) host_stop();
    app->host_started = false;
    app->host_failed = false;
    app->host_status_ready = false;
    app->host_status_ok = false;
    memset(&app->host_status, 0, sizeof(app->host_status));
    app->host_error[0] = '\0';
}

static bool host_launch(App *app, const char *jar_path, char *error, size_t error_size)
{
    host_clear_all(app);
    if (!app->runtime_available) {
        snprintf(error, error_size, "%s", app->runtime_error);
        return false;
    }
    char media[MAX_PATH_LEN];
    join_path(media, sizeof(media), app->save_dir, "session");
    remove_tree(media);
    if (!ensure_dir(media)) {
        snprintf(error, error_size, "%s",
                 tr(app->english, "无法创建临时会话目录", "Could not create the session directory"));
        return false;
    }
    snprintf(app->host_media_dir, sizeof(app->host_media_dir), "%s", media);

    /* The JVM turns file names into bytes with sun.jnu.encoding.  On Gizlet OS
     * that can be US-ASCII (the launcher's locale), so a JAR with a Chinese or
     * other non-ASCII name under /home/EasyJ2me looks missing to java.io.File.
     * Hand the JVM an ASCII-only symlink in the session folder instead: the
     * kernel resolves the target's raw bytes, whatever the locale is.  The
     * original path stays in host.log's header for diagnostics.
     * v0.3.0 fix: OpenJDK 21 also stopped honouring -Dsun.jnu.encoding, so the
     * Chinese j2me-data/<game> directory itself made RecordStore's Paths.get()
     * throw InvalidPathException ("unmappable characters").  Work and data
     * directories get ASCII symlinks too; host.c additionally forces a UTF-8
     * locale for the JVM child. */
    char jar_arg[MAX_PATH_LEN];
    snprintf(jar_arg, sizeof(jar_arg), "%s", jar_path);
#ifndef _WIN32
    {
        char alias[MAX_PATH_LEN];
        join_path(alias, sizeof(alias), media, "game.jar");
        unlink(alias);
        if (symlink(jar_arg, alias) == 0) snprintf(jar_arg, sizeof(jar_arg), "%s", alias);
    }
#endif
    char work_arg[MAX_PATH_LEN];
    snprintf(work_arg, sizeof(work_arg), "%s", jar_path);
    {
        char *cut = strrchr(work_arg, '/');
        char *cutb = strrchr(work_arg, '\\');
        if (cutb && (!cut || cutb > cut)) cut = cutb;
        if (cut) *cut = '\0';
    }
    char data_arg[1024];
    app_game_data_dir(app, jar_path, data_arg, sizeof(data_arg));
    ensure_dir(data_arg);
#ifndef _WIN32
    {
        char alias[MAX_PATH_LEN];
        join_path(alias, sizeof(alias), media, "game-work");
        unlink(alias);
        if (symlink(work_arg, alias) == 0) snprintf(work_arg, sizeof(work_arg), "%s", alias);
        join_path(alias, sizeof(alias), media, "game-data");
        unlink(alias);
        if (symlink(data_arg, alias) == 0) snprintf(data_arg, sizeof(data_arg), "%s", alias);
    }
#endif

    HostPaths paths;
    memset(&paths, 0, sizeof(paths));
    snprintf(paths.java_bin, sizeof(paths.java_bin), "%s", app->java_bin);
    java_home_from_bin(app->java_bin, paths.java_home, sizeof(paths.java_home));
    snprintf(paths.classpath, sizeof(paths.classpath), "%s", app->classpath);
    snprintf(paths.main_class, sizeof(paths.main_class), "%s", "org.recompile.freej2me.EasyJ2meHost");
    snprintf(paths.java_opts, sizeof(paths.java_opts), "%s", getenv("EASYJ2ME_JAVA_OPTS") ? getenv("EASYJ2ME_JAVA_OPTS") : "");
    snprintf(paths.media_dir, sizeof(paths.media_dir), "%s", media);
    /* v0.1.7: WORK is the installed game's folder (the jar directory). */
    snprintf(paths.work_dir, sizeof(paths.work_dir), "%s", work_arg);
    snprintf(paths.data_dir, sizeof(paths.data_dir), "%s", data_arg);
    snprintf(paths.jar_path, sizeof(paths.jar_path), "%s", jar_arg);
    paths.lcd_width = settings_screen_width(app_cur_settings(app)->screen_size);
    paths.lcd_height = settings_screen_height(app_cur_settings(app)->screen_size);
    paths.game_speed = settings_speed_factor(app_cur_settings(app)->speed);
    paths.hd_scale = settings_hd_factor(app_cur_settings(app)->hd);
    /* The MIDlet may resize its LCD, so keep room for the largest frame the
     * host is allowed to write. */
    if (!app_ensure_frame_buffer(app, HOST_LCD_MAX_WIDTH, HOST_LCD_MAX_HEIGHT)) {
        snprintf(error, error_size, "%s", tr(app->english, "帧缓冲区分配失败", "Could not allocate the frame buffer"));
        return false;
    }

    /* v1.5.8: Gizlet OS has no system fonts and the JRE had no matching font
     * directory, so AWT's SunFontManager died with "Probable fatal error: No
     * fonts found." in any MIDlet that created a Font.  Write a fontconfig
     * file that points at the CJK/Latin font shipped in assets/fonts and let
     * the Java child inherit FONTCONFIG_FILE (see host.c). */
    {
        char conf_path[1300];
        snprintf(conf_path, sizeof(conf_path), "%s/easyj2me-fonts.conf", media);
        char cache_dir[1300];
        snprintf(cache_dir, sizeof(cache_dir), "%s/fontcache", app->save_dir);
        ensure_dir(cache_dir);
        FILE *fc = fopen(conf_path, "wb");
        if (fc) {
            fprintf(fc, "<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n<fontconfig>\n");
            fprintf(fc, "  <dir>%s/assets/fonts</dir>\n", app->app_dir);
            fprintf(fc, "  <cachedir>%s</cachedir>\n", cache_dir);
            fprintf(fc, "</fontconfig>\n");
            fclose(fc);
            snprintf(paths.fontconfig, sizeof(paths.fontconfig), "%s", conf_path);
        }
        snprintf(paths.fontdir, sizeof(paths.fontdir), "%s/assets/fonts", app->app_dir);
    }

    HostStatus status;
    memset(&status, 0, sizeof(status));
    if (!host_start(&paths, &status)) {
        snprintf(error, error_size, "%s", status.message[0] ? status.message : tr(app->english, "Java 运行时启动失败", "Java runtime failed to start"));
        app->host_failed = true;
        return false;
    }
    app->host_started = true;
    app->host_start_ms = SDL_GetTicks64();
    app->sent_speed = paths.game_speed;
    app->hd_scale = paths.hd_scale;
    app->lcd_width = paths.lcd_width;
    app->lcd_height = paths.lcd_height;
    app->frame_width = paths.lcd_width * paths.hd_scale;
    app->frame_height = paths.lcd_height * paths.hd_scale;
    memset(app->lcd_pixels, 0, (size_t)app->frame_width * (size_t)app->frame_height * sizeof(uint16_t));
    app->frame_dirty = true;
    app->lcd_frame_valid = false;
    return true;
}

static void app_copy_host_log(App *app);

static void app_finish_game_exit(App *app, const char *toast, Uint32 toast_ms)
{
    /* v1.5.14: always keep a copy of host.log (to <data_root>/easyj2me-last.log)
     * when a game ends - it used to be copied only on error / self-exit paths,
     * so a normal "leave the game" produced no fresh log for diagnostics. */
    app_copy_host_log(app);
    logic_set_library(&app->logic, app->programs.count);
    /* v0.3.0: reload the installed-name/icon metadata written during this start. */
    app_refresh_programs(app, true);
    app->starting_program = false;
    app->host_wait_start = false;
    host_clear_all(app);
    app_end_active_profile(app);
    memset(app->source_down, 0, sizeof(app->source_down));
    memset(app->source_key, 0, sizeof(app->source_key));
    app->lcd_width = settings_screen_width(app->settings.screen_size);
    app->lcd_height = settings_screen_height(app->settings.screen_size);
    app->frame_width = app->lcd_width;
    app->frame_height = app->lcd_height;
    app->frame_dirty = false;
    app->lcd_frame_valid = false;
    app->dirty = true;
    if (toast && *toast) app_set_toast(app, toast, toast_ms);
}

/* True when the Java host has created its session files, i.e. it is alive
 * and past startup argument parsing (used to poll until the first frame). */
static bool host_session_files_ready(void)
{
    const char *dir = host_media_dir();
    if (!dir || !*dir) return false;
    char path[1200];
    snprintf(path, sizeof(path), "%s/frame.raw", dir);
    if (!file_exists(path)) return false;
    snprintf(path, sizeof(path), "%s/input.bin", dir);
    return file_exists(path);
}

/* Makes sure lcd_pixels can hold a width*height RGB565 frame. */
static bool app_ensure_frame_buffer(App *app, int width, int height)
{
    if (width <= 0 || height <= 0) return false;
    size_t need = (size_t)width * (size_t)height;
    if (app->lcd_pixels && app->lcd_pixels_cap >= need) return true;
    uint16_t *fresh = (uint16_t *)calloc(need, sizeof(uint16_t));
    if (!fresh) return false;
    free(app->lcd_pixels);
    app->lcd_pixels = fresh;
    app->lcd_pixels_cap = need;
    return true;
}

/* Keeps the streaming texture in step with the frame the host writes (the
 * screen size is a setting and the frame is supersampled, so it is neither
 * always 240x320 nor always the logical LCD size).  Call it when a frame
 * arrives. */
static void app_update_lcd_texture(App *app)
{
    if (!app->lcd_texture || !app->lcd_pixels) { app->frame_dirty = false; return; }
    int tw = 0, th = 0;
    SDL_QueryTexture(app->lcd_texture, NULL, NULL, &tw, &th);
    if (tw != app->frame_width || th != app->frame_height) {
        SDL_Texture *fresh = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                                               app->frame_width, app->frame_height);
        if (fresh) {
            SDL_DestroyTexture(app->lcd_texture);
            app->lcd_texture = fresh;
        }
    }
    /* A supersampled frame is scaled down to the handheld screen, so it needs
     * filtering; a 1x frame keeps the hard pixel look. */
    SDL_SetTextureScaleMode(app->lcd_texture, app->hd_scale > 1 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    SDL_UpdateTexture(app->lcd_texture, NULL, app->lcd_pixels, app->frame_width * 2);
    app->frame_dirty = false;
}

static void app_take_frame(App *app)
{
    if (!app->host_started || !app->lcd_pixels) return;
    int w = app->frame_width, h = app->frame_height;
    if (host_take_frame(app->lcd_pixels, app->lcd_pixels_cap, &w, &h)) {
        app->frame_width = w > 0 ? w : HOST_LCD_WIDTH;
        app->frame_height = h > 0 ? h : HOST_LCD_HEIGHT;
        /* The host writes the LCD times the supersampling factor; layout works
         * in the MIDlet's own coordinates. */
        int scale = app->hd_scale > 0 ? app->hd_scale : 1;
        if (app->frame_width % scale == 0 && app->frame_height % scale == 0) {
            app->lcd_width = app->frame_width / scale;
            app->lcd_height = app->frame_height / scale;
        } else {
            app->lcd_width = app->frame_width;
            app->lcd_height = app->frame_height;
        }
        app->frame_dirty = true;
        app->lcd_frame_valid = true;
        app->dirty = true;
    }
}

/* Waits for the host status while pumping events so the loading screen stays
 * responsive; the call is bounded by max_wait_ms. */
/* Keeps the Java log of the failed launch beside the settings so it can be
 * inspected later (the inline message is shortened to fit the toast). */
static void app_copy_host_log(App *app)
{
    char from[1300];
    snprintf(from, sizeof(from), "%s/host.log", host_media_dir());
    char to[MAX_PATH_LEN + 24];
    snprintf(to, sizeof(to), "%s/host.log", app->save_dir);
    FILE *in = fopen(from, "rb");
    if (!in) return;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return; }
    char buffer[4096];
    size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0) fwrite(buffer, 1, n, out);
    fclose(in);
    fclose(out);
    /* v0.1.4: also put easyj2me-last.log to a writable, user-visible place on the
     * handheld.  When the J2ME directory is a read-only TF2/USB folder the copy
     * above fails, so write the log to /home/EasyJ2me (or /home) as well. */
#ifndef _WIN32
    if (getenv("GIZLET_APP_DIR")) {
        const char *home_dir = directory_exists("/home/EasyJ2me") ? "/home/EasyJ2me" : "/home";
        char hpath[MAX_PATH_LEN + 32];
        snprintf(hpath, sizeof(hpath), "%s/easyj2me-last.log", home_dir);
        FILE *src = fopen(to, "rb");
        if (src) {
            FILE *dst = fopen(hpath, "wb");
            if (dst) {
                char b3[4096];
                size_t n3;
                while ((n3 = fread(b3, 1, sizeof(b3), src)) > 0) fwrite(b3, 1, n3, dst);
                fclose(dst);
            }
            fclose(src);
        }
    }
#endif
}

/* Non-blocking replacement for the old app_wait_host_status() loop.  The UI
 * thread never sleeps waiting for the Java host: app_start_program() arms
 * host_wait_start and the main loop calls this on every tick.  While waiting,
 * the logic already sees APP_SCREEN_RUNNING, so SELECT opens the program menu
 * at any time (even if the JVM takes many seconds to come up). */
static void app_poll_start_wait(App *app)
{
    if (!app->host_wait_start) return;
    if (host_session_files_ready()) {
        app->host_wait_start = false;
        app->host_status_ready = true;
        app->host_status_ok = true;
        app->starting_program = false;
        if (app->starting_rel[0]) {
            snprintf(app->settings.last_jar, sizeof(app->settings.last_jar), "%s", app->starting_rel);
            settings_save(&app->settings, app->settings_path);
        }
        app_take_frame(app);
        app->dirty = true;
        return;
    }
    if (!host_running()) {
        char tail[380];
        host_log_tail(tail, sizeof(tail));
        if (tail[0]) {
            snprintf(app->host_error, sizeof(app->host_error), "%s: %s",
                     tr(app->english, "Java 运行时未能启动", "the Java runtime did not start"), tail);
        } else {
            snprintf(app->host_error, sizeof(app->host_error), "%s",
                     tr(app->english, "Java 运行时未能启动", "the Java runtime did not start"));
        }
        app_copy_host_log(app);
        char message[720];
        snprintf(message, sizeof(message), tr(app->english, "无法启动 %s：%s", "Could not start %s: %s"),
                 app->starting_name,
                 app->host_error[0] ? app->host_error : tr(app->english, "MIDlet 未能启动", "the MIDlet did not start"));
        app->host_wait_start = false;
        app->starting_program = false;
        host_clear_all(app);
        logic_set_library(&app->logic, app->programs.count);
        app_end_active_profile(app);
        app_set_toast(app, message, 7500);
        app->dirty = true;
        return;
    }
    if (SDL_GetTicks64() >= app->host_wait_deadline) {
        snprintf(app->host_error, sizeof(app->host_error), "%s",
                 tr(app->english, "启动超时", "the game did not start in time"));
        app_copy_host_log(app);
        app->host_wait_start = false;
        app->starting_program = false;
        host_clear_all(app);
        logic_set_library(&app->logic, app->programs.count);
        app_end_active_profile(app);
        app_set_toast(app, app->host_error, 7500);
        app->dirty = true;
    }
}


/* ------------------------------------------------------------------------- */
/* Input                                                                     */
/* ------------------------------------------------------------------------- */

static int controller_button_to_pad(Uint8 button)
{
    switch (button) {
        case SDL_CONTROLLER_BUTTON_Y: return PAD_Y;
        /* SDL calls south "A" and east "B"; Gizlet OS is the other way round. */
        case SDL_CONTROLLER_BUTTON_A: return PAD_A;
        case SDL_CONTROLLER_BUTTON_B: return PAD_B;
        case SDL_CONTROLLER_BUTTON_X: return PAD_X;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return PAD_DPAD_UP;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PAD_DPAD_DOWN;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PAD_DPAD_LEFT;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PAD_DPAD_RIGHT;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return PAD_L3;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return PAD_R3;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PAD_L1;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PAD_R1;
        case SDL_CONTROLLER_BUTTON_BACK: return PAD_SELECT;
        /* GUIDE is the Gizlet OS FN/system-menu button.  It must not also
         * open EasyJ2me's own program menu while the OS menu is opening. */
        case SDL_CONTROLLER_BUTTON_START: return PAD_START;
        default: return -1;
    }
}

static int key_to_pad(SDL_Keycode key)
{
    switch (key) {
        case SDLK_UP: return PAD_DPAD_UP;
        case SDLK_DOWN: return PAD_DPAD_DOWN;
        case SDLK_LEFT: return PAD_DPAD_LEFT;
        case SDLK_RIGHT: return PAD_DPAD_RIGHT;
        case SDLK_z: return PAD_A;
        case SDLK_x: return PAD_B;
        case SDLK_c: return PAD_Y;
        case SDLK_v: return PAD_X;
        case SDLK_RETURN: case SDLK_KP_ENTER: return PAD_START;
        case SDLK_BACKSPACE: case SDLK_TAB: return PAD_SELECT;
        case SDLK_ESCAPE: return PAD_B;
        case SDLK_q: return PAD_L1;
        case SDLK_e: return PAD_R1;
        case SDLK_f: return PAD_L2;
        case SDLK_r: return PAD_R2;
        case SDLK_SPACE: return PAD_L3;
        case SDLK_i: return PAD_LSTICK_UP;
        case SDLK_k: return PAD_LSTICK_DOWN;
        case SDLK_j: return PAD_LSTICK_LEFT;
        case SDLK_l: return PAD_LSTICK_RIGHT;
        case SDLK_u: return PAD_RSTICK_LEFT;
        case SDLK_o: return PAD_RSTICK_RIGHT;
        case SDLK_g: return PAD_R3;
        default: return -1;
    }
}

static void app_send_source(App *app, int source, bool pressed);
static bool app_source_is_direction(int source);
static void app_set_dir_request(App *app, int source, bool pressed);
static void app_send_dir_key(App *app, int dir, bool pressed);


/* Raw physical button: menus use it directly; while a MIDlet runs, directions
 * are routed to the 8-way synthesis instead. */
/* ------------------------------------------------------------------------- */
/* Per-game configurations (游戏专属配置)                                    */
/* ------------------------------------------------------------------------- */

/* The settings object the UI / host should use right now: the per-game edit
 * buffer when a profile is being edited or an enabled profile is running,
 * otherwise the global settings. */
static const Settings *app_cur_settings(const App *app)
{
    return app->logic.settings ? app->logic.settings : &app->settings;
}

static int profile_find(const App *app, const char *rel_path)
{
    for (int i = 0; i < app->profile_count; ++i)
        if (strcmp(app->profiles[i].rel_path, rel_path) == 0) return i;
    return -1;
}

static void profile_copy_global(App *app, GameProfile *p)
{
    p->enabled = 0;
    p->screen_size = app->settings.screen_size;
    p->position = app->settings.position;
    p->mode = app->settings.mode;
    p->orientation = app->settings.orientation;
    p->frame_rate = app->settings.frame_rate;
    p->speed = app->settings.speed;
    p->hd = app->settings.hd;
    p->lcd_filter = app->settings.lcd_filter;
    memcpy(p->mapping, app->settings.mapping, sizeof(p->mapping));
}

static void profile_save(App *app)
{
    char path[MAX_PATH_LEN];
    join_path(path, sizeof(path), app->save_dir, "profiles.ini");
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fputs("# EasyJ2me per-game profiles v1\n", f);
    for (int i = 0; i < app->profile_count; ++i) {
        GameProfile *p = &app->profiles[i];
        fprintf(f, "p_%d=%s\t%d\t%d\t%d\t%d\t%d\t%d", i, p->rel_path, p->enabled, p->screen_size,
                p->position, p->mode, p->orientation, p->frame_rate);
        for (int m = 0; m < MAP_SOURCE_COUNT; ++m) fprintf(f, "\t%d", p->mapping[m]);
        fprintf(f, "\t%d", settings_valid_speed(p->speed) ? p->speed : GAME_SPEED_1X);
        fprintf(f, "\t%d", settings_valid_hd(p->hd) ? p->hd : HD_RENDER_2X);
        fprintf(f, "\t%d", settings_valid_lcd_filter(p->lcd_filter) ? p->lcd_filter : LCD_FILTER_SMOOTH);
        fputc('\n', f);
    }
    fclose(f);
}

static void profile_load(App *app)
{
    char path[MAX_PATH_LEN];
    join_path(path, sizeof(path), app->save_dir, "profiles.ini");
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "p_", 2) != 0) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        char *v = eq + 1;
        char *field[48];
        int nf = 0;
        field[nf++] = v;
        while (nf < 48) {
            char *tab = strchr(field[nf - 1], '\t');
            if (!tab) break;
            *tab = '\0';
            field[nf++] = tab + 1;
        }
        size_t last = strlen(field[nf - 1]);
        while (last > 0 && (field[nf - 1][last - 1] == '\n' || field[nf - 1][last - 1] == '\r'))
            field[nf - 1][--last] = '\0';
        if (nf < 7 + MAP_SOURCE_COUNT) continue;
        int idx = atoi(line + 2);
        if (idx < 0 || idx >= GAME_PROFILE_MAX) continue;
        GameProfile *p = &app->profiles[idx];
        memset(p, 0, sizeof(*p));
        snprintf(p->rel_path, sizeof(p->rel_path), "%s", field[0]);
        if (!p->rel_path[0]) continue;
        p->enabled = atoi(field[1]) != 0;
        int n = atoi(field[2]);
        p->screen_size = settings_valid_screen_size(n) ? n : SCREEN_SIZE_240X320;
        n = atoi(field[3]); p->position = settings_valid_position(n) ? n : DISPLAY_POSITION_CENTER;
        n = atoi(field[4]); p->mode = settings_valid_mode(n) ? n : DISPLAY_MODE_AUTO;
        n = atoi(field[5]); p->orientation = settings_valid_orientation(n) ? n : DISPLAY_ORIENTATION_0;
        n = atoi(field[6]); p->frame_rate = settings_valid_frame_rate(n) ? n : FRAME_RATE_AUTO;
        for (int m = 0; m < MAP_SOURCE_COUNT; ++m) {
            n = atoi(field[7 + m]);
            p->mapping[m] = settings_valid_mapping(n) ? n : J2ME_TARGET_NONE;
        }
        /* Older profiles.ini files have no speed column: 1x. */
        p->speed = GAME_SPEED_1X;
        if (nf > 7 + MAP_SOURCE_COUNT) {
            n = atoi(field[7 + MAP_SOURCE_COUNT]);
            p->speed = settings_valid_speed(n) ? n : GAME_SPEED_1X;
        }
        /* ... and no HD column: the default. */
        p->hd = HD_RENDER_2X;
        if (nf > 8 + MAP_SOURCE_COUNT) {
            n = atoi(field[8 + MAP_SOURCE_COUNT]);
            p->hd = settings_valid_hd(n) ? n : HD_RENDER_2X;
        }
        /* ... and no picture-filter column: smooth. */
        p->lcd_filter = LCD_FILTER_SMOOTH;
        if (nf > 9 + MAP_SOURCE_COUNT) {
            n = atoi(field[9 + MAP_SOURCE_COUNT]);
            p->lcd_filter = settings_valid_lcd_filter(n) ? n : LCD_FILTER_SMOOTH;
        }
        if (idx + 1 > app->profile_count) app->profile_count = idx + 1;
    }
    fclose(f);
}

/* Copies the edit buffer (app->game_settings) and the logic switch back into
 * the stored profile. */
static void app_store_game_profile_fields(App *app, int idx)
{
    if (idx < 0 || idx >= app->profile_count) return;
    GameProfile *p = &app->profiles[idx];
    p->enabled = app->logic.game_config_enabled;
    p->screen_size = app->game_settings.screen_size;
    p->position = app->game_settings.position;
    p->mode = app->game_settings.mode;
    p->orientation = app->game_settings.orientation;
    p->frame_rate = app->game_settings.frame_rate;
    p->speed = app->game_settings.speed;
    p->hd = app->game_settings.hd;
    p->lcd_filter = app->game_settings.lcd_filter;
    memcpy(p->mapping, app->game_settings.mapping, sizeof(p->mapping));
}

static void app_begin_profile_edit(App *app)
{
    if (app->editing_profile >= 0) return;
    if (app->programs.count <= 0) return;
    if (app->logic.program_focus < 0 || app->logic.program_focus >= app->programs.count) return;
    const char *rel = app->programs.items[app->logic.program_focus].rel_path;
    int idx = profile_find(app, rel);
    if (idx < 0) {
        if (app->profile_count >= GAME_PROFILE_MAX) return;
        idx = app->profile_count++;
        GameProfile *p = &app->profiles[idx];
        memset(p, 0, sizeof(*p));
        snprintf(p->rel_path, sizeof(p->rel_path), "%s", rel);
        profile_copy_global(app, p);
    }
    app->editing_profile = idx;
    GameProfile *p = &app->profiles[idx];
    app->game_settings = app->settings;
    app->game_settings.screen_size = p->screen_size;
    app->game_settings.position = p->position;
    app->game_settings.mode = p->mode;
    app->game_settings.orientation = p->orientation;
    app->game_settings.frame_rate = p->frame_rate;
    app->game_settings.speed = p->speed;
    app->game_settings.hd = p->hd;
    app->game_settings.lcd_filter = p->lcd_filter;
    memcpy(app->game_settings.mapping, p->mapping, sizeof(app->game_settings.mapping));
    app->logic.settings = &app->game_settings;
    app->logic.game_config_enabled = p->enabled;
}

static void app_finish_profile_edit(App *app)
{
    if (app->editing_profile < 0) return;
    app_store_game_profile_fields(app, app->editing_profile);
    app->editing_profile = -1;
    app->logic.settings = &app->settings;
    profile_save(app);
}

/* Called after input handling: entering the game-config menu loads (or
 * creates) the profile of the focused game into the edit buffer, leaving it
 * commits the edit and saves profiles.ini. */
static void app_profile_sync(App *app)
{
    int ov = app->logic.overlay;
    bool in_cfg = ov == OVERLAY_GAME_CONFIG ||
                  ((ov == OVERLAY_DISPLAY_SETTINGS || ov == OVERLAY_MAPPING_LIST || ov == OVERLAY_MAPPING_PICKER) &&
                   app->logic.overlay_back == OVERLAY_GAME_CONFIG);
    if (in_cfg && app->editing_profile < 0) app_begin_profile_edit(app);
    else if (!in_cfg && app->editing_profile >= 0) app_finish_profile_edit(app);
}

/* Makes an enabled profile the effective settings for the game being started. */
static void app_apply_profile_for_start(App *app, const char *rel_path)
{
    int idx = profile_find(app, rel_path);
    app->active_profile = -1;
    app->logic.settings = &app->settings;
    if (idx >= 0 && app->profiles[idx].enabled) {
        GameProfile *p = &app->profiles[idx];
        app->game_settings = app->settings;
        app->game_settings.screen_size = p->screen_size;
        app->game_settings.position = p->position;
        app->game_settings.mode = p->mode;
        app->game_settings.orientation = p->orientation;
        app->game_settings.frame_rate = p->frame_rate;
        app->game_settings.speed = p->speed;
        app->game_settings.hd = p->hd;
        app->game_settings.lcd_filter = p->lcd_filter;
        memcpy(app->game_settings.mapping, p->mapping, sizeof(app->game_settings.mapping));
        app->active_profile = idx;
        app->logic.settings = &app->game_settings;
        app->logic.game_config_enabled = p->enabled;
        app->frame_cap = settings_frame_cap(app->game_settings.frame_rate);
    }
}

/* Back to the system-wide settings after the game ends (or fails to start). */
static void app_end_active_profile(App *app)
{
    app->active_profile = -1;
    app->logic.settings = &app->settings;
    app->logic.game_config_enabled = 0;
    app->frame_cap = settings_frame_cap(app->settings.frame_rate);
}

static void app_send_source(App *app, int source, bool pressed)
{
    if (source < 0 || source >= MAP_SOURCE_COUNT || !app->host_started) return;
    if (app->logic.screen == APP_SCREEN_RUNNING && app->logic.overlay == OVERLAY_NONE &&
        app_source_is_direction(source)) {
        app_set_dir_request(app, source, pressed);
        return;
    }
    if (pressed) {
        if (app->source_down[source]) return;
        int target = settings_selected_mapping(app_cur_settings(app), source);
        int key = target == J2ME_TARGET_NONE ? 0 : settings_target_keycode(app_cur_settings(app), target);
        app->source_down[source] = true;
        app->source_key[source] = key;
        if (key) host_send_key(key, true);
    } else {
        if (!app->source_down[source]) return;
        int key = app->source_key[source];
        app->source_down[source] = false;
        app->source_key[source] = 0;
        if (key) host_send_key(key, false);
    }
}

static void app_release_all_sources(App *app)
{
    for (int i = 0; i < MAP_SOURCE_COUNT; ++i) {
        if (app->source_down[i]) app_send_source(app, i, false);
    }
    for (int d = 0; d < 4; ++d) {
        if (app->dir_sent[d]) app_send_dir_key(app, d, false);
        app->dir_sent[d] = false;
        app->dir_req[d] = false;
        app->dir_committed[d] = false;
        app->dir_ignore[d] = false;
        app->dir_pending[d] = false;
    }
    app->dir_blocked = false;
    app->dir_guard = false;
    app->dir_tick_active = false;
}

/* ---- logical 8-way direction synthesis ----------------------------------
 * J2ME has no diagonal key codes: a diagonal is the two matching direction
 * keys.  The D-pad and the left stick are merged into one logical 4-way set
 * (so D-pad + stick combinations work too), and a press that lands on the
 * other axis while its neighbour is already held waits one gate (~3 frames)
 * so two buttons meant as a diagonal arrive together instead of firing the
 * first one alone.  If the MIDlet turns out to drop both directions when it
 * sees a diagonal, `dir_guard` keeps the newest axis only until released. */

static bool app_source_is_direction(int source)
{
    return source == PAD_DPAD_UP || source == PAD_DPAD_DOWN || source == PAD_DPAD_LEFT || source == PAD_DPAD_RIGHT ||
           source == PAD_LSTICK_UP || source == PAD_LSTICK_DOWN || source == PAD_LSTICK_LEFT || source == PAD_LSTICK_RIGHT;
}

static int app_source_direction(int source)
{
    switch (source) {
        case PAD_DPAD_UP: case PAD_LSTICK_UP: return 0;
        case PAD_DPAD_DOWN: case PAD_LSTICK_DOWN: return 1;
        case PAD_DPAD_LEFT: case PAD_LSTICK_LEFT: return 2;
        case PAD_DPAD_RIGHT: case PAD_LSTICK_RIGHT: return 3;
        default: return -1;
    }
}

static int app_dir_target(App *app, int dir)
{
    int source = dir == 0 ? PAD_DPAD_UP : dir == 1 ? PAD_DPAD_DOWN : dir == 2 ? PAD_DPAD_LEFT : PAD_DPAD_RIGHT;
    return settings_selected_mapping(app_cur_settings(app), source);
}

static void app_send_dir_key(App *app, int dir, bool pressed)
{
    int target = app_dir_target(app, dir);
    if (target == J2ME_TARGET_NONE) return;
    int key = settings_target_keycode(app_cur_settings(app), target);
    if (key && app->host_started) host_send_key(key, pressed);
}

/* Re-emits the direction keys currently pressed (after a mapping change). */
static void app_refresh_dir_keys(App *app)
{
    for (int d = 0; d < 4; ++d) {
        if (app->dir_sent[d]) app_send_dir_key(app, d, false);
    }
    for (int d = 0; d < 4; ++d) {
        if (app->dir_sent[d]) app_send_dir_key(app, d, true);
    }
}

/* Chooses and applies which direction keys the MIDlet sees right now. */
static void app_apply_dir_state(App *app)
{
    DirectionState state;
    memset(&state, 0, sizeof(state));
    for (int d = 0; d < 4; ++d) state.committed[d] = app->dir_committed[d] && !app->dir_ignore[d];
    state.blocked = app->dir_blocked;
    bool want[4];
    logic_direction_keys(&state, app->dir_req_time, want);
    for (int d = 0; d < 4; ++d) {
        if (app->dir_sent[d] && !want[d]) {
            app_send_dir_key(app, d, false);
            app->dir_sent[d] = false;
        }
    }
    for (int d = 0; d < 4; ++d) {
        if (!app->dir_sent[d] && want[d]) {
            app_send_dir_key(app, d, true);
            app->dir_sent[d] = true;
        }
    }
}

/* A direction source was pressed or released while a MIDlet runs. */
static void app_set_dir_request(App *app, int source, bool pressed)
{
    int dir = app_source_direction(source);
    if (dir < 0) return;
    unsigned int now = SDL_GetTicks();
    if (pressed) {
        if (app->dir_req[dir]) return;
        app->dir_req[dir] = true;
        app->dir_req_time[dir] = now;
        bool other_axis = dir < 2 ? (app->dir_req[2] || app->dir_req[3]) : (app->dir_req[0] || app->dir_req[1]);
        unsigned int other_time = 0;
        for (int d2 = 0; d2 < 4; ++d2) {
            bool same_axis = (d2 < 2) == (dir < 2);
            if (!same_axis && app->dir_req[d2] && app->dir_req_time[d2] > other_time) other_time = app->dir_req_time[d2];
        }
        bool quick_pair = other_axis && (unsigned int)(now - other_time) <= DIR_GATE_MS;
        if (other_axis && !quick_pair) {
            /* The other axis has been held for a while: a press on the other
             * axis may be the second half of a diagonal slightly late, so hold
             * it for one gate frame before committing. */
            app->dir_pending[dir] = true;
            app->dir_tick_active = true;
        } else {
            app->dir_committed[dir] = true;
            app->dir_ignore[dir] = false;
            if (other_axis) {
                /* Both axes held together: start the "one direction only"
                 * settle window (harmless for 8-way MIDlets until it expires). */
                app->dir_guard = true;
                app->dir_guard_until = now + DIR_NO_DIAG_MS;
            }
            app_apply_dir_state(app);
        }
    } else {
        if (!app->dir_req[dir]) return;
        app->dir_req[dir] = false;
        app->dir_pending[dir] = false;
        app->dir_committed[dir] = false;
        app->dir_ignore[dir] = false;
        bool x = app->dir_req[0] || app->dir_req[1];
        bool y = app->dir_req[2] || app->dir_req[3];
        if (!(x && y)) {
            app->dir_blocked = false;
            app->dir_guard = false;
        }
        app_apply_dir_state(app);
    }
}

/* Per-frame direction work while a MIDlet runs. */
static void app_dir_tick(App *app)
{
    unsigned int now = SDL_GetTicks();
    bool changed = false;
    for (int d = 0; d < 4; ++d) {
        if (app->dir_pending[d] && (int)(now - app->dir_req_time[d]) >= DIR_GATE_MS) {
            app->dir_pending[d] = false;
            if (app->dir_req[d]) {
                app->dir_committed[d] = true;
                app->dir_ignore[d] = false;
                app->dir_guard = true;
                app->dir_guard_until = now + DIR_NO_DIAG_MS;
                changed = true;
            }
        }
    }
    bool any_pending = false;
    for (int d = 0; d < 4; ++d) any_pending = any_pending || app->dir_pending[d];
    app->dir_tick_active = any_pending;

    if (app->dir_guard && !app->dir_blocked && (int)(now - app->dir_guard_until) >= 0) {
        bool x = app->dir_committed[0] || app->dir_committed[1];
        bool y = app->dir_committed[2] || app->dir_committed[3];
        if (x && y) {
            app->dir_blocked = true;
            changed = true;
        }
        app->dir_guard = false;
    }
    if (changed) app_apply_dir_state(app);
}

/* Quantizes one stick into eight 45-degree sectors and feeds the logical
 * directions.  Opposites release first so a stick never holds both. */
static void app_handle_axis(App *app, Sint16 x, Sint16 y, bool left)
{
    int sector = -1;
    int ax = abs((int)x), ay = abs((int)y);
    int mag = ax > ay ? ax : ay;
    if (mag >= 12000) {
        if (ax * 2 > ay * 3) sector = x > 0 ? 0 : 2;
        else if (ay * 2 > ax * 3) sector = y > 0 ? 1 : 3;
        else if (x > 0 && y > 0) sector = 4;
        else if (x > 0 && y < 0) sector = 5;
        else if (x < 0 && y > 0) sector = 6;
        else sector = 7;
    }
    int *cur = left ? &app->left_sector : &app->right_sector;
    if (sector == *cur) return;
    *cur = sector;
    bool u = (sector == 3 || sector == 4 || sector == 5);
    bool d = (sector == 1 || sector == 6 || sector == 7);
    bool l = (sector == 2 || sector == 5 || sector == 6);
    bool r = (sector == 0 || sector == 4 || sector == 7);
    if (!left) {
        /* v1.5.12: the right stick didn't send anything at all (early return) even
         * though the mapping screen lists PAD_RSTICK_LEFT/RIGHT.  Feed its sectors
         * through app_send_source like the triggers (defaults: left=* right=#). */
        if (!u) app_send_source(app, PAD_RSTICK_UP, false);
        if (!d) app_send_source(app, PAD_RSTICK_DOWN, false);
        if (!l) app_send_source(app, PAD_RSTICK_LEFT, false);
        if (!r) app_send_source(app, PAD_RSTICK_RIGHT, false);
        if (u) app_send_source(app, PAD_RSTICK_UP, true);
        if (d) app_send_source(app, PAD_RSTICK_DOWN, true);
        if (l) app_send_source(app, PAD_RSTICK_LEFT, true);
        if (r) app_send_source(app, PAD_RSTICK_RIGHT, true);
        return;
    }
    if (!u) app_set_dir_request(app, PAD_LSTICK_UP, false);
    if (!d) app_set_dir_request(app, PAD_LSTICK_DOWN, false);
    if (!l) app_set_dir_request(app, PAD_LSTICK_LEFT, false);
    if (!r) app_set_dir_request(app, PAD_LSTICK_RIGHT, false);
    if (u) app_set_dir_request(app, PAD_LSTICK_UP, true);
    if (d) app_set_dir_request(app, PAD_LSTICK_DOWN, true);
    if (l) app_set_dir_request(app, PAD_LSTICK_LEFT, true);
    if (r) app_set_dir_request(app, PAD_LSTICK_RIGHT, true);
}

/* v0.1.2: the J2ME folder menu offers three fixed program install locations.
 * The former folder browser (use this folder / parent / restore default /
 * sub-folders) is gone. */
static const char *const kDataDirPresets[] = {
    "/home/EasyJ2me",
    "/media/tf1/EasyJ2me",
    "/media/tf2/EasyJ2me"
};
#define DATA_DIR_PRESET_COUNT 3

static void app_directory_fill(App *app)
{
    DirectoryBrowser *b = &app->directory;
    b->count = 0;
    b->error[0] = '\0';
    snprintf(b->current, sizeof(b->current), "%s", app->data_root);
    for (int i = 0; i < DATA_DIR_PRESET_COUNT; ++i) {
        DirectoryEntry *e = &b->entries[b->count++];
        e->kind = DIRECTORY_ENTRY_PRESET;
        snprintf(e->name, sizeof(e->name), "%s", kDataDirPresets[i]);
        snprintf(e->path, sizeof(e->path), "%s", kDataDirPresets[i]);
    }
    app->logic.dir_focus = 0;
    logic_set_directory_count(&app->logic, b->count);
    for (int i = 0; i < DATA_DIR_PRESET_COUNT; ++i) {
        if (strcmp(app->data_root, kDataDirPresets[i]) == 0) { app->logic.dir_focus = i; break; }
    }
}

static void app_execute_effects(App *app, LogicEffects *effects)
{
    for (int i = 0; i < effects->count; ++i) {
        const LogicEffect *effect = &effects->items[i];
        switch (effect->kind) {
            case LOGIC_EFFECT_J2ME_EVENT:
                if (app->host_started) host_send_key(effect->value, effect->pressed != 0);
                break;
            case LOGIC_EFFECT_SAVE_SETTINGS:
                if (app->editing_profile >= 0) {
                    /* per-game menu: edits go to that profile's file */
                    app_store_game_profile_fields(app, app->editing_profile);
                    profile_save(app);
                } else if (app->active_profile >= 0) {
                    /* editing display/mapping of the running game's profile */
                    app_store_game_profile_fields(app, app->active_profile);
                    profile_save(app);
                    app->frame_cap = settings_frame_cap(app->game_settings.frame_rate);
                } else {
                    settings_save(&app->settings, app->settings_path);
                    app->frame_cap = settings_frame_cap(app->settings.frame_rate);
                }
                if (app->host_started && app->logic.screen == APP_SCREEN_RUNNING) app_refresh_dir_keys(app);
                break;
            case LOGIC_EFFECT_LOAD_PROGRAM:
                if (effect->value >= 0 && effect->value < app->programs.count) {
                    if (app->capture_mode) {
                        app->logic.program_focus = effect->value;
                    } else {
                        snprintf(app->starting_name, sizeof(app->starting_name), "%s", app_program_label(&app->programs.items[effect->value]));
                        app->pending_load_index = effect->value;
                    }
                }
                break;
            case LOGIC_EFFECT_EXIT_GAME:
                app_finish_game_exit(app, NULL, 0);
                break;
            case LOGIC_EFFECT_EXIT_APP:
                app->running = false;
                break;
            case LOGIC_EFFECT_DIRECTORY_OPEN:
                app_directory_fill(app);
                break;
            case LOGIC_EFFECT_DIRECTORY_ACTIVATE: {
                DirectoryBrowser *b = &app->directory;
                int idx = effect->value;
                if (idx < 0 || idx >= b->count) break;
                DirectoryEntry *entry = &b->entries[idx];
                if (entry->kind != DIRECTORY_ENTRY_PRESET) break;
                bool usable = directory_exists(entry->path);
                if (!usable) {
                    ensure_dir(entry->path);
                    usable = directory_exists(entry->path);
                }
#ifndef _WIN32
                if (usable) {
                    DIR *probe_dir = opendir(entry->path);
                    if (probe_dir) closedir(probe_dir);
                    else usable = false;
                }
#endif
                if (!usable) {
                    /* No EasyJ2me folder there and no permission to create it. */
                    app_set_toast(app, tr(app->english, "无法使用该目录", "This directory cannot be used"), 3500);
                    break;
                }
                snprintf(app->data_root, sizeof(app->data_root), "%s", entry->path);
                snprintf(app->settings.data_dir, sizeof(app->settings.data_dir), "%s", entry->path);
                settings_save(&app->settings, app->settings_path);
                app_refresh_programs(app, false);
                app->logic.overlay = OVERLAY_NONE;
                char message[560];
                snprintf(message, sizeof(message), tr(app->english, "J2ME 目录：%s", "J2ME directory: %s"), app->data_root);
                app_set_toast(app, message, 3500);
                break;
            }
            case LOGIC_EFFECT_REFRESH_PROGRAMS:
                if (effect->value == 0xAB0) {
                    app->about_overlay = true;
                } else {
                    app_refresh_programs(app, true);
                    app_set_toast(app, tr(app->english, "游戏列表已刷新", "List refreshed"), 1800);
                }
                break;
            case LOGIC_EFFECT_SET_FAVORITE:
                app_toggle_favorite(app, effect->value != 0);
                if (app->logic.library_tab == LIBRARY_TAB_FAVORITES) app_refresh_programs(app, true);
                break;
            case LOGIC_EFFECT_UNFAVORITE_FOCUSED: {
                /* v0.2.4: X in Favorites removes the focused entry.  Rebuild the
                 * full list, re-filter favourites, then keep the same row index
                 * (clamped) so the next favourite is selected without jumping. */
                int old_focus = app->logic.program_focus;
                app_toggle_favorite(app, false);
                discover_programs(app);
                app_filter_programs(app);
                logic_update_program_count(&app->logic, app->programs.count);
                if (app->programs.count > 0)
                {
                    if (old_focus < 0) old_focus = 0;
                    if (old_focus >= app->programs.count) old_focus = app->programs.count - 1;
                    app->logic.program_focus = old_focus;
                }
                else
                {
                    app->logic.program_focus = 0;
                    app->library_first = 0;
                }
                app_sync_library_scroll(app);
                break;
            }
            case LOGIC_EFFECT_CLEAR_HISTORY:
                /* v0.2.4: X in History clears the whole play history. */
                app->history[0] = '\0';
                app_write_history(app);
                discover_programs(app);
                app_filter_programs(app);
                logic_update_program_count(&app->logic, app->programs.count);
                app->logic.program_focus = 0;
                app->library_first = 0;
                app_set_toast(app, tr(app->english, "历史记录已清除", "Play history cleared"), 1800);
                break;
            case LOGIC_EFFECT_LIBRARY_TAB:
                discover_programs(app);
                app_filter_programs(app);
                logic_update_program_count(&app->logic, app->programs.count);
                app->logic.program_focus = 0;
                app->library_first = 0;
                break;
            case LOGIC_EFFECT_SET_PROGRAM_SORT: {
                char kept[512];
                kept[0] = '\0';
                if (app->logic.program_focus >= 0 && app->logic.program_focus < app->programs.count) {
                    snprintf(kept, sizeof(kept), "%s", app->programs.items[app->logic.program_focus].rel_path);
                }
                programs_sort(&app->programs, effect->value);
                int focus = kept[0] ? program_find_relative(&app->programs, kept) : -1;
                if (focus >= 0) app->logic.program_focus = focus;
                break;
            }
            case LOGIC_EFFECT_DELETE_PROGRAM:
                app_delete_program(app, effect->value);
                app_refresh_programs(app, true);
                break;
            default:
                break;
        }
    }
    app->dirty = true;
}

static void app_handle_pad(App *app, int pad, bool pressed)
{
    if (app->about_overlay) {
        if (pressed && (pad == PAD_B || pad == PAD_SELECT || pad == PAD_A)) {
            app->about_overlay = false;
            app->dirty = true;
        }
        return;
    }
    pad = logic_effective_pad(pad, app->swap_ab);
    if (app->starting_program && app->logic.overlay == OVERLAY_NONE && pad != PAD_SELECT) {
        /* The JVM is still coming up: swallow game buttons (so no stray keys
         * queue up), but SELECT always opens the program menu.  Once the menu
         * is open every button goes through the normal menu handling below. */
        return;
    }
    if (app->logic.screen == APP_SCREEN_RUNNING && app->logic.overlay == OVERLAY_NONE && app_source_is_direction(pad)) {
        /* 8-way synthesis: the D-pad and the left stick merge into one logical
         * direction set; J2ME only has four direction keys, so a diagonal
         * sends the two matching keys. */
        app_set_dir_request(app, pad, pressed);
        host_flush_input();
        return;
    }
    LogicEffects effects;
    logic_handle_button(&app->logic, pad, pressed, &effects);
    app_execute_effects(app, &effects);
    app_profile_sync(app);
    app_sync_library_scroll(app);
    host_flush_input();
}

static int block_mouse_events(void *userdata, SDL_Event *event)
{
    (void)userdata;
    if (!event) return 1;
    switch (event->type) {
        case SDL_MOUSEMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEWHEEL:
        case SDL_FINGERDOWN:
        case SDL_FINGERUP:
        case SDL_FINGERMOTION:
            return 0;
        default:
            return 1;
    }
}

static void app_handle_event(App *app, SDL_Event *event)
{
    switch (event->type) {
        case SDL_QUIT:
            app->running = false;
            break;
        case SDL_WINDOWEVENT:
            if (event->window.event == SDL_WINDOWEVENT_SIZE_CHANGED || event->window.event == SDL_WINDOWEVENT_RESIZED) {
                SDL_GetWindowSize(app->window, &app->window_width, &app->window_height);
                app->dirty = true;
            } else if (event->window.event == SDL_WINDOWEVENT_EXPOSED || event->window.event == SDL_WINDOWEVENT_SHOWN ||
                       event->window.event == SDL_WINDOWEVENT_RESTORED || event->window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                app->dirty = true;
            } else if (event->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                app->focus_release_deadline_ms = SDL_GetTicks64() + 180;
            }
            break;
        case SDL_KEYDOWN: {
            if (event->key.repeat) break;
            if (event->key.keysym.sym == SDLK_F11) {
                Uint32 flags = SDL_GetWindowFlags(app->window);
                SDL_SetWindowFullscreen(app->window, (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                break;
            }
            int pad = key_to_pad(event->key.keysym.sym);
            if (pad >= 0) app_handle_pad(app, pad, true);
            break;
        }
        case SDL_KEYUP: {
            int pad = key_to_pad(event->key.keysym.sym);
            if (pad >= 0) app_handle_pad(app, pad, false);
            break;
        }
        case SDL_CONTROLLERBUTTONDOWN: {
            int pad = controller_button_to_pad(event->cbutton.button);
            if (pad >= 0) app_handle_pad(app, pad, true);
            break;
        }
        case SDL_CONTROLLERBUTTONUP: {
            int pad = controller_button_to_pad(event->cbutton.button);
            if (pad >= 0) app_handle_pad(app, pad, false);
            break;
        }
        case SDL_CONTROLLERAXISMOTION:
            if (event->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) app->left_ax_x = event->caxis.value;
            else if (event->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) app->left_ax_y = event->caxis.value;
            else if (event->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX) app->right_ax_x = event->caxis.value;
            else if (event->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY) app->right_ax_y = event->caxis.value;
            else if (event->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                     event->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                /* v0.1.8: the handheld reports L2/R2 as analog trigger axes.
                 * In the library (and its menus) they are logical pad buttons so
                 * app_handle_pad can switch tabs; in a game they stay game keys. */
                int trig_pad = event->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? PAD_L2 : PAD_R2;
                bool trig_down = event->caxis.value > 12000;
                if (app->logic.screen == APP_SCREEN_LIBRARY)
                    app_handle_pad(app, trig_pad, trig_down);
                else
                    app_send_source(app, trig_pad, trig_down);
            }
            if (app->logic.screen != APP_SCREEN_RUNNING || app->logic.overlay != OVERLAY_NONE) {
                app->left_sector = -1;
                app->right_sector = -1;
                app_release_all_sources(app);
            } else {
                app_handle_axis(app, app->left_ax_x, app->left_ax_y, true);
                app_handle_axis(app, app->right_ax_x, app->right_ax_y, false);
            }
            break;
        case SDL_CONTROLLERDEVICEADDED:
            if (!app->controller && SDL_IsGameController(event->cdevice.which)) {
                app->controller = SDL_GameControllerOpen(event->cdevice.which);
            }
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (app->controller && event->cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(app->controller))) {
                SDL_GameControllerClose(app->controller);
                app->controller = NULL;
            }
            break;
        default:
            break;
    }
}

/* ------------------------------------------------------------------------- */
/* Audio                                                                     */
/* ------------------------------------------------------------------------- */

static void audio_callback(void *userdata, Uint8 *stream, int len)
{
    App *app = (App *)userdata;
    int volume = app->settings.volume;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    int filled = 0;
    unsigned char buffer[4096];
    /* v0.1.9: SDL may ask for more than 4096 bytes; keep reading until the whole
     * callback buffer is filled (or the producer has nothing more yet). */
    while (filled < len) {
        int want = len - filled;
        if (want > (int)sizeof(buffer)) want = (int)sizeof(buffer);
        int got = app->host_started ? host_read_audio(buffer, want) : 0;
        if (got <= 0) break;
        if (volume >= 100) {
            memcpy(stream + filled, buffer, (size_t)got);
        } else {
            const short *src = (const short *)buffer;
            short *dst = (short *)(stream + filled);
            int samples = got / 2;
            for (int i = 0; i < samples; ++i) dst[i] = (short)((int)src[i] * volume / 100);
            got &= ~1;
        }
        filled += got;
        if (got == 0) break;
    }
    if (filled < len) memset(stream + filled, 0, (size_t)(len - filled));
}

static void audio_open(App *app)
{
    SDL_AudioSpec want;
    SDL_AudioSpec have;
    SDL_zero(want);
    want.freq = HOST_AUDIO_RATE;
    want.format = AUDIO_S16LSB;
    want.channels = 2;
    want.samples = 512;
    want.callback = audio_callback;
    want.userdata = app;
    app->audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (app->audio_dev != 0) SDL_PauseAudioDevice(app->audio_dev, 0);
}

/* ------------------------------------------------------------------------- */
/* Rendering, loading and capture                                            */
/* ------------------------------------------------------------------------- */



/* ------------------------------------------------------------------------- */
/* Picture-smoothing post-process filter ("画面滤镜 / Picture filter")       */
/*                                                                           */
/* J2ME games mostly draw low-resolution bitmap art; with integer supersampling */
/* every game pixel becomes a hard SxS block (pixel-art look).  This filter    */
/* detects the uniform logical cells, reconstructs the game picture with a    */
/* Catmull-Rom bicubic upscale (anti-aliased curves, crisp detail) and keeps   */
/* any supersampled AA cells (system-font text, vector primitives) untouched.  */
/* ------------------------------------------------------------------------- */

typedef struct SmoothTap {
    unsigned short idx[4];
    short w[4];
} SmoothTap;

typedef struct SmoothAxisMap {
    unsigned short s0, s1, w;
} SmoothAxisMap;

static SmoothTap smooth_x_taps[4096], smooth_y_taps[4096];
static SmoothAxisMap smooth_src_x[4096], smooth_src_y[4096];
static unsigned short smooth_cell_x[4096], smooth_cell_y[4096];
static unsigned char smooth_row_detail[4096];
static int smooth_cached_ow, smooth_cached_oh, smooth_cached_lw, smooth_cached_lh;
static int smooth_cached_sw, smooth_cached_sh;

static float smooth_cubic_weight(float d)
{
    d = fabsf(d);
    if (d <= 1.0f) return (1.5f * d - 2.5f) * d * d + 1.0f;
    if (d < 2.0f) return ((-0.5f * d + 2.5f) * d - 4.0f) * d + 2.0f;
    return 0.0f;
}

static void smooth_prepare_taps(int out_n, int in_n, SmoothTap *taps)
{
    for (int o = 0; o < out_n && o < 4096; ++o) {
        double pos = ((double)o + 0.5) * (double)in_n / (double)out_n - 0.5;
        int i = (int)floor(pos);
        float f = (float)(pos - i);
        float ws[4];
        double sum = 0.0;
        for (int k = 0; k < 4; ++k) {
            ws[k] = smooth_cubic_weight(f - (float)(k - 1));
            sum += ws[k];
        }
        if (fabs(sum) < 1e-6) sum = 1.0;
        for (int k = 0; k < 4; ++k) {
            int si = i - 1 + k;
            if (si < 0) si = 0; else if (si >= in_n) si = in_n - 1;
            taps[o].idx[k] = (unsigned short)si;
            float v = (float)(ws[k] / sum * 4096.0);
            taps[o].w[k] = (short)(v >= 0.0f ? v + 0.5f : v - 0.5f);
        }
    }
}

static void smooth_map_axis(int i, int out_n, int src_n, SmoothAxisMap *map)
{
    long long denom = 2LL * out_n;
    long long num = (long long)(2 * i + 1) * src_n - out_n;
    if (num <= 0) {
        map->s0 = 0; map->s1 = 0; map->w = 0;
        return;
    }
    if (num >= (long long)(src_n - 1) * denom) {
        map->s0 = (unsigned short)(src_n - 1);
        map->s1 = (unsigned short)(src_n - 1);
        map->w = 0;
        return;
    }
    int base = (int)(num / denom);
    long long rem = num - (long long)base * denom;
    int frac = (int)((rem * 256 + denom / 2) / denom);
    if (frac < 0) frac = 0; else if (frac > 256) frac = 256;
    map->s0 = (unsigned short)base;
    map->s1 = (unsigned short)(base + 1);
    map->w = (unsigned short)frac;
}

static void app_shader_prepare_coords(int out_w, int out_h, int lw, int lh, int sw, int sh)
{
    if (out_w == smooth_cached_ow && out_h == smooth_cached_oh && lw == smooth_cached_lw
            && lh == smooth_cached_lh && sw == smooth_cached_sw && sh == smooth_cached_sh) return;
    smooth_cached_ow = out_w; smooth_cached_oh = out_h;
    smooth_cached_lw = lw; smooth_cached_lh = lh;
    smooth_cached_sw = sw; smooth_cached_sh = sh;
    smooth_prepare_taps(out_w, lw, smooth_x_taps);
    smooth_prepare_taps(out_h, lh, smooth_y_taps);
    for (int x = 0; x < out_w && x < 4096; ++x) {
        int cx = (int)(((long long)(2 * x + 1) * lw) / (2 * out_w));
        if (cx < 0) cx = 0; else if (cx >= lw) cx = lw - 1;
        smooth_cell_x[x] = (unsigned short)cx;
        smooth_map_axis(x, out_w, sw, &smooth_src_x[x]);
    }
    for (int y = 0; y < out_h && y < 4096; ++y) {
        int cy = (int)(((long long)(2 * y + 1) * lh) / (2 * out_h));
        if (cy < 0) cy = 0; else if (cy >= lh) cy = lh - 1;
        smooth_cell_y[y] = (unsigned short)cy;
        smooth_map_axis(y, out_h, sh, &smooth_src_y[y]);
    }
}

static inline int smooth_min4(int a, int b, int c, int d)
{
    int m = a < b ? a : b;
    int n = c < d ? c : d;
    return m < n ? m : n;
}

static inline int smooth_max4(int a, int b, int c, int d)
{
    int m = a > b ? a : b;
    int n = c > d ? c : d;
    return m > n ? m : n;
}

static inline uint32_t smooth_pack(int r, int g, int b)
{
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static inline void smooth_rgb565(uint16_t p, int *r, int *g, int *b)
{
    int r5 = (p >> 11) & 0x1F;
    int g6 = (p >> 5) & 0x3F;
    int b5 = p & 0x1F;
    *r = (r5 << 3) | (r5 >> 2);
    *g = (g6 << 2) | (g6 >> 4);
    *b = (b5 << 3) | (b5 >> 2);
}

/* Builds the logical grid (one colour per game pixel) and the horizontal
 * bicubic pass for a slice of logical rows.  Uniform cells are the normal
 * bitmap-art case; non-uniform SxS cells (anti-aliased vector text) are
 * flagged so the final pass can keep their supersampled pixels untouched.
 * Bicubic overshoot is clamped to the local tap range (anti-ringing) so
 * edges get smooth anti-aliasing without bright/dark halos. */
static void app_shader_build_h_rows(App *app, int out_w, int lw, int sw, int S, int ly0, int ly1)
{
    const uint16_t *src = app->lcd_pixels;
    const int samples = S * S;
    for (int ly = ly0; ly < ly1; ++ly) {
        uint32_t *lrow = app->shader_logical + (size_t)ly * (size_t)lw;
        unsigned char *drow = app->shader_detail + (size_t)ly * (size_t)lw;
        unsigned char has_detail = 0;
        int sy = ly * S;
        for (int lx = 0; lx < lw; ++lx) {
            int sx = lx * S;
            uint16_t p0 = src[(size_t)sy * (size_t)sw + (size_t)sx];
            bool uniform = true;
            int sr = 0, sg = 0, sb = 0;
            for (int dy = 0; dy < S; ++dy) {
                const uint16_t *row = src + (size_t)(sy + dy) * (size_t)sw + (size_t)sx;
                for (int dx = 0; dx < S; ++dx) {
                    uint16_t p = row[dx];
                    if (p != p0) uniform = false;
                    int r, g, b;
                    smooth_rgb565(p, &r, &g, &b);
                    sr += r;
                    sg += g;
                    sb += b;
                }
            }
            if (uniform) {
                int r, g, b;
                smooth_rgb565(p0, &r, &g, &b);
                lrow[lx] = smooth_pack(r, g, b);
                drow[lx] = 0;
            } else {
                lrow[lx] = smooth_pack(sr / samples, sg / samples, sb / samples);
                drow[lx] = 1;
                has_detail = 1;
            }
        }
        smooth_row_detail[ly] = has_detail;
        uint32_t *tr = app->shader_tmp + (size_t)ly * (size_t)out_w;
        for (int x = 0; x < out_w; ++x) {
            const SmoothTap *tp = &smooth_x_taps[x];
            uint32_t p0 = lrow[tp->idx[0]], p1 = lrow[tp->idx[1]];
            uint32_t p2 = lrow[tp->idx[2]], p3 = lrow[tp->idx[3]];
            int w0 = tp->w[0], w1 = tp->w[1], w2 = tp->w[2], w3 = tp->w[3];
            int r0 = (int)((p0 >> 16) & 0xFF), r1 = (int)((p1 >> 16) & 0xFF);
            int r2 = (int)((p2 >> 16) & 0xFF), r3 = (int)((p3 >> 16) & 0xFF);
            int g0 = (int)((p0 >> 8) & 0xFF), g1 = (int)((p1 >> 8) & 0xFF);
            int g2 = (int)((p2 >> 8) & 0xFF), g3 = (int)((p3 >> 8) & 0xFF);
            int b0 = (int)(p0 & 0xFF), b1 = (int)(p1 & 0xFF);
            int b2 = (int)(p2 & 0xFF), b3 = (int)(p3 & 0xFF);
            int r = (r0 * w0 + r1 * w1 + r2 * w2 + r3 * w3 + 2048) >> 12;
            int g = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + 2048) >> 12;
            int b = (b0 * w0 + b1 * w1 + b2 * w2 + b3 * w3 + 2048) >> 12;
            int rlo = smooth_min4(r0, r1, r2, r3), rhi = smooth_max4(r0, r1, r2, r3);
            int glo = smooth_min4(g0, g1, g2, g3), ghi = smooth_max4(g0, g1, g2, g3);
            int blo = smooth_min4(b0, b1, b2, b3), bhi = smooth_max4(b0, b1, b2, b3);
            if (r < rlo) r = rlo; else if (r > rhi) r = rhi;
            if (g < glo) g = glo; else if (g > ghi) g = ghi;
            if (b < blo) b = blo; else if (b > bhi) b = bhi;
            tr[x] = smooth_pack(r, g, b);
        }
    }
}

static inline uint32_t app_shader_source_bilinear(const App *app, int sw, int sh,
        const SmoothAxisMap *xm, const SmoothAxisMap *ym)
{
    const uint16_t *r0 = app->lcd_pixels + (size_t)ym->s0 * (size_t)sw;
    const uint16_t *r1 = app->lcd_pixels + (size_t)ym->s1 * (size_t)sw;
    int wx = xm->w, ax = 256 - wx;
    int wy = ym->w, ay = 256 - wy;
    int ar, ag, ab, br, bg, bb, cr, cg, cb, dr, dg, db;
    smooth_rgb565(r0[xm->s0], &ar, &ag, &ab);
    smooth_rgb565(r0[xm->s1], &br, &bg, &bb);
    smooth_rgb565(r1[xm->s0], &cr, &cg, &cb);
    smooth_rgb565(r1[xm->s1], &dr, &dg, &db);
    int w00 = ax * ay, w10 = wx * ay, w01 = ax * wy, w11 = wx * wy;
    int r = (ar * w00 + br * w10 + cr * w01 + dr * w11 + 32768) >> 16;
    int g = (ag * w00 + bg * w10 + cg * w01 + dg * w11 + 32768) >> 16;
    int b = (ab * w00 + bb * w10 + cb * w01 + db * w11 + 32768) >> 16;
    (void)sh;
    return smooth_pack(r, g, b);
}

/* Vertical bicubic pass: produces the final output rows. */
static void app_shader_v_rows(App *app, int out_w, int out_h, int lw, int sw, int sh, int y0, int y1)
{
    for (int y = y0; y < y1; ++y) {
        const SmoothTap *tp = &smooth_y_taps[y];
        const uint32_t *rows[4];
        rows[0] = app->shader_tmp + (size_t)tp->idx[0] * (size_t)out_w;
        rows[1] = app->shader_tmp + (size_t)tp->idx[1] * (size_t)out_w;
        rows[2] = app->shader_tmp + (size_t)tp->idx[2] * (size_t)out_w;
        rows[3] = app->shader_tmp + (size_t)tp->idx[3] * (size_t)out_w;
        int w0 = tp->w[0], w1 = tp->w[1], w2 = tp->w[2], w3 = tp->w[3];
        uint32_t *dst = app->shader_pixels + (size_t)y * (size_t)out_w;
        int cy = smooth_cell_y[y];
        bool row_detail = smooth_row_detail[cy] != 0;
        const unsigned char *drow = row_detail
                ? app->shader_detail + (size_t)cy * (size_t)lw : NULL;
        const SmoothAxisMap ym = smooth_src_y[y];
        for (int x = 0; x < out_w; ++x) {
            if (drow) {
                int cx = smooth_cell_x[x];
                bool near_detail = false;
                for (int dy = -1; dy <= 1 && !near_detail; ++dy) {
                    int ny2 = cy + dy;
                    if (ny2 < 0 || ny2 >= smooth_cached_lh) continue;
                    const unsigned char *nr = app->shader_detail + (size_t)ny2 * (size_t)lw;
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx2 = cx + dx;
                        if (nx2 < 0 || nx2 >= lw) continue;
                        if (nr[nx2]) { near_detail = true; break; }
                    }
                }
                if (near_detail) {
                    dst[x] = app_shader_source_bilinear(app, sw, sh, &smooth_src_x[x], &ym);
                    continue;
                }
            }
            uint32_t p0 = rows[0][x], p1 = rows[1][x], p2 = rows[2][x], p3 = rows[3][x];
            int r0 = (int)((p0 >> 16) & 0xFF), r1 = (int)((p1 >> 16) & 0xFF);
            int r2 = (int)((p2 >> 16) & 0xFF), r3 = (int)((p3 >> 16) & 0xFF);
            int g0 = (int)((p0 >> 8) & 0xFF), g1 = (int)((p1 >> 8) & 0xFF);
            int g2 = (int)((p2 >> 8) & 0xFF), g3 = (int)((p3 >> 8) & 0xFF);
            int b0 = (int)(p0 & 0xFF), b1 = (int)(p1 & 0xFF);
            int b2 = (int)(p2 & 0xFF), b3 = (int)(p3 & 0xFF);
            int r = (r0 * w0 + r1 * w1 + r2 * w2 + r3 * w3 + 2048) >> 12;
            int g = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + 2048) >> 12;
            int b = (b0 * w0 + b1 * w1 + b2 * w2 + b3 * w3 + 2048) >> 12;
            int rlo = smooth_min4(r0, r1, r2, r3), rhi = smooth_max4(r0, r1, r2, r3);
            int glo = smooth_min4(g0, g1, g2, g3), ghi = smooth_max4(g0, g1, g2, g3);
            int blo = smooth_min4(b0, b1, b2, b3), bhi = smooth_max4(b0, b1, b2, b3);
            if (r < rlo) r = rlo; else if (r > rhi) r = rhi;
            if (g < glo) g = glo; else if (g > ghi) g = ghi;
            if (b < blo) b = blo; else if (b > bhi) b = bhi;
            dst[x] = smooth_pack(r, g, b);
        }
    }
}

#ifndef _WIN32
typedef struct ShaderRowJob {
    App *app;
    int out_w, out_h, lw, sw, sh, S, y0, y1;
} ShaderRowJob;

static void *app_shader_build_h_worker(void *arg)
{
    ShaderRowJob *job = (ShaderRowJob *)arg;
    app_shader_build_h_rows(job->app, job->out_w, job->lw, job->sw, job->S, job->y0, job->y1);
    return NULL;
}

static void *app_shader_v_worker(void *arg)
{
    ShaderRowJob *job = (ShaderRowJob *)arg;
    app_shader_v_rows(job->app, job->out_w, job->out_h, job->lw, job->sw, job->sh, job->y0, job->y1);
    return NULL;
}
#endif

static bool app_update_shader_texture(App *app, int out_w, int out_h)
{
    if (out_w <= 0 || out_h <= 0 || out_w > 4096 || out_h > 4096) return false;
    if (!app->lcd_pixels || app->lcd_width <= 0 || app->lcd_height <= 0 ||
        app->frame_width <= 0 || app->frame_height <= 0) return false;
    int lw = app->lcd_width;
    int lh = app->lcd_height;
    int sw = app->frame_width, sh = app->frame_height;
    if (sw <= 0 || sh <= 0) return false;
    int S = 1;
    if (sw != lw || sh != lh) {
        int sx = (sw % lw == 0) ? sw / lw : 0;
        int sy = (sh % lh == 0) ? sh / lh : 0;
        if (sx > 0 && sx == sy) S = sx;
        else { lw = sw; lh = sh; S = 1; }
    }
    if (!app->shader_texture || app->shader_w != out_w || app->shader_h != out_h) {
        SDL_Texture *tex = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             out_w, out_h);
        if (!tex) return false;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
        if (app->shader_texture) SDL_DestroyTexture(app->shader_texture);
        app->shader_texture = tex;
        app->shader_w = out_w;
        app->shader_h = out_h;
    }
    size_t need = (size_t)out_w * (size_t)out_h;
    if (app->shader_capacity < need) {
        uint32_t *grown = (uint32_t *)realloc(app->shader_pixels, need * sizeof(uint32_t));
        if (!grown) return false;
        app->shader_pixels = grown;
        app->shader_capacity = need;
    }
    size_t tmp_need = (size_t)out_w * (size_t)lh;
    if (app->shader_tmp_capacity < tmp_need) {
        uint32_t *grown = (uint32_t *)realloc(app->shader_tmp, tmp_need * sizeof(uint32_t));
        if (!grown) return false;
        app->shader_tmp = grown;
        app->shader_tmp_capacity = tmp_need;
    }
    size_t logical_need = (size_t)lw * (size_t)lh;
    if (app->shader_logical_capacity < logical_need) {
        uint32_t *grown = (uint32_t *)realloc(app->shader_logical, logical_need * sizeof(uint32_t));
        if (!grown) return false;
        app->shader_logical = grown;
        app->shader_logical_capacity = logical_need;
    }
    if (app->shader_detail_capacity < logical_need) {
        unsigned char *grown = (unsigned char *)realloc(app->shader_detail, logical_need);
        if (!grown) return false;
        app->shader_detail = grown;
        app->shader_detail_capacity = logical_need;
    }
    app_shader_prepare_coords(out_w, out_h, lw, lh, sw, sh);

    int cpus = SDL_GetCPUCount();
    if (cpus < 1) cpus = 1;
    if (cpus > 4) cpus = 4;
    int nthreads = cpus;
    if ((long long)out_w * out_h < 60000 || lh < nthreads * 16) nthreads = 1;
#ifndef _WIN32
    if (nthreads > 1) {
        ShaderRowJob jobs[4];
        pthread_t tids[4];
        int ycut[5];
        for (int i = 0; i <= nthreads; ++i) ycut[i] = lh * i / nthreads;
        int created = 0, failed[4], failed_count = 0;
        for (int i = 1; i < nthreads; ++i) {
            jobs[i].app = app; jobs[i].out_w = out_w; jobs[i].out_h = out_h;
            jobs[i].lw = lw; jobs[i].sw = sw; jobs[i].sh = sh; jobs[i].S = S;
            jobs[i].y0 = ycut[i]; jobs[i].y1 = ycut[i + 1];
            if (pthread_create(&tids[created], NULL, app_shader_build_h_worker, &jobs[i]) == 0) created++;
            else failed[failed_count++] = i;
        }
        app_shader_build_h_rows(app, out_w, lw, sw, S, ycut[0], ycut[1]);
        for (int f = 0; f < failed_count; ++f) {
            int i = failed[f];
            app_shader_build_h_rows(app, out_w, lw, sw, S, ycut[i], ycut[i + 1]);
        }
        for (int i = 0; i < created; ++i) pthread_join(tids[i], NULL);

        for (int i = 0; i <= nthreads; ++i) ycut[i] = out_h * i / nthreads;
        created = 0; failed_count = 0;
        for (int i = 1; i < nthreads; ++i) {
            jobs[i].y0 = ycut[i]; jobs[i].y1 = ycut[i + 1];
            if (pthread_create(&tids[created], NULL, app_shader_v_worker, &jobs[i]) == 0) created++;
            else failed[failed_count++] = i;
        }
        app_shader_v_rows(app, out_w, out_h, lw, sw, sh, ycut[0], ycut[1]);
        for (int f = 0; f < failed_count; ++f) {
            int i = failed[f];
            app_shader_v_rows(app, out_w, out_h, lw, sw, sh, ycut[i], ycut[i + 1]);
        }
        for (int i = 0; i < created; ++i) pthread_join(tids[i], NULL);
    } else
#endif
    {
        app_shader_build_h_rows(app, out_w, lw, sw, S, 0, lh);
        app_shader_v_rows(app, out_w, out_h, lw, sw, sh, 0, out_h);
    }
    SDL_UpdateTexture(app->shader_texture, NULL, app->shader_pixels, out_w * 4);
    return true;
}

static void render_scene(App *app)
{
    J2meUi *ui = &app->ui;
    int draw_w = app->window_width, draw_h = app->window_height;
    int out_w = draw_w, out_h = draw_h;
    if (!app->capture_mode && SDL_GetRendererOutputSize(app->renderer, &out_w, &out_h) == 0 && out_w > 0 && out_h > 0) {
        draw_w = out_w;
        draw_h = out_h;
        app->window_width = draw_w;
        app->window_height = draw_h;
    }
    ui->width = draw_w > 0 ? draw_w : 640;
    ui->height = draw_h > 0 ? draw_h : 480;

    const Settings *settings = app_cur_settings(app);
    float inv = 1.0f / ui->scale;
    /* The UI (ui_scale) is relative to 640x480; layout_viewport() works in
     * logical coordinates, so give it the logical window and scale back below. */
    int logical_w = (int)lroundf((float)ui->width * inv);
    int logical_h = (int)lroundf((float)ui->height * inv);
    LcdViewport view = layout_viewport(logical_w, logical_h, app->lcd_width, app->lcd_height, settings);
    float offset_x = (logical_w - 640.0f) * 0.5f;
    if (offset_x < 0.0f) offset_x = 0.0f;
    float offset_y = (logical_h - 480.0f) * 0.5f;
    if (offset_y < 0.0f) offset_y = 0.0f;

    char installed_root[MAX_PATH_LEN];
    join_path(installed_root, sizeof(installed_root), app->save_dir, "j2me-data");
    UiScene scene;
    memset(&scene, 0, sizeof(scene));
    scene.settings = settings;
    scene.logic = &app->logic;
    scene.programs = &app->programs;
    scene.directory = &app->directory;
    scene.favorites = app->favorites;
    scene.library_first = app->library_first;
    scene.data_root = app->data_root;
    scene.default_data_root = app->default_data_root;
    scene.installed_root = installed_root;
    scene.version = EASYJ2ME_VERSION;
    scene.toast = app->toast;
    scene.toast_visible = app->toast[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), app->toast_until);
    scene.starting_program = app->starting_program;
    scene.starting_name = app->starting_name;
    scene.runtime_ready = app->runtime_available;
    scene.runtime_error = app->runtime_error;
    scene.about_overlay = app->about_overlay;
    scene.lcd_texture = app->lcd_texture;
    scene.lcd_width = app->lcd_width;
    scene.lcd_height = app->lcd_height;
    scene.lcd_frame_valid = app->lcd_frame_valid;
    scene.lcd_scale_w = ui->width;
    scene.lcd_scale_h = ui->height;
    scene.lcd_angle = view.angle;
    scene.lcd_dst_x = (int)lroundf(view.dst_x + offset_x);
    scene.lcd_dst_y = (int)lroundf(view.dst_y + offset_y);
    scene.lcd_dst_w = (int)lroundf(view.dst_w);
    scene.lcd_dst_h = (int)lroundf(view.dst_h);
    scene.lcd_center_x = (int)lroundf(view.center_x + offset_x);
    scene.lcd_center_y = (int)lroundf(view.center_y + offset_y);

    if (app->frame_dirty) app_update_lcd_texture(app);
    if (settings->lcd_filter == LCD_FILTER_SMOOTH && app->lcd_frame_valid) {
        int pwd = (int)lroundf(scene.lcd_dst_w * ui->scale);
        int phd = (int)lroundf(scene.lcd_dst_h * ui->scale);
        if (pwd < 1) pwd = 1;
        if (phd < 1) phd = 1;
        if (app_update_shader_texture(app, pwd, phd)) scene.lcd_texture = app->shader_texture;
    }

    ui_draw_scene(ui, &scene);
    SDL_RenderPresent(app->renderer);
    app->last_present_ms = SDL_GetTicks();
}

static bool save_screenshot(App *app, const char *path)
{
    int w = 0, h = 0;
    if (SDL_GetRendererOutputSize(app->renderer, &w, &h) != 0) return false;
    unsigned char *pixels = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!pixels) return false;
    if (SDL_RenderReadPixels(app->renderer, NULL, SDL_PIXELFORMAT_ARGB8888, pixels, w * 4) != 0) {
        free(pixels);
        return false;
    }
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
    bool ok = surface && SDL_SaveBMP(surface, path) == 0;
    if (surface) SDL_FreeSurface(surface);
    free(pixels);
    return ok;
}

static bool app_copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in) return false;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return false; }
    char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    }
    if (ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;
    return ok;
}

static void app_start_program(App *app, int index)
{
    if (index < 0 || index >= app->programs.count) return;
    const Program *program = &app->programs.items[index];
    app->starting_program = true;
    snprintf(app->starting_name, sizeof(app->starting_name), "%s", app_program_label(program));
    snprintf(app->starting_rel, sizeof(app->starting_rel), "%s", program->rel_path);
    app->dirty = true;
    render_scene(app);

    app_apply_profile_for_start(app, program->rel_path);

    /* v0.1.7: install to the app's own j2me-data folder like a launcher does.
     * Layout: <save_dir>/j2me-data/<jar name>/<jar name>.jar (+ its rms data).
     * If that jar already exists (an installed copy matched by file name), it is
     * launched directly and no installation is repeated. */
    char install_dir[MAX_PATH_LEN];
    app_game_data_dir(app, program->path, install_dir, sizeof(install_dir));
    ensure_dir(install_dir);
    char install_name[320];
    snprintf(install_name, sizeof(install_name), "%s.jar", program->name);
    char installed_path[MAX_PATH_LEN];
    join_path(installed_path, sizeof(installed_path), install_dir, install_name);
    if (!file_exists(installed_path)) {
        if (!app_copy_file(program->path, installed_path)) {
            app->starting_program = false;
            app_end_active_profile(app);
            char message[640];
            snprintf(message, sizeof(message), tr(app->english, "无法安装 %s：%s", "Could not install %s: %s"),
                     program->name, tr(app->english, "无法复制到 j2me-data", "could not copy it to j2me-data"));
            app_set_toast(app, message, 6000);
            return;
        }
    }

    char error[512];
    error[0] = '\0';
    if (!host_launch(app, installed_path, error, sizeof(error))) {
        app->starting_program = false;
        app_end_active_profile(app);
        char message[640];
        snprintf(message, sizeof(message), tr(app->english, "无法启动 %s：%s", "Could not start %s: %s"),
                 program->name, error[0] ? error : tr(app->english, "未知错误", "unknown error"));
        app_set_toast(app, message, 6500);
        return;
    }
    /* The emulator is a separate process: never wait for it on this UI
     * thread.  Arm the non-blocking start watchdog and let the main loop
     * finish the start when the session files appear.  The logic already sees
     * the game as running, so SELECT opens the program menu during startup. */
    app->host_wait_start = true;
    app->host_wait_deadline = SDL_GetTicks64() + 40000;
    app->pending_load_index = -1;
    logic_set_running(&app->logic);
    app_history_add(app, program->rel_path);
    app->dirty = true;
}


/* Deterministic Store capture scenes. */
static void capture_tap(AppLogic *logic, int pad)
{
    LogicEffects fx;
    logic_handle_button(logic, pad, true, &fx);
    logic_handle_button(logic, pad, false, &fx);
}

static void prepare_capture_scenario(App *app)
{
    const char *scenario = app->scenario;
    if (strcmp(scenario, "menu") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
    } else if (strcmp(scenario, "display") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_A);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "display_adv") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_A);
        for (int i = 0; i < 6; ++i) capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "phone") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_A);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "mapping") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_A);
        for (int i = 0; i < 27; ++i) capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "picker") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_A);
        for (int i = 0; i < 3; ++i) capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_A);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "directory") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_DPAD_DOWN);
        app_handle_pad(app, PAD_A, true);
        app_handle_pad(app, PAD_A, false);
        for (int i = 0; i < 3; ++i) capture_tap(&app->logic, PAD_DPAD_DOWN);
    } else if (strcmp(scenario, "about") == 0) {
        capture_tap(&app->logic, PAD_SELECT);
        for (int i = 0; i < 3; ++i) capture_tap(&app->logic, PAD_DPAD_DOWN);
        capture_tap(&app->logic, PAD_A);
        app->about_overlay = true;
    } else if (strcmp(scenario, "home") == 0) {
        if (app->programs.count > 0) {
            app->logic.program_focus = 0;
            app_start_program(app, 0);
        }
    } else if (strcmp(scenario, "programmenu") == 0) {
        app->logic.overlay = OVERLAY_PROGRAM_MENU;
        app->logic.program_menu_focus = 0;
    } else if (strcmp(scenario, "gamecfg") == 0) {
        app->logic.overlay = OVERLAY_GAME_CONFIG;
        app->logic.game_config_focus = 0;
        app->logic.game_config_enabled = 1;
    } else if (strcmp(scenario, "gamecfgflow") == 0) {
        /* Scripted end-to-end check of the game-config flow through the real
         * pad path: Y -> down x2 -> A -> switch ON -> display settings -> screen
         * size -> B -> B (commit) -> B.  Afterwards profiles.ini should hold
         * enabled=1 and the changed screen size. */
        if (app->programs.count > 0) {
            app_handle_pad(app, PAD_Y, true); app_handle_pad(app, PAD_Y, false);
            for (int i = 0; i < 2; ++i) { app_handle_pad(app, PAD_DPAD_DOWN, true); app_handle_pad(app, PAD_DPAD_DOWN, false); }
            app_handle_pad(app, PAD_A, true); app_handle_pad(app, PAD_A, false);
            app_handle_pad(app, PAD_A, true); app_handle_pad(app, PAD_A, false);
            app_handle_pad(app, PAD_DPAD_DOWN, true); app_handle_pad(app, PAD_DPAD_DOWN, false);
            app_handle_pad(app, PAD_A, true); app_handle_pad(app, PAD_A, false);
            for (int i = 0; i < 2; ++i) { app_handle_pad(app, PAD_DPAD_DOWN, true); app_handle_pad(app, PAD_DPAD_DOWN, false); }
            app_handle_pad(app, PAD_DPAD_RIGHT, true); app_handle_pad(app, PAD_DPAD_RIGHT, false);
            app_handle_pad(app, PAD_B, true); app_handle_pad(app, PAD_B, false);
            app_handle_pad(app, PAD_B, true); app_handle_pad(app, PAD_B, false);
            app_handle_pad(app, PAD_B, true); app_handle_pad(app, PAD_B, false);
        }
    } else if (strcmp(scenario, "profilegame") == 0) {
        /* A profile with enabled=1 and screen 320x240 for the first program:
         * starting it must use the profile's 320x240 (not the global default). */
        if (app->programs.count > 0) {
            memset(&app->profiles[0], 0, sizeof(app->profiles[0]));
            snprintf(app->profiles[0].rel_path, sizeof(app->profiles[0].rel_path), "%s",
                     app->programs.items[0].rel_path);
            app->profiles[0].enabled = 1;
            app->profiles[0].screen_size = SCREEN_SIZE_320X240;
            app->profiles[0].position = DISPLAY_POSITION_CENTER;
            app->profiles[0].mode = DISPLAY_MODE_AUTO;
            app->profiles[0].orientation = DISPLAY_ORIENTATION_0;
            app->profiles[0].frame_rate = FRAME_RATE_AUTO;
            app->profiles[0].speed = GAME_SPEED_1X;
            app->profiles[0].hd = HD_RENDER_2X;
            app->profiles[0].lcd_filter = LCD_FILTER_SMOOTH;
            memcpy(app->profiles[0].mapping, app->settings.mapping, sizeof(app->profiles[0].mapping));
            app->profile_count = 1;
            app->logic.program_focus = 0;
            app_start_program(app, 0);
        }
    } else if (strcmp(scenario, "sort") == 0) {
        app->logic.overlay = OVERLAY_PROGRAM_SORT;
        app->logic.program_sort_focus = 0;
    } else if (strcmp(scenario, "delete") == 0) {
        app->logic.overlay = OVERLAY_CONFIRM_DELETE_PROGRAM;
    } else if (strcmp(scenario, "exitconfirm") == 0) {
        app->logic.overlay = OVERLAY_CONFIRM_EXIT_APP;
    } else if (strcmp(scenario, "loadingmenu") == 0) {
        /* Regression capture: SELECT opens the program menu while the JVM host
         * is still starting (starting_program is true and the loading panel is shown). */
        if (app->programs.count > 0) {
            app->logic.program_focus = 0;
            app_start_program(app, 0);
            app_handle_pad(app, PAD_SELECT, true);
            app_handle_pad(app, PAD_SELECT, false);
        }
    } else if (strcmp(scenario, "gametime") == 0) {
        if (app->programs.count > 0) {
            app->logic.program_focus = 0;
            app_start_program(app, 0);
        }
    } else if (strcmp(scenario, "game") == 0) {
        if (app->programs.count > 0) {
            app->logic.program_focus = 0;
            app_start_program(app, 0);
        }
    } else if (strcmp(scenario, "library") != 0) {
        SDL_Log("EasyJ2me: unknown capture scenario '%s'; using library", scenario);
    }
    app->dirty = true;
}

/* Plays a scripted key sequence against the started MIDlet for captures.
 * Keys: F = OK/fire, U/D/L/R = directions, 0-9 = keypad, q/w = softkeys. */
static void capture_game_pump(App *app, int frames, unsigned char *raw_copy)
{
    if (!app->host_started) return;
    for (int i = 0; i < frames; ++i) {
        host_pump_audio();
        app_take_frame(app);
        if (raw_copy && app->lcd_pixels) {
            memcpy(raw_copy, app->lcd_pixels, (size_t)app->frame_width * (size_t)app->frame_height * 2);
        }
        if (app->frame_dirty) app_update_lcd_texture(app);
        easy_sleep_ms(16);
    }
}

static void capture_game_script(App *app, const char *keys)
{
    Uint64 deadline = SDL_GetTicks64() + 12000;
    bool ready = false;
    while (app->host_started && SDL_GetTicks64() < deadline) {
        unsigned char seq = 0;
        char path[MAX_PATH_LEN];
        const char *dir = host_media_dir();
        snprintf(path, sizeof(path), "%s/frame.seq", dir);
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t n = fread(&seq, 1, 1, f);
            fclose(f);
            if (n == 1 && seq != 0) { ready = true; break; }
        }
        host_pump_audio();
        app_take_frame(app);
        if (app->frame_dirty) app_update_lcd_texture(app);
        easy_sleep_ms(16);
    }
    (void)ready;
    capture_game_pump(app, 20, NULL);
    int total = keys ? (int)strlen(keys) : 0;
    for (int k = 0; k < total; ++k) {
        char c = keys[k];
        int key = 0;
        if (c == 'F') key = 0x0D;
        else if (c == 'U') key = 0x26;
        else if (c == 'D') key = 0x28;
        else if (c == 'L') key = 0x25;
        else if (c == 'R') key = 0x27;
        else if (c >= '0' && c <= '9') key = '0' + (c - '0');
        else if (c == 'q' || c == 'w') key = (int)c;
        else if (c == ',') { capture_game_pump(app, 8, NULL); continue; }
        else if (c == 'b') {
            /* Lower-case b: the physical B/OK button through the real pad path
             * (logic -> program_press -> J2ME_EVENT), unlike 'F' which writes
             * the key straight to the Java host. */
            app_handle_pad(app, PAD_B, true);
            host_flush_input();
            capture_game_pump(app, 8, NULL);
            app_handle_pad(app, PAD_B, false);
            host_flush_input();
            capture_game_pump(app, 8, NULL);
            continue;
        }
        else if (c == '>' || c == '<') {
            /* right stick left/right through the real axis handler (for testing the
             * PAD_RSTICK_LEFT/RIGHT mapping): > = right, < = left */
            app_handle_axis(app, c == '>' ? 30000 : -30000, 0, false);
            capture_game_pump(app, 8, NULL);
            app_handle_axis(app, 0, 0, false);
            capture_game_pump(app, 8, NULL);
            continue;
        }
        else if (c == 'y' || c == 'a') {
            /* physical Y (left soft key) / A (right soft key) through the pad path */
            int pad = c == 'y' ? PAD_Y : PAD_A;
            app_handle_pad(app, pad, true);
            host_flush_input();
            capture_game_pump(app, 8, NULL);
            app_handle_pad(app, pad, false);
            host_flush_input();
            capture_game_pump(app, 8, NULL);
            continue;
        }
        else if (c == 'u' || c == 'd' || c == 'l' || c == 'r') {
            /* 8-way pad script: "u"/"r" press and keep holding (so "ur" makes a
             * diagonal), "u-"/"r-" release.  A lone direction followed by a
             * non-direction token is pressed and released like a tap. */
            int pad = c == 'u' ? PAD_DPAD_UP : c == 'd' ? PAD_DPAD_DOWN : c == 'l' ? PAD_DPAD_LEFT : PAD_DPAD_RIGHT;
            bool releasing = (k + 1 < total && keys[k + 1] == '-');
            if (releasing) ++k;
            bool tap = !releasing && !(k + 1 < total && (keys[k + 1] == 'u' || keys[k + 1] == 'd' ||
                                                         keys[k + 1] == 'l' || keys[k + 1] == 'r'));
            app_handle_pad(app, pad, !releasing);
            host_flush_input();
            /* Long enough for the diagonal gate (~55 ms) and the settle window
             * (~110 ms) to complete inside a scripted capture. */
            for (int tick = 0; tick < 12; ++tick) {
                app_dir_tick(app);
                capture_game_pump(app, 1, NULL);
            }
            if (tap) {
                app_handle_pad(app, pad, false);
                host_flush_input();
                capture_game_pump(app, 6, NULL);
            }
            continue;
        }
        if (!key) continue;
        host_send_key(key, true);
        host_flush_input();
        capture_game_pump(app, 8, NULL);
        host_send_key(key, false);
        host_flush_input();
        capture_game_pump(app, 8, NULL);
    }
    capture_game_pump(app, 30, NULL);
}

static bool parse_size(const char *text, int *width, int *height)
{
    char *end = NULL;
    long w = strtol(text, &end, 10);
    if (end == text) return false;
    while (*end == ' ' || *end == ',') ++end;
    if (*end == 'x' || *end == 'X') ++end;
    long h = strtol(end, &end, 10);
    if (w < 240 || h < 180 || w > 8192 || h > 8192) return false;
    *width = (int)w;
    *height = (int)h;
    return true;
}

/* v0.1.7: held D-pad auto-repeat in the library.  The first repeat comes after
 * a short hold; the step interval then shrinks from 150 ms to 30 ms over three
 * seconds and stays at the fastest value. */
static void app_library_repeat_tick(App *app)
{
    if (app->logic.screen != APP_SCREEN_LIBRARY || app->logic.overlay != OVERLAY_NONE) {
        app->lib_repeat_pad = -1;
        return;
    }
    int pad = -1;
    if (app->logic.pad_down[PAD_DPAD_DOWN]) pad = PAD_DPAD_DOWN;
    else if (app->logic.pad_down[PAD_DPAD_UP]) pad = PAD_DPAD_UP;
    if (pad < 0) { app->lib_repeat_pad = -1; return; }
    Uint64 now = SDL_GetTicks64();
    if (app->lib_repeat_pad != pad) {
        app->lib_repeat_pad = pad;
        app->lib_repeat_start_ms = now;
        app->lib_repeat_next_ms = now + 420;
        return;
    }
    if (app->logic.program_count <= 0 || now < app->lib_repeat_next_ms) return;
    logic_move_program_focus(&app->logic, pad == PAD_DPAD_DOWN ? 1 : -1);
    Uint64 age = now - app->lib_repeat_start_ms;
    if (age > 3000) age = 3000;
    Uint64 interval = 150 - (120 * age) / 3000;
    app->lib_repeat_next_ms = now + interval;
    app_sync_library_scroll(app);
    app->dirty = true;
}

static void app_tick_maintenance(App *app)
{
    app_library_repeat_tick(app);
    if (app->focus_release_deadline_ms != 0 && SDL_GetTicks64() >= app->focus_release_deadline_ms) {
        app->focus_release_deadline_ms = 0;
        app_release_all_sources(app);
        for (int pad = 0; pad < PAD_COUNT; ++pad) {
            if (app->logic.pad_down[pad]) {
                LogicEffects fx;
                logic_handle_button(&app->logic, pad, false, &fx);
                app_execute_effects(app, &fx);
            }
        }
        app->dirty = true;
    }
    if (app->pending_load_index >= 0) {
        int index = app->pending_load_index;
        app->pending_load_index = -1;
        app_start_program(app, index);
        return;
    }
    app_poll_start_wait(app);
    if (app->host_started) {
        if (!host_running()) {
            if (app->host_status_ready && app->host_status_ok) {
                char message[720];
                /* v0.1.9: a normal exit only says that the game exited - the
                 * host.log tail (MIDlet lines, Java stack frames) is never put
                 * into the toast.  The log is still copied for diagnostics. */
                snprintf(message, sizeof(message), "%s",
                         tr(app->english, "游戏已退出", "The game exited"));
                app_copy_host_log(app);
                app_finish_game_exit(app, message, 2000);
            } else {
                char message[720];
                snprintf(message, sizeof(message), tr(app->english, "%s 意外停止：%s", "%s stopped unexpectedly: %s"),
                         app->starting_name[0] ? app->starting_name : "J2ME",
                         app->host_error[0] ? app->host_error : tr(app->english, "未知错误", "unknown error"));
                app_finish_game_exit(app, message, 7500);
            }
            return;
        }
        app_take_frame(app);
        /* Game speed can be changed from the menu while the MIDlet runs. */
        int want_speed = settings_speed_factor(app_cur_settings(app)->speed);
        if (want_speed != app->sent_speed && host_send_speed(want_speed)) app->sent_speed = want_speed;
        /* v1.5.19: no host_pump_audio() ("P" write) here any more.  The Java
         * hostLoop calls PlatformPlayer.pumpAudio() itself every iteration, so
         * the 1 ms native tick was only adding a write system call + input
         * parsing churn ~400 times a second. */
        /* A MIDlet that throws is reported as {"ok":false,"error":...} but the
         * Java process keeps running (its main thread sleeps), so the screen
         * would freeze on the last frame.  Poll the status a couple of times
         * a second and turn such a failure into a visible message. */
        Uint64 now = SDL_GetTicks64();
        if (now - app->host_status_check_ms >= 400) {
            app->host_status_check_ms = now;
            char err[380];
            if (host_status_error(err, sizeof(err))) {
                char message[720];
                snprintf(message, sizeof(message), tr(app->english, "%s 运行出错：%s", "%s stopped with an error: %s"),
                         app->starting_name[0] ? app->starting_name : "J2ME", err);
                app_copy_host_log(app);
                app_finish_game_exit(app, message, 15000);
                return;
            }
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Main                                                                      */
/* ------------------------------------------------------------------------- */

int main(int argc, char *argv[])
{
    /* v0.1.7: the merged library can hold up to 8192 games, so keep App in BSS
     * instead of on the stack. */
    static App app;
    memset(&app, 0, sizeof(app));
    g_app = &app;
    app.pending_load_index = -1;
    app.lib_repeat_pad = -1;
    app.left_sector = -1;
    app.right_sector = -1;
    app.running = true;
    app.dirty = true;
    app.lcd_width = HOST_LCD_WIDTH;
    app.lcd_height = HOST_LCD_HEIGHT;
    settings_defaults(&app.settings);
    app.editing_profile = -1;
    app.active_profile = -1;

    int requested_width = 0, requested_height = 0;
    int lcd_override_w = 0, lcd_override_h = 0;
    const char *save_dir_arg = NULL;
    const char *data_dir_arg = NULL;
    const char *lang = getenv("GIZLET_LANG");
    const char *capture_keys = "";
    bool capture = false;
    bool fresh_settings = false;
    bool force_default_dir = false;
    {
        const char *swap = getenv("GIZLET_SWAP_AB");
        app.swap_ab = swap && strcmp(swap, "1") == 0;
    }

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--lcd") == 0 && i + 1 < argc) {
            if (!parse_size(argv[++i], &lcd_override_w, &lcd_override_h)) {
                fprintf(stderr, "Invalid --lcd (expected WIDTHxHEIGHT)\n");
                return 2;
            }
        } else if (strcmp(arg, "--size") == 0 && i + 1 < argc) {
            if (!parse_size(argv[++i], &requested_width, &requested_height)) {
                fprintf(stderr, "Invalid --size (expected WIDTHxHEIGHT)\n");
                return 2;
            }
        } else if (strcmp(arg, "--root") == 0 && i + 1 < argc) {
            snprintf(app.forced_root, sizeof(app.forced_root), "%s", argv[++i]);
        } else if (strcmp(arg, "--save-dir") == 0 && i + 1 < argc) {
            save_dir_arg = argv[++i];
        } else if (strcmp(arg, "--data-dir") == 0 && i + 1 < argc) {
            data_dir_arg = argv[++i];
        } else if (strcmp(arg, "--capture-dir") == 0 && i + 1 < argc) {
            snprintf(app.capture_dir, sizeof(app.capture_dir), "%s", argv[++i]);
            capture = true;
        } else if (strcmp(arg, "--scenario") == 0 && i + 1 < argc) {
            snprintf(app.scenario, sizeof(app.scenario), "%s", argv[++i]);
        } else if (strcmp(arg, "--keys") == 0 && i + 1 < argc) {
            capture_keys = argv[++i];
        } else if (strcmp(arg, "--font") == 0 && i + 1 < argc) {
            snprintf(app.font_override, sizeof(app.font_override), "%s", argv[++i]);
            SDL_setenv("EASYJ2ME_FONT", app.font_override, 1);
        } else if (strcmp(arg, "--lang") == 0 && i + 1 < argc) {
            lang = argv[++i];
        } else if (strcmp(arg, "--fresh-settings") == 0) {
            fresh_settings = true;
        } else if (strcmp(arg, "--default-data-dir") == 0) {
            force_default_dir = true;
        } else if (strcmp(arg, "--swap-ab") == 0) {
            app.swap_ab = true;
        } else if (strcmp(arg, "--no-swap-ab") == 0) {
            app.swap_ab = false;
        } else if (strcmp(arg, "--version") == 0) {
            printf("EasyJ2me %s\n", EASYJ2ME_VERSION);
            return 0;
        } else if (strcmp(arg, "--help") == 0) {
            printf("EasyJ2me %s\n", EASYJ2ME_VERSION);
            printf("Usage: easy-j2me [--size WxH] [--lcd WxH] [--root JAR_DIR] [--data-dir DIR] [--save-dir DIR]\n");
            printf("                  [--lang zh|en] [--font TTF] [--swap-ab|--no-swap-ab] [--version]\n");
            printf("       easy-j2me --capture-dir DIR --scenario library|menu|display|display_adv|phone|mapping|picker|directory|about|home|game [--keys F,LRUD0-9]\n");
            return 0;
        }
    }
    app.english = lang && (strncmp(lang, "en", 2) == 0);
    app.ui.english = app.english;

    if (capture && !getenv("SDL_VIDEODRIVER")) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (capture) fresh_settings = true;

    app_initialize_paths(&app, save_dir_arg);
    if (!fresh_settings) settings_load(&app.settings, app.settings_path);
    if (!fresh_settings) profile_load(&app);
    if (lcd_override_w > 0 && lcd_override_h > 0) {
        for (int i = 0; i < SCREEN_SIZE_CHOICE_COUNT; ++i) {
            if (settings_screen_width(i) == lcd_override_w && settings_screen_height(i) == lcd_override_h) {
                app.settings.screen_size = i;
                break;
            }
        }
    }
    app.lcd_width = settings_screen_width(app.settings.screen_size);
    app.lcd_height = settings_screen_height(app.settings.screen_size);
    app.frame_width = app.lcd_width;
    app.frame_height = app.lcd_height;
    app.hd_scale = 1;
    if (!app_ensure_frame_buffer(&app, HOST_LCD_MAX_WIDTH, HOST_LCD_MAX_HEIGHT)) {
        fprintf(stderr, "EasyJ2me: cannot allocate the frame buffer.\n");
        return 1;
    }
    app_check_runtime(&app);
    app.frame_cap = settings_frame_cap(app.settings.frame_rate);
    app_load_favorites(&app);
    app_load_history(&app);
    if (app.forced_root[0]) {
        char resolved[4096];
        if (easy_realpath(resolved, sizeof(resolved), app.forced_root)) snprintf(app.forced_root, sizeof(app.forced_root), "%s", resolved);
    }

    int window_width = 1024;
    int window_height = 768;
    bool device = getenv("GIZLET_APP_DIR") != NULL && !strstr(app.app_dir, "apptree") && !strstr(app.app_dir, "easyj2me-");
    if (device) { window_width = 640; window_height = 480; }
    {
        const char *size = getenv("EASYJ2ME_WINDOW");
        if (size && parse_size(size, &window_width, &window_height)) { }
    }
    if (requested_width > 0) { window_width = requested_width; window_height = requested_height; }
    if (capture && requested_width <= 0) { window_width = 1024; window_height = 768; }
    app.window_width = window_width;
    app.window_height = window_height;

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetHintWithPriority(SDL_HINT_MOUSE_TOUCH_EVENTS, "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_TOUCH_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_MOUSE_AUTO_CAPTURE, "0", SDL_HINT_OVERRIDE);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    Uint32 window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN;
    if (device && !capture) window_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    app.window = SDL_CreateWindow("EasyJ2me", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  window_width, window_height, window_flags);
    if (!app.window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetEventFilter(block_mouse_events, NULL);
    SDL_ShowCursor(SDL_DISABLE);
    SDL_SetRelativeMouseMode(SDL_FALSE);
    SDL_CaptureMouse(SDL_FALSE);
    SDL_GetWindowSize(app.window, &app.window_width, &app.window_height);
    if (capture) {
        app.window_width = window_width;
        app.window_height = window_height;
    }
    app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_ACCELERATED | (capture ? 0 : SDL_RENDERER_PRESENTVSYNC));
    if (!app.renderer) app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_SOFTWARE);
    if (!app.renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(app.window);
        SDL_Quit();
        return 1;
    }
    app.lcd_texture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                                        app.frame_width, app.frame_height);
    if (!app.lcd_texture) {
        fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_UpdateTexture(app.lcd_texture, NULL, app.lcd_pixels, app.frame_width * 2);
    app.ui.renderer = app.renderer;
    app.ui.english = app.english;
    if (!ui_load_font(&app.ui, app.app_dir)) {
        fprintf(stderr, "EasyJ2me: cannot load a UI font. Keep assets/fonts/EasyJ2meSans.ttf beside the binary or set EASYJ2ME_FONT.\n");
        return 1;
    }
    if (!ui_load_app_icon(&app.ui, app.app_dir)) {
        fprintf(stderr, "EasyJ2me: icon.png was not found; using the built-in header mark.\n");
    }

    discover_programs(&app);
    app_migrate_legacy_keys(&app);
    logic_init(&app.logic, &app.settings, app.programs.count, false);
    {
        int last = find_last_program(&app);
        if (last >= 0) app.logic.program_focus = last;
    }
    app_sync_library_scroll(&app);
    app.dirty = true;

    SDL_GameControllerEventState(SDL_ENABLE);
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            app.controller = SDL_GameControllerOpen(i);
            if (app.controller) {
                SDL_Log("EasyJ2me controller: %s", SDL_GameControllerName(app.controller));
                break;
            }
        }
    }
    if (!capture) audio_open(&app);

    if (capture) {
        if (!app.capture_dir[0]) snprintf(app.capture_dir, sizeof(app.capture_dir), "capture");
        ensure_dir(app.capture_dir);
        prepare_capture_scenario(&app);
        if (app.host_wait_start && strcmp(app.scenario, "loadingmenu") != 0) {
            Uint64 deadline = SDL_GetTicks64() + 40000;
            while (app.host_wait_start && SDL_GetTicks64() < deadline) {
                app_poll_start_wait(&app);
                easy_sleep_ms(4);
            }
        }
        if (strcmp(app.scenario, "home") == 0) {
            app.logic.overlay = OVERLAY_CONFIRM_HOME;
            host_clear_all(&app);
        }
        if (strcmp(app.scenario, "game") == 0) capture_game_script(&app, capture_keys);
        if (strcmp(app.scenario, "gametime") == 0) {
            /* diagnostic: play the scripted keys, then snapshot the raw LCD
             * every ~0.5 s to see whether the game content still changes. */
            capture_game_script(&app, capture_keys);
            for (int t = 0; t < 6; ++t) {
                char fpath[MAX_PATH_LEN];
                snprintf(fpath, sizeof(fpath), "%s/gametime_%d.raw", app.capture_dir, t);
                size_t bytes = (size_t)app.frame_width * (size_t)app.frame_height * 2;
                FILE *rf = fopen(fpath, "wb");
                if (rf) { fwrite(app.lcd_pixels, 1, bytes, rf); fclose(rf); }
                capture_game_pump(&app, 30, NULL);
            }
        }
        app.dirty = true;
        render_scene(&app);
        render_scene(&app);
        const char *name = app.scenario[0] ? app.scenario : "library";
        char output[MAX_PATH_LEN];
        snprintf(output, sizeof(output), "%s/%s.bmp", app.capture_dir, name);
        bool ok = save_screenshot(&app, output);
        printf("%s %s\n", ok ? "CAPTURE" : "CAPTURE_FAILED", output);
        host_clear_all(&app);
        if (app.audio_dev) SDL_CloseAudioDevice(app.audio_dev);
        ui_shutdown(&app.ui);
        SDL_DestroyTexture(app.lcd_texture);
        if (app.shader_texture) SDL_DestroyTexture(app.shader_texture);
        free(app.shader_pixels);
        free(app.shader_tmp);
        free(app.shader_logical);
        free(app.shader_detail);
        SDL_DestroyRenderer(app.renderer);
        SDL_DestroyWindow(app.window);
        SDL_Quit();
        return ok ? 0 : 1;
    }

    if (!app.runtime_available) {
        char message[700];
        snprintf(message, sizeof(message), tr(app.english, "无法启动：%s", "Cannot start: %s"), app.runtime_error);
        app_set_toast(&app, message, 12000);
    }
    /* v0.1.8: no startup toast on a non-empty library - its dark box covered the
     * wallpaper and the footer.  v0.1.9: the hint only appears when the merged
     * library is empty. */
    if (app.runtime_available && app.programs.count == 0) {
        app_set_toast(&app, tr(app.english, "将 .jar 游戏放入 EasyJ2me 文件夹后按 A 运行", "Copy .jar games into an EasyJ2me folder, then press A"), 2000);
    }

    const Uint64 startup_present_until = SDL_GetTicks64() + 1200;
    render_scene(&app);
    app.dirty = false;

    Uint64 last_activity_ms = SDL_GetTicks64();
    while (app.running) {
        if (app.host_started && app.logic.screen == APP_SCREEN_RUNNING && app.logic.overlay == OVERLAY_NONE)
        app_dir_tick(&app);
    app_tick_maintenance(&app);
        if (app.dirty) last_activity_ms = SDL_GetTicks64();
        if (app.dirty) {
            render_scene(&app);
            app.dirty = false;
        }

        Uint32 now32 = SDL_GetTicks();
        if (app.toast[0] && SDL_TICKS_PASSED(now32, app.toast_until)) {
            app.toast[0] = '\0';
            app.dirty = true;
        }
        int wait_ms = -1;
        if (app.toast[0]) {
            Sint64 remaining = (Sint64)app.toast_until - (Sint64)now32;
            wait_ms = remaining <= 0 ? 0 : (remaining > 250 ? 250 : (int)remaining);
        }
        if (app.host_started) {
            int tick = 16;
            if (app.frame_cap > 0) {
                int interval = 1000 / app.frame_cap;
                Uint32 since = SDL_GetTicks() - app.last_present_ms;
                tick = since >= (Uint32)interval ? 0 : (interval - (int)since);
            } else if (app.logic.screen == APP_SCREEN_RUNNING && app.logic.overlay == OVERLAY_NONE) {
                /* v1.5.10: the game frame arrives through frame.seq (a file), not
                 * through an SDL event.  Sleeping the full 16 ms here after every
                 * present halved the frame rate on the handheld: SDL_RenderPresent
                 * with PRESENTVSYNC already waits for the next vblank, and on top
                 * of that wait we idled another 16 ms.  While a game is on screen
                 * poll with a 1 ms timeout instead so the next frame is picked up
                 * as soon as the Java side writes it.  The user's explicit frame
                 * rate limit (frame_cap) still applies above.
                 * v1.5.20: when nothing has arrived (frame or input) for a while
                 * the 1 ms poll is pure idle spinning, so back off: 1 ms while
                 * active, 4 ms after 80 ms idle, 16 ms after 300 ms idle.  Any
                 * new frame or event resets last_activity_ms and the fast poll. */
                Uint64 idle = SDL_GetTicks64() - last_activity_ms;
                if (idle >= 300) tick = 16;
                else if (idle >= 80) tick = 4;
                else tick = 1;
            }
            if (wait_ms < 0 || tick < wait_ms) wait_ms = tick;
        }
        const bool startup_present = SDL_GetTicks64() < startup_present_until;
        if (startup_present && (wait_ms < 0 || wait_ms > 16)) wait_ms = 16;
        /* v0.1.8: while a library direction is held the event loop must wake up
         * regularly, otherwise SDL_WaitEventTimeout(-1) sleeps until the next
         * input and app_library_repeat_tick() never gets to repeat. */
        if (app.logic.screen == APP_SCREEN_LIBRARY && app.logic.overlay == OVERLAY_NONE &&
            (app.logic.pad_down[PAD_DPAD_UP] || app.logic.pad_down[PAD_DPAD_DOWN])) {
            if (wait_ms < 0 || wait_ms > 20) wait_ms = 20;
        }
        SDL_Event event;
        int got = SDL_WaitEventTimeout(&event, wait_ms);
        if (got) {
            last_activity_ms = SDL_GetTicks64();
            app_handle_event(&app, &event);
            int drained = 1;
            while (drained < 64 && SDL_PollEvent(&event)) {
                app_handle_event(&app, &event);
                ++drained;
            }
        }
        if (app.dirty || startup_present) {
            render_scene(&app);
            app.dirty = false;
        }
    }

    host_clear_all(&app);
    if (app.audio_dev) SDL_CloseAudioDevice(app.audio_dev);
    ui_shutdown(&app.ui);
    if (app.controller) SDL_GameControllerClose(app.controller);
    if (app.lcd_texture) SDL_DestroyTexture(app.lcd_texture);
    if (app.shader_texture) SDL_DestroyTexture(app.shader_texture);
    free(app.shader_pixels);
    free(app.shader_tmp);
    free(app.shader_logical);
    free(app.shader_detail);
    if (app.renderer) SDL_DestroyRenderer(app.renderer);
    if (app.window) SDL_DestroyWindow(app.window);
    SDL_Quit();
    return 0;
}
