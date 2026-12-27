/*
 * EasyJ2me UI: the gamepad-first library, program menu, settings screens and
 * prompts modelled on EasyMrp's handheld layout.  Every frame is laid out in
 * a logical 640x480 space scaled by min(width/640, height/480), so the R36S
 * (640x480), R36MAX2 (1024x768) and resizable desktop windows share one tree.
 *
 * The drawing functions use SDL_Renderer only; program discovery, favourites
 * and sorting at the top are plain C so they can be unit tested without SDL.
 */
#include "ui.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"
#include "port.h"

#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

/* ------------------------------------------------------------------------- */
/* Program discovery and list helpers (pure C)                               */
/* ------------------------------------------------------------------------- */

void program_display_name(const char *filename, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s", filename);
    size_t n = strlen(out);
    if (n > 4 && easy_strcasecmp(out + n - 4, ".jar") == 0) out[n - 4] = '\0';
}

void format_size(long bytes, char *out, size_t out_size)
{
    if (bytes < 1024) snprintf(out, out_size, "%ld B", bytes);
    else if (bytes < 1024L * 1024L) snprintf(out, out_size, "%.1f KB", (double)bytes / 1024.0);
    else snprintf(out, out_size, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
}

static bool has_jar_extension(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && easy_strcasecmp(name + n - 4, ".jar") == 0;
}

static void join_path(char *out, size_t out_size, const char *a, const char *b)
{
    if (!b || !*b) { snprintf(out, out_size, "%s", a); return; }
    size_t n = strlen(a);
    if (n > 0 && (a[n - 1] == '/' || a[n - 1] == '\\')) snprintf(out, out_size, "%s%s", a, b);
    else snprintf(out, out_size, "%s/%s", a, b);
}

static const char *const kSkipDirs[] = { "runtimes", "mythroad", "system", "plugins", NULL };

static bool is_skipped_dir(const char *name)
{
    if (name[0] == '.' || name[0] == '$') return true;
    for (int i = 0; kSkipDirs[i]; ++i) {
        if (easy_strcasecmp(name, kSkipDirs[i]) == 0) return true;
    }
    return false;
}

#define SCAN_MAX_DEPTH 3

static void add_program(ProgramList *list, const char *root, const char *relative, const char *name, long size)
{
    if (list->count >= EASYJ2ME_MAX_PROGRAMS) return;
    /* v0.1.7: several folders are merged into one library.  A jar file name that
     * is already listed (an installed copy in j2me-data, or the same game in
     * another folder) is not added a second time. */
    char new_name[256];
    program_display_name(name, new_name, sizeof(new_name));
    for (int i = 0; i < list->count; ++i) {
        if (easy_strcasecmp(list->items[i].name, new_name) == 0) return;
    }
    Program *p = &list->items[list->count++];
    memset(p, 0, sizeof(*p));
    join_path(p->path, sizeof(p->path), root, relative);
    /* v0.1.7: the absolute path is the stable key (favourites, profiles, history). */
    snprintf(p->rel_path, sizeof(p->rel_path), "%s", p->path);
    snprintf(p->name, sizeof(p->name), "%s", new_name);
    snprintf(p->display_name, sizeof(p->display_name), "%s", new_name);
    const char *slash = strrchr(relative, '/');
    if (slash && slash > relative) {
        size_t n = (size_t)(slash - relative);
        if (n >= sizeof(p->folder)) n = sizeof(p->folder) - 1;
        memcpy(p->folder, relative, n);
        p->folder[n] = '\0';
    }
    p->size = size;
}

static void scan_dir(const char *root, const char *relative, int depth, ProgramList *list)
{
    char directory[EASYJ2ME_MAX_PATH];
    join_path(directory, sizeof(directory), root, relative);
#ifdef _WIN32
    char pattern[EASYJ2ME_MAX_PATH + 4];
    snprintf(pattern, sizeof(pattern), "%s/*", directory);
    struct _finddata_t data;
    intptr_t handle = _findfirst(pattern, &data);
    if (handle == -1) return;
    do {
        if (list->count >= EASYJ2ME_MAX_PROGRAMS) break;
        if (data.name[0] == '.') continue;
        if (data.attrib & _A_REPARSE_POINT) continue;
        char name[EASYJ2ME_MAX_PATH];
        native_to_utf8(data.name, name, sizeof(name));
        char child_rel[EASYJ2ME_MAX_PATH];
        if (relative && *relative) snprintf(child_rel, sizeof(child_rel), "%s/%s", relative, name);
        else snprintf(child_rel, sizeof(child_rel), "%s", name);
        if (data.attrib & _A_SUBDIR) {
            if (!is_skipped_dir(name) && depth < SCAN_MAX_DEPTH) scan_dir(root, child_rel, depth + 1, list);
            continue;
        }
        if (has_jar_extension(name)) add_program(list, root, child_rel, name, (long)data.size);
    } while (_findnext(handle, &data) == 0);
    _findclose(handle);
#else
    DIR *dir = opendir(directory);
    if (!dir) return;
    struct dirent *entry;
    while (list->count < EASYJ2ME_MAX_PROGRAMS && (entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char child_rel[EASYJ2ME_MAX_PATH];
        if (relative && *relative) snprintf(child_rel, sizeof(child_rel), "%s/%s", relative, entry->d_name);
        else snprintf(child_rel, sizeof(child_rel), "%s", entry->d_name);
        char child_full[EASYJ2ME_MAX_PATH];
        join_path(child_full, sizeof(child_full), root, child_rel);
        struct stat st;
        if (lstat(child_full, &st) != 0 || S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (!is_skipped_dir(entry->d_name) && depth < SCAN_MAX_DEPTH) scan_dir(root, child_rel, depth + 1, list);
            continue;
        }
        if (S_ISREG(st.st_mode) && has_jar_extension(entry->d_name)) {
            add_program(list, root, child_rel, entry->d_name, (long)st.st_size);
        }
    }
    closedir(dir);
#endif
}

void programs_scan(const char *root, ProgramList *list)
{
    memset(list, 0, sizeof(*list));
    if (!root || !*root) return;
    scan_dir(root, "", 0, list);
}

/* v0.1.7: append another root's JARs to the same merged list. */
void programs_scan_append(const char *root, ProgramList *list)
{
    if (!list || !root || !*root) return;
    scan_dir(root, "", 0, list);
}

static int compare_programs(const void *left, const void *right, int mode)
{
    const Program *a = (const Program *)left;
    const Program *b = (const Program *)right;
    const char *an = a->display_name[0] ? a->display_name : a->name;
    const char *bn = b->display_name[0] ? b->display_name : b->name;
    int by_name = easy_strcasecmp(an, bn);
    if (by_name == 0) by_name = easy_strcasecmp(a->rel_path, b->rel_path);
    switch (mode) {
        case PROGRAM_SORT_NAME_DESC: return -by_name;
        case PROGRAM_SORT_SIZE_ASC: return a->size < b->size ? -1 : (a->size > b->size ? 1 : by_name);
        case PROGRAM_SORT_SIZE_DESC: return a->size > b->size ? -1 : (a->size < b->size ? 1 : by_name);
        default: return by_name;
    }
}

static int g_sort_mode = PROGRAM_SORT_NAME_ASC;

static int qsort_cmp(const void *left, const void *right)
{
    return compare_programs(left, right, g_sort_mode);
}

void programs_sort(ProgramList *list, int mode)
{
    if (!list || list->count < 2) return;
    g_sort_mode = settings_valid_sort_mode(mode) ? mode : PROGRAM_SORT_NAME_ASC;
    qsort(list->items, (size_t)list->count, sizeof(Program), qsort_cmp);
}

static bool favorite_line_is(const char *line, size_t length, const char *relative)
{
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r' ||
                          line[length - 1] == ' ' || line[length - 1] == '\t')) --length;
    while (length > 0 && (*line == ' ' || *line == '\t')) { ++line; --length; }
    return length == strlen(relative) && strncmp(line, relative, length) == 0;
}

bool program_is_favorite(const char *favorites, const Program *program)
{
    if (!favorites || !program) return false;
    const char *p = favorites;
    while (*p) {
        const char *newline = strchr(p, '\n');
        size_t length = newline ? (size_t)(newline - p) : strlen(p);
        if (favorite_line_is(p, length, program->rel_path)) return true;
        if (!newline) break;
        p = newline + 1;
    }
    return false;
}

int program_find_relative(const ProgramList *list, const char *relative)
{
    if (!list || !relative || !*relative) return -1;
    for (int i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].rel_path, relative) == 0) return i;
    }
    return -1;
}

/* ------------------------------------------------------------------------- */
/* Colors and drawing primitives (logical 640x480 coordinate space)          */
/* ------------------------------------------------------------------------- */

static SDL_Color color_rgba(int r, int g, int b, int a)
{
    SDL_Color c = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a };
    return c;
}

typedef struct Palette {
    SDL_Color bg_top, bg_bottom, panel, panel_hi, panel_low, stroke;
    SDL_Color text, muted, faint, accent, accent_soft, mint, blue, rose, dark;
} Palette;

/* EasyMrp palette: navy gradient, amber accent, mint hints. */
static const Palette PAL = {
    { 8, 17, 31, 255 }, { 16, 32, 52, 255 },
    { 15, 27, 44, 255 }, { 27, 43, 67, 255 }, { 12, 23, 39, 255 }, { 47, 67, 95, 255 },
    { 243, 240, 231, 255 }, { 161, 178, 200, 255 }, { 103, 126, 156, 255 },
    { 255, 184, 77, 255 }, { 255, 206, 128, 255 }, { 83, 216, 179, 255 },
    { 95, 168, 255, 255 }, { 255, 118, 132, 255 }, { 10, 19, 33, 255 }
};

static SDL_Color color_alpha(SDL_Color c, int alpha)
{
    c.a = (Uint8)alpha;
    return c;
}

static SDL_Color color_lerp(SDL_Color a, SDL_Color b, float t)
{
    SDL_Color c;
    c.r = (Uint8)(a.r + (b.r - a.r) * t);
    c.g = (Uint8)(a.g + (b.g - a.g) * t);
    c.b = (Uint8)(a.b + (b.b - a.b) * t);
    c.a = (Uint8)(a.a + (b.a - a.a) * t);
    return c;
}

static void set_draw_color(J2meUi *ui, SDL_Color c)
{
    SDL_SetRenderDrawColor((SDL_Renderer *)ui->renderer, c.r, c.g, c.b, c.a);
}

static void fill_px(J2meUi *ui, int x, int y, int w, int h, SDL_Color c)
{
    if (w <= 0 || h <= 0) return;
    SDL_Rect rect = { x, y, w, h };
    set_draw_color(ui, c);
    SDL_RenderFillRect((SDL_Renderer *)ui->renderer, &rect);
}

static void ui_rect(J2meUi *ui, float x, float y, float w, float h, SDL_Color c)
{
    int ix = (int)lroundf(x * ui->scale);
    int iy = (int)lroundf(y * ui->scale);
    int iw = (int)lroundf(w * ui->scale);
    int ih = (int)lroundf(h * ui->scale);
    if (iw < 1) iw = 1;
    if (ih < 1) ih = 1;
    fill_px(ui, ix, iy, iw, ih, c);
}

static void ui_round_rect(J2meUi *ui, float x, float y, float w, float h, float radius, SDL_Color c)
{
    /* EasyJ2me uses a rectangular control language: panels, tabs, rows,
     * keycaps and indicators all have square corners.  The radius stays in
     * the call signature only so older call sites remain readable. */
    (void)radius;
    ui_rect(ui, x, y, w, h, c);
}

static void ui_round_outline(J2meUi *ui, float x, float y, float w, float h, float radius,
                             SDL_Color border, SDL_Color fill)
{
    (void)radius;
    ui_rect(ui, x, y, w, h, border);
    ui_rect(ui, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, fill);
}

/* ------------------------------------------------------------------------- */
/* Font: stb_truetype with a cached ARGB texture per text run                */
/* ------------------------------------------------------------------------- */

typedef struct TextTexture {
    char *key;
    SDL_Texture *texture;
    int width;
    int height;
    struct TextTexture *next;
} TextTexture;

typedef struct FontState {
    unsigned char *data;
    size_t size;
    stbtt_fontinfo info;
    bool ready;
} FontState;

static FontState g_font;

static unsigned int utf8_next(const char **cursor)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    unsigned int cp;
    if (p[0] < 0x80) { cp = p[0]; *cursor += 1; }
    else if ((p[0] & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); *cursor += 2; }
    else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) {
        cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); *cursor += 3;
    } else if ((p[0] & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
        cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); *cursor += 4;
    } else { cp = '?'; *cursor += 1; }
    return cp;
}

static bool load_font_file(const char *path)
{
    if (!path || !*path) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0 || size > 64L * 1024L * 1024L) { fclose(file); return false; }
    unsigned char *data = (unsigned char *)malloc((size_t)size);
    if (!data) { fclose(file); return false; }
    if (fread(data, 1, (size_t)size, file) != (size_t)size) { free(data); fclose(file); return false; }
    fclose(file);
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if (offset < 0 || !stbtt_InitFont(&g_font.info, data, offset)) { free(data); return false; }
    free(g_font.data);
    g_font.data = data;
    g_font.size = (size_t)size;
    g_font.ready = true;
    return true;
}

bool ui_load_font(J2meUi *ui, const char *app_dir)
{
    char path[EASYJ2ME_MAX_PATH];
    const char *font_dir = getenv("GIZLET_FONT_DIR");
    if (font_dir && *font_dir) {
        snprintf(path, sizeof(path), "%s/GizletSans-Regular.ttf", font_dir);
        if (load_font_file(path)) { ui->font_ready = true; return true; }
    }
    const char *override = getenv("EASYJ2ME_FONT");
    if (override && load_font_file(override)) { ui->font_ready = true; return true; }
    if (app_dir && *app_dir) {
        snprintf(path, sizeof(path), "%s/assets/fonts/EasyJ2meSans.ttf", app_dir);
        if (load_font_file(path)) { ui->font_ready = true; return true; }
        snprintf(path, sizeof(path), "%s/assets/fonts/EasyMrpSans.ttf", app_dir);
        if (load_font_file(path)) { ui->font_ready = true; return true; }
    }
    if (load_font_file("assets/fonts/EasyJ2meSans.ttf")) { ui->font_ready = true; return true; }
    const char *runtime = getenv("GIZLET_RUNTIME_1");
    if (runtime && *runtime) {
        snprintf(path, sizeof(path), "%s/share/fonts/GizletSans-Regular.ttf", runtime);
        if (load_font_file(path)) { ui->font_ready = true; return true; }
    }
    return false;
}

/* The header/about mark is the real packaged EasyJ2me icon, decoded from the
 * same PNG the Store uses.  The package keeps it at icon.png in the app root;
 * source/preview runs may find it under store/ or assets/. */
bool ui_load_app_icon(J2meUi *ui, const char *app_dir)
{
    if (!ui || !ui->renderer) return false;
    if (ui->app_icon) return true;
    const char *relative[] = {
        "icon.png", "store/icon.png", "assets/icon-user.png", NULL
    };
    for (int i = 0; relative[i]; ++i) {
        char path[EASYJ2ME_MAX_PATH];
        if (app_dir && *app_dir) snprintf(path, sizeof(path), "%s/%s", app_dir, relative[i]);
        else snprintf(path, sizeof(path), "%s", relative[i]);
        int w = 0, h = 0, channels = 0;
        unsigned char *pixels = stbi_load(path, &w, &h, &channels, 4);
        if (!pixels && app_dir && *app_dir) {
            /* Also accept launching from the repository root when app_dir is
             * an unrelated synthetic test directory. */
            pixels = stbi_load(relative[i], &w, &h, &channels, 4);
        }
        if (!pixels || w <= 0 || h <= 0) {
            if (pixels) stbi_image_free(pixels);
            continue;
        }
        SDL_Texture *texture = SDL_CreateTexture((SDL_Renderer *)ui->renderer,
                                                  SDL_PIXELFORMAT_ABGR8888,
                                                  SDL_TEXTUREACCESS_STATIC, w, h);
        if (!texture) {
            stbi_image_free(pixels);
            return false;
        }
        if (SDL_UpdateTexture(texture, NULL, pixels, w * 4) != 0) {
            stbi_image_free(pixels);
            SDL_DestroyTexture(texture);
            return false;
        }
        stbi_image_free(pixels);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
        ui->app_icon = texture;
        return true;
    }
    return false;
}

typedef struct IconTexture {
    char *path;
    SDL_Texture *texture;
    struct IconTexture *next;
} IconTexture;

/* v0.3.0: installed JAR icons are extracted by the Java host into
 * <j2me-data>/<jar stem>/easyj2me-icon.  Decode/cache one on demand.  Failed
 * loads are not cached so the icon appears immediately after installation. */
static SDL_Texture *program_icon_texture(J2meUi *ui, const UiScene *scene, const Program *p)
{
    if (!ui || !scene || !p || !scene->installed_root || !scene->installed_root[0] || !p->name[0]) return NULL;
    char path[EASYJ2ME_MAX_PATH + 32];
    snprintf(path, sizeof(path), "%s/%s/easyj2me-icon", scene->installed_root, p->name);
    for (IconTexture *entry = (IconTexture *)ui->icons; entry; entry = entry->next) {
        if (entry->path && strcmp(entry->path, path) == 0) return entry->texture;
    }
    int w = 0, h = 0, channels = 0;
    unsigned char *pixels = stbi_load(path, &w, &h, &channels, 4);
    if (!pixels || w <= 0 || h <= 0 || w > 1024 || h > 1024) {
        if (pixels) stbi_image_free(pixels);
        return NULL;
    }
    SDL_Texture *texture = SDL_CreateTexture((SDL_Renderer *)ui->renderer, SDL_PIXELFORMAT_ABGR8888,
                                              SDL_TEXTUREACCESS_STATIC, w, h);
    if (!texture) { stbi_image_free(pixels); return NULL; }
    if (SDL_UpdateTexture(texture, NULL, pixels, w * 4) != 0) {
        stbi_image_free(pixels);
        SDL_DestroyTexture(texture);
        return NULL;
    }
    stbi_image_free(pixels);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    IconTexture *entry = (IconTexture *)calloc(1, sizeof(*entry));
    if (!entry) { SDL_DestroyTexture(texture); return NULL; }
    entry->path = (char *)malloc(strlen(path) + 1);
    if (!entry->path) { free(entry); SDL_DestroyTexture(texture); return NULL; }
    strcpy(entry->path, path);
    entry->texture = texture;
    entry->next = (IconTexture *)ui->icons;
    ui->icons = entry;
    return texture;
}

static void ui_draw_icon_fit(J2meUi *ui, SDL_Texture *texture, float x, float y, float w, float h)
{
    if (!texture) return;
    int tw = 0, th = 0;
    SDL_QueryTexture(texture, NULL, NULL, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    float fit = fminf(w / (float)tw, h / (float)th);
    float dw = (float)tw * fit, dh = (float)th * fit;
    SDL_Rect dst = {
        (int)lroundf((x + (w - dw) * 0.5f) * ui->scale),
        (int)lroundf((y + (h - dh) * 0.5f) * ui->scale),
        (int)lroundf(dw * ui->scale),
        (int)lroundf(dh * ui->scale)
    };
    SDL_RenderCopy((SDL_Renderer *)ui->renderer, texture, NULL, &dst);
}


static float text_advance(int pixel_size, const char *text)
{
    if (!g_font.ready || !text || !*text) return 0.0f;
    float scale = stbtt_ScaleForPixelHeight(&g_font.info, (float)pixel_size);
    float pen = 0.0f;
    const char *p = text;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        int advance = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&g_font.info, (int)cp, &advance, &lsb);
        pen += advance * scale;
        if (*p) {
            const char *peek = p;
            unsigned int next = utf8_next(&peek);
            pen += stbtt_GetCodepointKernAdvance(&g_font.info, (int)cp, (int)next) * scale;
        }
    }
    return pen;
}

static void ui_clear_text_cache(J2meUi *ui)
{
    TextTexture *entry = (TextTexture *)ui->texts;
    while (entry) {
        TextTexture *next = entry->next;
        free(entry->key);
        if (entry->texture) SDL_DestroyTexture(entry->texture);
        free(entry);
        entry = next;
    }
    ui->texts = NULL;
    ui->text_count = 0;
}

static TextTexture *text_get(J2meUi *ui, const char *text, int pixel_size, SDL_Color color)
{
    if (!g_font.ready || !text) return NULL;
    if (pixel_size < 6) pixel_size = 6;
    if (pixel_size > 220) pixel_size = 220;
    char key[640];
    snprintf(key, sizeof(key), "%d:%u:%u:%u:%u:%s", pixel_size, color.r, color.g, color.b, color.a, text);
    for (TextTexture *entry = (TextTexture *)ui->texts; entry; entry = entry->next) {
        if (strcmp(entry->key, key) == 0) return entry;
    }
    if (ui->text_count >= 500) ui_clear_text_cache(ui);

    float scale = stbtt_ScaleForPixelHeight(&g_font.info, (float)pixel_size);
    int ascent, descent, line_gap;
    stbtt_GetFontVMetrics(&g_font.info, &ascent, &descent, &line_gap);
    (void)line_gap;
    const int pad = 2;
    int baseline = (int)ceilf(ascent * scale);
    int height = baseline + (int)ceilf(-descent * scale) + pad * 2;
    if (height < pixel_size) height = pixel_size;
    int width = (int)ceilf(text_advance(pixel_size, text)) + pad * 2 + 1;
    if (width < 2) width = 2;

    unsigned char *pixels = (unsigned char *)calloc((size_t)width * (size_t)height, 4);
    if (!pixels) return NULL;
    float pen = (float)pad;
    const char *p = text;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        int advance = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&g_font.info, (int)cp, &advance, &lsb);
        int bw = 0, bh = 0, bx = 0, by = 0;
        unsigned char *bitmap = stbtt_GetCodepointBitmap(&g_font.info, 0, scale, (int)cp, &bw, &bh, &bx, &by);
        int gx = (int)lroundf(pen) + bx;
        int gy = pad + baseline + by;
        if (bitmap) {
            for (int row = 0; row < bh; ++row) {
                int yy = gy + row;
                if (yy < 0 || yy >= height) continue;
                for (int col = 0; col < bw; ++col) {
                    int xx = gx + col;
                    if (xx < 0 || xx >= width) continue;
                    float coverage = bitmap[row * bw + col] * (color.a / 255.0f);
                    if (coverage <= 0.0f) continue;
                    int a = (int)(coverage + 0.5f);
                    unsigned char *dst = pixels + ((size_t)yy * width + xx) * 4;
                    if (a > dst[3]) {
                        dst[0] = color.r; dst[1] = color.g; dst[2] = color.b; dst[3] = (unsigned char)a;
                    }
                }
            }
            stbtt_FreeBitmap(bitmap, NULL);
        }
        pen += advance * scale;
        if (*p) {
            const char *peek = p;
            unsigned int next = utf8_next(&peek);
            pen += stbtt_GetCodepointKernAdvance(&g_font.info, (int)cp, (int)next) * scale;
        }
    }

    SDL_Texture *texture = SDL_CreateTexture((SDL_Renderer *)ui->renderer, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, width, height);
    if (!texture) { free(pixels); return NULL; }
    SDL_UpdateTexture(texture, NULL, pixels, width * 4);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    free(pixels);

    TextTexture *entry = (TextTexture *)calloc(1, sizeof(*entry));
    if (!entry) { SDL_DestroyTexture(texture); return NULL; }
    entry->key = (char *)malloc(strlen(key) + 1);
    if (!entry->key) { free(entry); SDL_DestroyTexture(texture); return NULL; }
    strcpy(entry->key, key);
    entry->texture = texture;
    entry->width = width;
    entry->height = height;
    entry->next = (TextTexture *)ui->texts;
    ui->texts = entry;
    ui->text_count++;
    return entry;
}

static float ui_text(J2meUi *ui, float x, float y, float size, SDL_Color color, const char *text)
{
    /* The layout is authored at 640x480; the renderer multiplies by ui->scale.
     * Sizes below 24 px at scale 1.0 are raised to the 24 px readability floor. */
    if (size < 14.0f) size = 14.0f;
    if (!text || !*text) return 0.0f;
    int px = (int)lroundf(size * ui->scale);
    TextTexture *entry = text_get(ui, text, px, color);
    if (!entry) return 0.0f;
    SDL_Rect dst = { (int)lroundf(x * ui->scale), (int)lroundf(y * ui->scale), entry->width, entry->height };
    SDL_RenderCopy((SDL_Renderer *)ui->renderer, entry->texture, NULL, &dst);
    return (float)entry->width / ui->scale;
}

static float ui_text_width(J2meUi *ui, float size, const char *text)
{
    if (!text || !*text || !g_font.ready) return 0.0f;
    if (size < 14.0f) size = 14.0f;
    int px = (int)lroundf(size * ui->scale);
    return (text_advance(px, text) + 5.0f) / ui->scale;
}

static float ui_text_height(J2meUi *ui, float size, const char *text)
{
    if (!text || !*text || !g_font.ready) return 0.0f;
    if (size < 14.0f) size = 14.0f;
    int px = (int)lroundf(size * ui->scale);
    TextTexture *entry = text_get(ui, text, px, color_rgba(255, 255, 255, 255));
    return entry ? (float)entry->height / ui->scale : 0.0f;
}

static float ui_text_bold(J2meUi *ui, float x, float y, float size, SDL_Color color, const char *text)
{
    float width = ui_text(ui, x, y, size, color, text);
    ui_text(ui, x + 0.7f, y, size, color, text);
    return width;
}

static void ui_text_right(J2meUi *ui, float right_x, float y, float size, SDL_Color color, const char *text)
{
    ui_text(ui, right_x - ui_text_width(ui, size, text), y, size, color, text);
}

static void ui_text_center(J2meUi *ui, float center_x, float y, float size, SDL_Color color, const char *text)
{
    ui_text(ui, center_x - ui_text_width(ui, size, text) * 0.5f, y, size, color, text);
}

static float ui_text_bold_center(J2meUi *ui, float center_x, float y, float size, SDL_Color color, const char *text)
{
    float width = ui_text_width(ui, size, text);
    ui_text_bold(ui, center_x - width * 0.5f, y, size, color, text);
    return width;
}

static void ui_text_ellipsis(J2meUi *ui, float x, float y, float size, SDL_Color color, const char *text, float max_width)
{
    if (!text) return;
    if (ui_text_width(ui, size, text) <= max_width) {
        ui_text(ui, x, y, size, color, text);
        return;
    }
    const char *ellipsis = u8_ellipsis();
    char buffer[512];
    size_t length = strlen(text);
    if (length >= sizeof(buffer)) length = sizeof(buffer) - 1;
    while (length > 0) {
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
        if (length == 0) break;
        --length;
        memcpy(buffer, text, length);
        strcpy(buffer + length, ellipsis);
        if (ui_text_width(ui, size, buffer) <= max_width) break;
    }
    if (length == 0) strcpy(buffer, ellipsis);
    ui_text(ui, x, y, size, color, buffer);
}

static float ui_wrapped(J2meUi *ui, float x, float y, float max_width, float size,
                        SDL_Color color, const char *text, float line_height, bool centered, float center_x)
{
    char line[512];
    size_t used = 0;
    float top = y;
    const char *p = text;
    while (true) {
        if (*p == '\0' || *p == '\n') {
            line[used] = '\0';
            if (used > 0) {
                if (centered) ui_text_center(ui, center_x, top, size, color, line);
                else ui_text(ui, x, top, size, color, line);
            }
            top += line_height;
            used = 0;
            if (*p == '\0') break;
            ++p;
            continue;
        }
        const char *start = p;
        unsigned int cp = utf8_next(&p);
        (void)cp;
        size_t bytes = (size_t)(p - start);
        if (used + bytes >= sizeof(line)) {
            line[used] = '\0';
            if (centered) ui_text_center(ui, center_x, top, size, color, line);
            else ui_text(ui, x, top, size, color, line);
            top += line_height;
            used = 0;
        }
        memcpy(line + used, start, bytes);
        used += bytes;
        line[used] = '\0';
        if (ui_text_width(ui, size, line) > max_width && used > bytes) {
            used -= bytes;
            line[used] = '\0';
            if (centered) ui_text_center(ui, center_x, top, size, color, line);
            else ui_text(ui, x, top, size, color, line);
            top += line_height;
            used = 0;
            memcpy(line, start, bytes);
            used = bytes;
            line[used] = '\0';
        }
    }
    return top;
}

/* ------------------------------------------------------------------------- */
/* UI pieces                                                                 */
/* ------------------------------------------------------------------------- */

static void ui_begin_frame(J2meUi *ui, int width, int height)
{
    ui->width = width;
    ui->height = height;
    float sx = width / 640.0f;
    float sy = height / 480.0f;
    ui->scale = fminf(sx, sy);
    if (ui->scale < 0.25f) ui->scale = 0.25f;
    ui->vw = width / ui->scale;
    ui->vh = height / ui->scale;
}

static float content_left(const J2meUi *ui)
{
    return fmaxf(24.0f, (ui->vw - 640.0f) * 0.5f + 24.0f);
}

static float content_right(const J2meUi *ui)
{
    return ui->vw - content_left(ui);
}

static const char *text_zh_or_en(bool english, const char *zh, const char *en)
{
    return english ? en : zh;
}

static void render_background_draw(J2meUi *ui)
{
    SDL_SetRenderDrawBlendMode((SDL_Renderer *)ui->renderer, SDL_BLENDMODE_BLEND);
    int bands = 32;
    for (int i = 0; i < bands; ++i) {
        float t = (float)i / (float)(bands - 1);
        SDL_Color c = color_lerp(PAL.bg_top, PAL.bg_bottom, t);
        SDL_Rect row = { 0, (int)((long long)ui->height * i / bands), ui->width,
                         (int)((long long)ui->height * (i + 1) / bands) - (int)((long long)ui->height * i / bands) + 1 };
        set_draw_color(ui, c);
        SDL_RenderFillRect((SDL_Renderer *)ui->renderer, &row);
    }
    for (float dy = 18.0f; dy < ui->vh; dy += 26.0f) {
        for (float dx = 18.0f; dx < ui->vw; dx += 26.0f) {
            ui_rect(ui, dx, dy, 1.6f, 1.6f, color_rgba(132, 164, 204, 17));
        }
    }
}

/* v1.5.19: the background (32 gradient bands + 3 row-by-row circles + a dot
 * grid = roughly 1500-2100 SDL_RenderFillRect calls) used to be redrawn on
 * every presented game frame.  Render it ONCE into a target texture of the
 * window size and just SDL_RenderCopy it afterwards.  If the renderer cannot
 * do render targets (very old / strange drivers) fall back to drawing it
 * directly as before. */
static void render_background(J2meUi *ui)
{
    SDL_Renderer *r = (SDL_Renderer *)ui->renderer;
    if (!r || ui->width <= 0 || ui->height <= 0) {
        render_background_draw(ui);
        return;
    }
    if (ui->bg_cache && (ui->bg_cache_width != ui->width || ui->bg_cache_height != ui->height)) {
        SDL_DestroyTexture((SDL_Texture *)ui->bg_cache);
        ui->bg_cache = NULL;
    }
    if (!ui->bg_cache) {
        SDL_Texture *tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                                             ui->width, ui->height);
        if (tex) {
            SDL_Texture *prev = SDL_GetRenderTarget(r);
            if (SDL_SetRenderTarget(r, tex) == 0) {
                SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
                SDL_RenderClear(r);
                render_background_draw(ui);
                SDL_SetRenderTarget(r, prev);
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
                ui->bg_cache = tex;
                ui->bg_cache_width = ui->width;
                ui->bg_cache_height = ui->height;
            } else {
                SDL_DestroyTexture(tex);
                SDL_SetRenderTarget(r, prev);
            }
        }
    }
    if (ui->bg_cache) {
        SDL_SetTextureBlendMode((SDL_Texture *)ui->bg_cache, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(r, (SDL_Texture *)ui->bg_cache, NULL, NULL);
        return;
    }
    render_background_draw(ui);
}

/* The EasyJ2me mark, a vector echo of the hand-made Store icon: an orange
 * tile with the dark navy coffee-cup glyph (steam, cup, handle, saucer)
 * drawn directly on it.  No phone shape, no "Java" word. */
static void draw_logo(J2meUi *ui, float x, float y, float size)
{
    if (ui->app_icon) {
        float s = ui->scale;
        SDL_Rect dst = {
            (int)lroundf(x * s), (int)lroundf(y * s),
            (int)lroundf(size * s), (int)lroundf(size * s)
        };
        SDL_RenderCopy((SDL_Renderer *)ui->renderer, (SDL_Texture *)ui->app_icon, NULL, &dst);
        return;
    }
    float s = size;
    SDL_Color navy = color_rgba(10, 36, 70, 255);
    ui_round_rect(ui, x, y, s, s, s * 0.2f, color_rgba(243, 150, 50, 255));
    /* lighter orange top-left glow (matches the gradient of the icon tile) */
    ui_round_rect(ui, x, y, s * 0.72f, s * 0.42f, s * 0.18f, color_rgba(255, 197, 100, 120));
    /* steam: two wisps */
    ui_round_rect(ui, x + s * 0.43f, y + s * 0.20f, s * 0.055f, s * 0.17f, s * 0.028f, navy);
    ui_round_rect(ui, x + s * 0.515f, y + s * 0.24f, s * 0.045f, s * 0.13f, s * 0.023f, navy);
    /* rim, cup body (U shape), handle ring and saucer */
    ui_round_rect(ui, x + s * 0.31f, y + s * 0.40f, s * 0.39f, s * 0.045f, s * 0.022f, navy);
    ui_round_rect(ui, x + s * 0.35f, y + s * 0.43f, s * 0.30f, s * 0.19f, s * 0.09f, navy);
    ui_round_rect(ui, x + s * 0.385f, y + s * 0.425f, s * 0.23f, s * 0.115f, s * 0.05f, color_rgba(243, 150, 50, 255));
    ui_round_rect(ui, x + s * 0.63f, y + s * 0.43f, s * 0.12f, s * 0.13f, s * 0.06f, navy);
    ui_round_rect(ui, x + s * 0.655f, y + s * 0.46f, s * 0.07f, s * 0.07f, s * 0.035f, color_rgba(243, 150, 50, 255));
    ui_round_rect(ui, x + s * 0.29f, y + s * 0.645f, s * 0.43f, s * 0.045f, s * 0.022f, navy);
    ui_round_rect(ui, x + s * 0.35f, y + s * 0.70f, s * 0.30f, s * 0.03f, s * 0.015f, navy);
}

static void draw_keycap(J2meUi *ui, float x, float y, const char *key, float size, bool strong)
{
    if (size < 14.0f) size = 14.0f;
    SDL_Color bg = strong ? PAL.accent : color_rgba(32, 50, 76, 255);
    SDL_Color fg = strong ? PAL.dark : color_rgba(255, 223, 170, 255);
    float tw = ui_text_width(ui, size, key);
    float w = tw + 14.0f;
    float h = size + 8.0f;
    ui_round_rect(ui, x, y, w, h, 5.0f, bg);
    ui_text(ui, x + 7.0f, y + 2.2f, size, fg, key);
}

typedef struct Hint {
    const char *key;
    const char *label;
} Hint;

static float hints_width(J2meUi *ui, const Hint *hints, int count, float size)
{
    float width = 0.0f;
    for (int i = 0; i < count; ++i) {
        width += ui_text_width(ui, size, hints[i].key) + 14.0f + 6.0f;
        width += ui_text_width(ui, size + 1.0f, hints[i].label);
        if (i + 1 < count) width += 18.0f;
    }
    return width;
}

static void draw_hints(J2meUi *ui, float x, float y, const Hint *hints, int count, float size)
{
    if (size < 14.0f) size = 14.0f;
    for (int i = 0; i < count; ++i) {
        float tw = ui_text_width(ui, size, hints[i].key);
        ui_round_rect(ui, x, y, tw + 14.0f, size + 8.0f, 5.0f, color_rgba(35, 54, 82, 255));
        ui_text(ui, x + 7.0f, y + 2.2f, size, color_rgba(255, 223, 170, 255), hints[i].key);
        x += tw + 14.0f + 6.0f;
        ui_text(ui, x, y + 3.0f, size + 1.0f, color_rgba(196, 212, 232, 255), hints[i].label);
        x += ui_text_width(ui, size + 1.0f, hints[i].label) + 18.0f;
    }
}

static void draw_hints_centered(J2meUi *ui, float center_x, float y, const Hint *hints, int count, float size)
{
    float width = hints_width(ui, hints, count, size);
    draw_hints(ui, center_x - width * 0.5f, y, hints, count, size);
}

static void draw_header(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    float left = content_left(ui);
    float right = content_right(ui);
    float logo = 50.0f, logo_y = 6.0f;
    draw_logo(ui, left, logo_y, logo);
    float title_h = ui_text_height(ui, FONT_HEADER, "EasyJ2me");
    float title_y = logo_y + (logo - title_h) * 0.5f;
    ui_text_bold(ui, left + logo + 14.0f, title_y, FONT_HEADER, PAL.text, "EasyJ2me");
    /* v0.1.7: the subtitle was removed - the handheld tabs (all / favourites /
     * history) live in the space under the title instead. */
    char badge[40];
    snprintf(badge, sizeof(badge), "v%s", scene->version ? scene->version : "1.0.0");
    float bw = ui_text_width(ui, FONT_CAPTION, badge) + 22.0f;
    ui_round_outline(ui, right - bw, 18.0f, bw, 36.0f, 18.0f, color_rgba(66, 88, 120, 255),
                     color_rgba(20, 35, 55, 235));
    ui_text_center(ui, right - bw * 0.5f, 22.0f, FONT_CAPTION, PAL.accent_soft, badge);
    ui_rect(ui, left, 62.0f, right - left, 1.0f, color_rgba(66, 93, 128, 80));
}

static void draw_cartridge(J2meUi *ui, float cx, float y, float scale, bool english)
{
    float w = 72.0f * scale, h = 88.0f * scale;
    float x = cx - w * 0.5f;
    ui_round_rect(ui, x + 5.0f, y + 7.0f, w, h, 12.0f * scale, color_rgba(0, 0, 0, 70));
    ui_round_rect(ui, x, y, w, h, 12.0f * scale, color_rgba(37, 62, 96, 255));
    ui_round_rect(ui, x + 3.0f * scale, y + 3.0f * scale, w - 6.0f * scale, h - 6.0f * scale,
                  (9.0f * scale), color_rgba(29, 51, 82, 255));
    ui_round_rect(ui, x + 9.0f * scale, y + 22.0f * scale, w - 18.0f * scale, 31.0f * scale,
                  4.0f * scale, color_rgba(255, 184, 77, 255));
    ui_round_rect(ui, x + 19.0f * scale, y + 64.0f * scale, w - 38.0f * scale, 4.0f * scale,
                  2.0f * scale, color_rgba(111, 148, 191, 255));
    ui_round_rect(ui, x + 24.0f * scale, y + 74.0f * scale, 8.0f * scale, 4.0f * scale,
                  1.5f * scale, PAL.mint);
    ui_round_rect(ui, x + 36.0f * scale, y + 74.0f * scale, 8.0f * scale, 4.0f * scale,
                  1.5f * scale, color_rgba(111, 148, 191, 255));
    (void)english;
}

static void draw_game_screen(J2meUi *ui, const UiScene *scene)
{
    /* v0.1.10: the black rectangle that used to be painted behind the emulated
     * LCD (a vertical dark band around a portrait game screen) is gone - the
     * full app wallpaper now shows around the game. */
    if (scene->lcd_texture) {
        SDL_Rect dst = {
            (int)lroundf(scene->lcd_dst_x * ui->scale),
            (int)lroundf(scene->lcd_dst_y * ui->scale),
            (int)lroundf(scene->lcd_dst_w * ui->scale),
            (int)lroundf(scene->lcd_dst_h * ui->scale)
        };
        SDL_Point center = {
            (int)lroundf((scene->lcd_center_x - scene->lcd_dst_x) * ui->scale),
            (int)lroundf((scene->lcd_center_y - scene->lcd_dst_y) * ui->scale)
        };
        SDL_SetTextureBlendMode((SDL_Texture *)scene->lcd_texture, SDL_BLENDMODE_NONE);
        SDL_RenderCopyEx((SDL_Renderer *)ui->renderer, (SDL_Texture *)scene->lcd_texture, NULL, &dst,
                         (double)scene->lcd_angle, &center, SDL_FLIP_NONE);
    }
}

static void render_library(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    render_background(ui);
    draw_header(ui, scene);

    float left = content_left(ui), right = content_right(ui);
    float cw = right - left;
    float footer_y = ui->vh - 44.0f;
    float tabs_y = 70.0f;
    /* Leave a visible channel between square rows; the old rounded outlines
     * needed less breathing room and looked cramped once corners were square. */
    float list_y = 116.0f;
    float list_bottom = footer_y - 5.0f;
    int tab = logic ? logic->library_tab : LIBRARY_TAB_ALL;
    if (tab < 0 || tab >= LIBRARY_TAB_COUNT) tab = LIBRARY_TAB_ALL;

    /* v0.1.7: handheld tabs  [L2] 全部 收藏 历史 [R2]  (L2/R2 switch them) */
    {
        const char *names_zh[] = { "全部", "收藏", "历史" };
        const char *names_en[] = { "All", "Favorites", "History" };
        draw_keycap(ui, left, tabs_y + 4.0f, "L2", FONT_CAPTION, false);
        float rw_cap = ui_text_width(ui, FONT_CAPTION, "R2") + 14.0f;
        draw_keycap(ui, right - rw_cap, tabs_y + 4.0f, "R2", FONT_CAPTION, false);
        float tab_left = left + 50.0f;
        float tab_right = right - 50.0f;
        float tab_w = (tab_right - tab_left) / (float)LIBRARY_TAB_COUNT;
        for (int i = 0; i < LIBRARY_TAB_COUNT; ++i) {
            bool active = i == tab;
            float tx = tab_left + tab_w * (float)i;
            if (active) {
                ui_round_rect(ui, tx + 3.0f, tabs_y, tab_w - 6.0f, 40.0f, 12.0f,
                              color_rgba(52, 45, 38, 250));
                ui_round_rect(ui, tx + 12.0f, tabs_y + 36.0f, tab_w - 24.0f, 3.0f, 1.5f, PAL.accent);
            }
            ui_text_bold_center(ui, tx + tab_w * 0.5f, tabs_y + 4.0f, FONT_BODY,
                                active ? PAL.accent_soft : PAL.muted, en ? names_en[i] : names_zh[i]);
        }
    }

    int total = programs ? programs->count : 0;
    if (total == 0) {
        ui_round_outline(ui, left, list_y, cw, list_bottom - list_y, 18.0f,
                         color_rgba(48, 72, 103, 255), color_rgba(12, 24, 41, 225));
        float cx = ui->vw * 0.5f;
        draw_cartridge(ui, cx, list_y + 14.0f, 0.85f, en);
        const char *title;
        char guide[EASYJ2ME_MAX_PATH + 300];
        if (tab == LIBRARY_TAB_FAVORITES) {
            title = text_zh_or_en(en, "还没有收藏的游戏", "No favourites yet");
            snprintf(guide, sizeof(guide), "%s", en
                     ? "Press Y on a game and choose Add favourite; it will then be listed here."
                     : "在游戏上按 Y 打开游戏菜单，选择「添加收藏」后就会出现在这里。");
        } else if (tab == LIBRARY_TAB_HISTORY) {
            title = text_zh_or_en(en, "还没有游玩记录", "No play history yet");
            snprintf(guide, sizeof(guide), "%s", en
                     ? "Games you have run are listed here, most recent first."
                     : "运行过的游戏会按最近游玩的顺序列在这里。");
        } else {
            title = text_zh_or_en(en, "还没有可运行的 Java 游戏", "No J2ME games yet");
            snprintf(guide, sizeof(guide), "%s", en
                     ? "Copy .jar games into /home/EasyJ2me, /media/tf1/EasyJ2me or /media/tf2/EasyJ2me, then come back here to run them."
                     : "将 .jar 游戏放入 /home/EasyJ2me、/media/tf1/EasyJ2me 或 /media/tf2/EasyJ2me，返回这里即可运行。");
        }
        ui_text_bold_center(ui, cx, list_y + 102.0f, FONT_TITLE, PAL.text, title);
        ui_wrapped(ui, 0.0f, list_y + 148.0f, cw - 44.0f, FONT_CAPTION, PAL.muted, guide, 31.0f, true, cx);
    } else {
        float gap = 6.0f, row_h = 58.0f;
        int visible = (int)floorf((list_bottom - list_y + gap) / (row_h + gap));
        if (visible < 1) visible = 1;
        int draw_rows = visible < total ? visible : total;
        int focus = logic ? logic->program_focus : 0;
        int first = scene ? scene->library_first : 0;
        if (first < 0) first = 0;
        if (first > total - draw_rows) first = total - draw_rows;
        if (first < 0) first = 0;
        float row_w = cw - 16.0f;

        for (int row = 0; row < draw_rows; ++row) {
            int index = first + row;
            const Program *p = &programs->items[index];
            float y = list_y + row * (row_h + gap);
            bool selected = index == focus;
            SDL_Color bg = selected ? color_rgba(32, 48, 70, 250) : color_rgba(16, 30, 49, 230);
            SDL_Color border = selected ? color_rgba(255, 184, 77, 205) : color_rgba(46, 69, 99, 220);
            ui_round_outline(ui, left, y, row_w, row_h, 13.0f, border, bg);
            if (selected) ui_round_rect(ui, left + 1.0f, y + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);

            /* v0.1.7: sequence number on the left side of each row. */
            char seq[24];
            snprintf(seq, sizeof(seq), "%03d", index + 1);
            ui_text(ui, left + 8.0f, y + 15.0f, 21.0f, selected ? PAL.accent_soft : PAL.faint, seq);

            /* v0.3.0: an opened/installed JAR shows the icon embedded in its
             * MIDlet manifest.  Games not opened yet keep the generic tile. */
            float tile_x = left + 46.0f;
            SDL_Texture *jar_icon = program_icon_texture(ui, scene, p);
            if (jar_icon) {
                ui_draw_icon_fit(ui, jar_icon, tile_x, y + 11.0f, 36.0f, 36.0f);
            } else {
                ui_round_rect(ui, tile_x, y + 11.0f, 36.0f, 36.0f, 9.0f,
                              selected ? color_rgba(255, 184, 77, 255) : color_rgba(37, 61, 93, 255));
                ui_round_rect(ui, tile_x + 6.0f, y + 15.0f, 24.0f, 12.0f, 3.0f,
                              selected ? color_rgba(18, 37, 61, 255) : color_rgba(255, 224, 153, 255));
                for (int dot = 0; dot < 3; ++dot)
                    ui_rect(ui, tile_x + 9.0f + dot * 7.0f, y + 33.0f, 4.0f, 4.0f,
                            selected ? color_rgba(18, 37, 61, 255) : color_rgba(111, 148, 191, 255));
            }

            float text_x = tile_x + 42.0f;
            float text_w = row_w - (text_x - left) - 92.0f;
            const char *label = p->display_name[0] ? p->display_name : p->name;
            char shown_name[320];
            if (program_is_favorite(scene->favorites, p)) {
                snprintf(shown_name, sizeof(shown_name), "%s  %s",
                         text_zh_or_en(en, "[收藏]", "[Favorite]"), label);
            } else {
                snprintf(shown_name, sizeof(shown_name), "%s", label);
            }
            ui_text_ellipsis(ui, text_x, y + 1.0f, FONT_BODY, PAL.text, shown_name, text_w);
            char meta[512], size_text[48];
            format_size(p->size, size_text, sizeof(size_text));
            if (p->folder[0]) snprintf(meta, sizeof(meta), "%s  ·  %s", p->folder, size_text);
            else snprintf(meta, sizeof(meta), "%s  ·  %s",
                          text_zh_or_en(en, "J2ME 游戏目录", "J2ME games"), size_text);
            ui_text_ellipsis(ui, text_x, y + 29.0f, FONT_CAPTION, PAL.muted, meta, text_w);
            if (selected) {
                const char *run = text_zh_or_en(en, "运行", "Run");
                float run_w = ui_text_width(ui, FONT_CAPTION, run);
                float key_w = ui_text_width(ui, FONT_CAPTION, "A") + 14.0f;
                float row_right = left + row_w;
                draw_keycap(ui, row_right - 12.0f - run_w - 8.0f - key_w, y + 12.0f, "A", FONT_CAPTION, true);
                ui_text(ui, row_right - 12.0f - run_w, y + 15.0f, FONT_CAPTION, PAL.accent_soft, run);
            }
        }

        /* v0.1.7: scrollbar on the right side of the list. */
        float track_x = right - 5.0f;
        float track_y = list_y;
        float track_h = draw_rows * (row_h + gap) - gap;
        ui_round_rect(ui, track_x, track_y, 4.0f, track_h, 2.0f, color_rgba(35, 54, 82, 220));
        if (total > draw_rows) {
            float thumb_h = fmaxf(22.0f, track_h * (float)draw_rows / (float)total);
            float thumb_y = track_y + (track_h - thumb_h) * (float)first / (float)(total - draw_rows);
            ui_round_rect(ui, track_x, thumb_y, 4.0f, thumb_h, 2.0f, PAL.accent);
        }
    }

    ui_rect(ui, left, footer_y, cw, 1.0f, color_rgba(66, 93, 128, 80));
    /* v0.1.7: one single hint line, shrunk as needed to fit the handheld width. */
    /* v0.2.4: X is contextual per tab: refresh all / unfavourite / clear history. */
    const char *x_hint;
    if (tab == LIBRARY_TAB_FAVORITES)
        x_hint = text_zh_or_en(en, "取消收藏", "Unfavorite");
    else if (tab == LIBRARY_TAB_HISTORY)
        x_hint = text_zh_or_en(en, "清除历史", "Clear history");
    else
        x_hint = text_zh_or_en(en, "刷新", "Refresh");
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "运行", "Run") },
        { "X", x_hint },
        { "Y", text_zh_or_en(en, "游戏菜单", "Game menu") },
        { "SELECT", text_zh_or_en(en, "菜单", "Menu") },
    };
    float hs = FONT_CAPTION;
    while (hs > 14.0f && hints_width(ui, hints, 5, hs) > cw) hs -= 0.5f;
    draw_hints_centered(ui, left + cw * 0.5f, footer_y + 3.0f, hints, 5, hs);
}

/* ------------------------------------------------------------------------- */
/* Menu overlays                                                             */
/* ------------------------------------------------------------------------- */

static void overlay_panel(J2meUi *ui, float x, float y, float w, float h, float radius)
{
    ui_round_rect(ui, x + 3.0f, y + 7.0f, w, h, radius, color_rgba(0, 0, 0, 105));
    ui_round_outline(ui, x, y, w, h, radius, color_rgba(73, 100, 137, 255),
                     color_rgba(14, 27, 45, 253));
}

static void overlay_tag(J2meUi *ui, float x, float y, const char *text)
{
    float w = ui_text_width(ui, FONT_CAPTION, text) + 20.0f;
    ui_round_rect(ui, x, y, w, 34.0f, 8.0f, color_rgba(255, 184, 77, 24));
    ui_text(ui, x + 10.0f, y + 3.0f, FONT_CAPTION, PAL.accent_soft, text);
}

static void overlay_tag_right(J2meUi *ui, float right_x, float y, const char *text)
{
    overlay_tag(ui, right_x - ui_text_width(ui, FONT_CAPTION, text) - 20.0f, y, text);
}

static void render_overlay_root(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 24.0f, y + 18.0f, 34.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 24.0f, y + 28.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "程序菜单", "Program menu"));
    ui_text_right(ui, x + w - 24.0f, y + 36.0f, FONT_CAPTION, PAL.faint, "MENU");

    /* v0.1.7: 5 rows - the install-location picker row was removed because every
     * start scans /home/EasyJ2me, /media/tf1/EasyJ2me and /media/tf2/EasyJ2me. */
    const char *labels_en[] = { "Display settings", "Key mapping", "Phone & sound", "About", "Exit" };
    const char *labels_zh[] = { "显示设置", "按键映射", "机型与声音", "关于", "退出" };
    const char *subs_en[] = { "Position, scale, rotate, rate, speed, HD, filter", "What each pad input sends to the game",
                              "Phone key layout, volume and frame rate",
                              "Version, runtime and credits", "Leave the running game" };
    const char *subs_zh[] = { "位置 · 缩放 · 方向 · 帧率 · 速度 · 高清 · 滤镜", "设置实体按键发送给游戏的按键",
                              "手机键位、音量与帧率", "版本、运行时与致谢", "停止当前游戏或退出模拟器" };
    const char *nums[] = { "01", "02", "03", "04", "05" };
    float rows_y = y + 80.0f, row_h = 48.0f, gap = 8.0f;
    for (int i = 0; i < LOGIC_ROOT_ITEMS; ++i) {
        float ry = rows_y + i * (row_h + gap);
        bool selected = logic->root_focus == i;
        bool available = true;
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 250) : color_rgba(19, 34, 54, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 18.0f, ry, w - 36.0f, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 18.0f, ry + 11.0f, 4.0f, row_h - 22.0f, 2.0f, PAL.accent);
        ui_text(ui, x + 32.0f, ry + 10.0f, FONT_CAPTION, selected ? PAL.accent : PAL.faint, nums[i]);
        ui_text_bold(ui, x + 72.0f, ry + 8.0f, FONT_BODY, available ? PAL.text : PAL.faint,
                     en ? labels_en[i] : labels_zh[i]);
        ui_text_right(ui, x + w - 30.0f, ry + 8.0f, FONT_TITLE, selected && available ? PAL.accent : PAL.faint, ">");
    }
    const char *sub = en ? subs_en[logic->root_focus] : subs_zh[logic->root_focus];
    ui_text_ellipsis(ui, x + 26.0f, y + h - 66.0f, FONT_CAPTION, PAL.muted, sub, w - 52.0f);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static const char *display_field_description(int field, bool en)
{
    if (field == 0) return en ? "Vertical placement of the phone screen" : "手机画面在屏幕上的垂直位置";
    if (field == 1) return en ? "Fit keeps aspect; integers never overflow" : "自适应保持比例；整数缩放不超出屏幕";
    if (field == 2) return en ? "Emulated phone screen size (next launch)" : "模拟手机屏幕分辨率（下次启动游戏生效）";
    if (field == 3) return en ? "Rotate the original phone picture" : "旋转原始手机画面";
    if (field == 4) return en ? "Cap frame rate; Auto follows the game" : "限制画面帧率；自动则跟随游戏";
    if (field == 5) return en ? "Virtual game clock; 2x/3x/4x runs the game faster" : "虚拟时钟倍速；2x/3x/4x 让游戏运行更快";
    if (field == 6) return en ? "Supersampled text; 2x best, 4x slow"
                              : "超采样；推荐 2x，4x 较慢（重启生效）";
    return en ? "Anti-aliased smoothing; finer, clearer art"
              : "抗锯齿平滑，画面更细腻清晰";
}

static void draw_scrollbar(J2meUi *ui, float x, float y, float height, int first, int visible, int count);

static void render_overlay_display(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const Settings *settings = scene->settings;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "显示设置", "Display settings"));
    overlay_tag_right(ui, x + w - 22.0f, y + 28.0f, "DISPLAY");

    float rx = x + 20.0f, rw = w - 40.0f;
    float rows_y = y + 78.0f, row_h = 56.0f, gap = 5.0f;
    const int visible = 5;
    int first = logic_display_visible_first(logic, visible);
    static const char *field_en[] = { "Position", "Mode", "Screen size", "Orientation", "Frame rate",
                                      "Game speed", "HD render", "Picture filter" };
    static const char *field_zh[] = { "显示位置", "显示方式", "屏幕尺寸", "显示方向", "帧率",
                                      "游戏速度", "高清渲染", "画面滤镜" };
    for (int row = 0; row < visible; ++row) {
        int field = first + row;
        if (field >= DISPLAY_FIELD_COUNT) break;
        float ry = rows_y + row * (row_h + gap);
        bool selected = logic->display_focus == field;
        SDL_Color bg = selected ? color_rgba(47, 43, 40, 250) : color_rgba(18, 33, 53, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(44, 67, 97, 220);
        ui_round_outline(ui, rx, ry, rw, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, rx, ry + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);
        const char *value = field == 0 ? settings_position_label(settings->position, en) :
                            field == 1 ? settings_mode_label(settings->mode, en) :
                            field == 2 ? settings_screen_size_label(settings->screen_size) :
                            field == 3 ? settings_orientation_label(settings->orientation, en) :
                            field == 4 ? settings_frame_rate_label(settings->frame_rate, en) :
                            field == 5 ? settings_speed_label(settings->speed, en) :
                            field == 6 ? settings_hd_label(settings->hd, en) :
                                         settings_lcd_filter_label(settings->lcd_filter, en);
        float vw = ui_text_width(ui, FONT_BODY, value);
        float group_x = rx + rw - 16.0f - (vw + 46.0f);
        ui_text_bold(ui, rx + 16.0f, ry + 1.0f, FONT_BODY, PAL.text, en ? field_en[field] : field_zh[field]);
        ui_text_ellipsis(ui, rx + 16.0f, ry + 27.0f, FONT_CAPTION, selected ? PAL.muted : PAL.faint,
                         display_field_description(field, en), group_x - rx - 24.0f);
        ui_text(ui, group_x, ry + 4.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, "<");
        ui_text(ui, group_x + 20.0f, ry + 9.0f, FONT_BODY, selected ? PAL.accent_soft : PAL.muted, value);
        ui_text_right(ui, rx + rw - 16.0f, ry + 4.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, ">");
    }
    draw_scrollbar(ui, rx + rw - 10.0f, rows_y + 2.0f, visible * (row_h + gap) - gap - 4.0f,
                   first, visible, DISPLAY_FIELD_COUNT);

    int sw = scene->lcd_scale_w > 0 ? scene->lcd_scale_w : ui->width;
    int sh = scene->lcd_scale_h > 0 ? scene->lcd_scale_h : ui->height;
    LcdViewport view = layout_viewport(sw, sh, scene->lcd_width > 0 ? scene->lcd_width : 240,
                                       scene->lcd_height > 0 ? scene->lcd_height : 320, settings);
    char summary[256];
    if (view.requested_integer > 0 && view.clipped_integer) {
        snprintf(summary, sizeof(summary),
                 en ? "Requested %d×; %d× is the largest fit. Output %d × %d."
                    : "所选 %d× 超出屏幕，当前按 %d× 显示；输出 %d × %d。",
                 view.requested_integer, view.actual_integer, view.rotated_width, view.rotated_height);
    } else {
        snprintf(summary, sizeof(summary),
                 en ? "Current output: %d × %d · %s" : "当前输出：%d × %d · %s",
                 view.rotated_width, view.rotated_height, settings_mode_label(settings->mode, en));
    }
    ui_text_ellipsis(ui, x + 24.0f, y + h - 74.0f, FONT_CAPTION, PAL.mint, summary, w - 48.0f);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "左右 / A", text_zh_or_en(en, "更改", "Change") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void render_overlay_phone(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const Settings *settings = scene->settings;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(380.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "机型与声音", "Phone & sound"));
    overlay_tag_right(ui, x + w - 22.0f, y + 28.0f, "DEVICE");
    ui_text(ui, x + 24.0f, y + 62.0f, FONT_CAPTION, PAL.muted,
            text_zh_or_en(en, "选择模拟的手机键位与声音", "Choose the emulated phone layout and sound"));

    float rx = x + 20.0f, rw = w - 40.0f, rows_y = y + 92.0f, row_h = 86.0f, gap = 10.0f;
    /* v1.5.21: the duplicate frame-rate row was removed - the frame cap is
     * edited in 显示设置 (display settings) only. */
    for (int i = 0; i < 2; ++i) {
        float ry = rows_y + i * (row_h + gap);
        bool selected = logic->phone_focus == i;
        SDL_Color bg = selected ? color_rgba(47, 43, 40, 250) : color_rgba(18, 33, 53, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(44, 67, 97, 220);
        ui_round_outline(ui, rx, ry, rw, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, rx, ry + 13.0f, 4.0f, row_h - 26.0f, 2.0f, PAL.accent);
        static const char *labels_en[] = { "Phone model", "Volume" };
        static const char *labels_zh[] = { "手机机型", "音量" };
        static const char *subs_en[] = { "Which key codes MIDlets receive",
                                         "Master volume for WAV, MIDI and tones" };
        static const char *subs_zh[] = { "决定游戏收到的按键代码（按机型选择）",
                                         "WAV、MIDI 与提示音的总音量" };
        char value[64];
        if (i == 0) snprintf(value, sizeof(value), "%s", settings_phone_label(settings->phone, en));
        else snprintf(value, sizeof(value), "%d%%", settings->volume);
        float vw = ui_text_width(ui, FONT_BODY, value);
        float group_x = rx + rw - 16.0f - (vw + 46.0f);
        ui_text_bold(ui, rx + 16.0f, ry + 4.0f, FONT_BODY, PAL.text, en ? labels_en[i] : labels_zh[i]);
        ui_text_ellipsis(ui, rx + 16.0f, ry + 36.0f, FONT_CAPTION, selected ? PAL.muted : PAL.faint,
                         en ? subs_en[i] : subs_zh[i], group_x - rx - 24.0f);
        ui_text(ui, group_x, ry + 8.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, "<");
        ui_text(ui, group_x + 20.0f, ry + 14.0f, FONT_BODY, selected ? PAL.accent_soft : PAL.muted, value);
        ui_text_right(ui, rx + rw - 16.0f, ry + 8.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, ">");
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "左右 / A", text_zh_or_en(en, "更改", "Change") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void draw_scrollbar(J2meUi *ui, float x, float y, float height, int first, int visible, int count)
{
    if (count <= visible) return;
    ui_round_rect(ui, x, y, 3.5f, height, 2.0f, color_rgba(43, 64, 93, 255));
    float thumb_h = height * ((float)visible / (float)count);
    if (thumb_h < 18.0f) thumb_h = 18.0f;
    float thumb_y = y + (height - thumb_h) * ((float)first / (float)(count - visible));
    ui_round_rect(ui, x, thumb_y, 3.5f, thumb_h, 2.0f, PAL.accent);
}

static int default_mapping_value(int source)
{
    Settings d;
    settings_defaults(&d);
    return d.mapping[source];
}

static void render_overlay_mapping(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 28.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "按键映射", "Key mapping"));
    char progress[80];
    snprintf(progress, sizeof(progress), "%d / %d", logic->mapping_focus + 1, MAP_SOURCE_COUNT);
    ui_text_right(ui, x + w - 24.0f, y + 34.0f, FONT_CAPTION, PAL.accent, progress);
    ui_text(ui, x + 24.0f, y + 62.0f, FONT_CAPTION, PAL.muted,
            text_zh_or_en(en, "仅影响游戏；模拟器菜单按键固定", "Games only · menus keep fixed controls"));

    const int visible = 8;
    const float row_h = 37.0f, gap = 4.0f;
    float list_y = y + 92.0f;
    int first = logic_mapping_visible_first(logic, visible);
    for (int row = 0; row < visible; ++row) {
        int index = first + row;
        if (index >= MAP_SOURCE_COUNT) break;
        float ry = list_y + row * (row_h + gap);
        bool selected = index == logic->mapping_focus;
        SDL_Color bg = selected ? color_rgba(49, 44, 39, 250) : color_rgba(18, 33, 53, 220);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 170) : color_rgba(41, 62, 90, 160);
        ui_round_outline(ui, x + 18.0f, ry, w - 36.0f, row_h, 8.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 18.0f, ry + 8.0f, 3.0f, row_h - 16.0f, 1.5f, PAL.accent);
        int target = settings_selected_mapping(scene->settings, index);
        const char *target_label = settings_target_label(target, en);
        SDL_Color target_color = target == J2ME_TARGET_NONE ? PAL.faint : (selected ? PAL.accent : PAL.accent_soft);
        float tw = ui_text_width(ui, FONT_BODY, target_label);
        ui_text_right(ui, x + w - 26.0f, ry + 4.0f, FONT_BODY, target_color, target_label);
        ui_text_right(ui, x + w - 36.0f - tw, ry + 4.0f, FONT_BODY, PAL.faint, ">");
        ui_text_ellipsis(ui, x + 28.0f, ry + 4.0f, FONT_BODY, selected ? PAL.text : color_rgba(208, 220, 236, 255),
                         settings_source_label(index, en), w - 108.0f - tw);
    }
    draw_scrollbar(ui, x + w - 22.0f, list_y + 2.0f, visible * (row_h + gap) - gap - 4.0f,
                   first, visible, MAP_SOURCE_COUNT);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "修改", "Edit") },
        { "X", text_zh_or_en(en, "恢复默认", "Reset") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 4, FONT_CAPTION);
}

static void render_overlay_picker(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(520.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 28.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "选择目标按键", "Choose target key"));
    char subtitle[160];
    snprintf(subtitle, sizeof(subtitle), "%s  →  %s",
             settings_source_label(logic->mapping_focus, en),
             settings_target_label(settings_selected_mapping(scene->settings, logic->mapping_focus), en));
    ui_text_ellipsis(ui, x + 24.0f, y + 62.0f, FONT_CAPTION, PAL.muted, subtitle, w - 48.0f);

    const int visible = 8;
    const float row_h = 37.0f, gap = 4.0f;
    float list_y = y + 92.0f;
    int first = logic_picker_visible_first(logic, visible);
    int assigned = settings_selected_mapping(scene->settings, logic->mapping_focus);
    for (int row = 0; row < visible; ++row) {
        int index = first + row;
        if (index >= J2ME_TARGET_CHOICE_COUNT) break;
        float ry = list_y + row * (row_h + gap);
        bool selected = index == logic->picker_focus;
        SDL_Color bg = selected ? color_rgba(49, 44, 39, 250) : color_rgba(18, 33, 53, 220);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 170) : color_rgba(41, 62, 90, 160);
        ui_round_outline(ui, x + 18.0f, ry, w - 36.0f, row_h, 8.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 18.0f, ry + 8.0f, 3.0f, row_h - 16.0f, 1.5f, PAL.accent);
        SDL_Color label_color = index == J2ME_TARGET_NONE ? PAL.faint : (selected ? PAL.text : color_rgba(208, 220, 236, 255));
        ui_text(ui, x + 30.0f, ry + 4.0f, FONT_BODY, label_color, settings_target_label(index, en));
        if (assigned == index) {
            const char *current = text_zh_or_en(en, "当前", "current");
            float tw = ui_text_width(ui, FONT_CAPTION, current) + 16.0f;
            ui_round_rect(ui, x + w - 26.0f - tw, ry + 4.0f, tw, 30.0f, 6.0f, color_rgba(83, 216, 179, 26));
            ui_text(ui, x + w - 26.0f - tw + 8.0f, ry + 6.0f, FONT_CAPTION, PAL.mint, current);
        }
    }
    draw_scrollbar(ui, x + w - 22.0f, list_y + 2.0f, visible * (row_h + gap) - gap - 4.0f,
                   first, visible, J2ME_TARGET_CHOICE_COUNT);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确定", "Apply") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void render_overlay_confirm(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(580.0f, ui->vw - 24.0f);
    float h = 296.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    const char *tag, *title, *body;
    SDL_Color tag_color = PAL.accent;
    Hint hints[2];
    if (logic->overlay == OVERLAY_CONFIRM_HOME) {
        tag = "START";
        title = text_zh_or_en(en, "返回主页？", "Return home?");
        body = text_zh_or_en(en, "退出当前 J2ME 游戏并返回游戏库；未保存的进度可能丢失。",
                             "Exit the current J2ME game and return to the library. Unsaved progress may be lost.");
        hints[0].key = "A"; hints[0].label = text_zh_or_en(en, "同意并退出", "Agree & exit");
        hints[1].key = "B"; hints[1].label = text_zh_or_en(en, "继续运行", "Keep playing");
    } else if (logic->overlay == OVERLAY_CONFIRM_EXIT_GAME) {
        tag = "J2ME";
        tag_color = PAL.rose;
        title = text_zh_or_en(en, "退出当前游戏？", "Exit this game?");
        body = text_zh_or_en(en, "将停止当前游戏并返回游戏库。未保存的进度可能丢失。",
                             "The game stops and you return to the library. Unsaved progress may be lost.");
        hints[0].key = "A"; hints[0].label = text_zh_or_en(en, "退出", "Exit");
        hints[1].key = "B"; hints[1].label = text_zh_or_en(en, "取消", "Cancel");
    } else {
        tag = "EXIT";
        tag_color = PAL.rose;
        title = text_zh_or_en(en, "退出 EasyJ2me？", "Exit EasyJ2me?");
        body = text_zh_or_en(en, "将结束模拟器并返回 Gizlet 启动器。",
                             "This closes the emulator and returns to the Gizlet Launcher.");
        hints[0].key = "A"; hints[0].label = text_zh_or_en(en, "退出", "Exit");
        hints[1].key = "B"; hints[1].label = text_zh_or_en(en, "取消", "Cancel");
    }
    float tw = ui_text_width(ui, FONT_CAPTION, tag) + 22.0f;
    ui_round_rect(ui, x + 24.0f, y + 20.0f, tw, 34.0f, 8.0f, color_alpha(tag_color, 34));
    ui_text_bold(ui, x + 35.0f, y + 23.0f, FONT_CAPTION, tag_color, tag);
    ui_text_bold(ui, x + 24.0f, y + 64.0f, FONT_TITLE, PAL.text, title);
    ui_wrapped(ui, x + 24.0f, y + 116.0f, w - 48.0f, FONT_CAPTION, PAL.muted, body, 32.0f, false, 0.0f);
    draw_hints_centered(ui, x + w * 0.5f, y + h - 40.0f, hints, 2, FONT_CAPTION);
}

static void render_overlay_directory(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const DirectoryBrowser *browser = scene->directory;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(360.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "程序安装位置", "Program install location"));
    overlay_tag_right(ui, x + w - 22.0f, y + 28.0f, "J2ME");
    ui_text(ui, x + 24.0f, y + 62.0f, FONT_CAPTION, PAL.muted,
            text_zh_or_en(en, "选择游戏所在的 J2ME 目录，按 A 确认",
                          "Choose the J2ME folder that holds your games, then press A"));

    float rows_y = y + 104.0f, row_h = 62.0f, gap = 8.0f;
    for (int i = 0; i < browser->count; ++i) {
        const DirectoryEntry *entry = &browser->entries[i];
        bool selected = logic->dir_focus == i;
        bool current = scene->data_root && strcmp(entry->path, scene->data_root) == 0;
        float ry = rows_y + i * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 250) : color_rgba(19, 34, 54, 232);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 20.0f, ry, w - 40.0f, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);
        ui_text_bold(ui, x + 40.0f, ry + 14.0f, FONT_BODY, selected ? PAL.accent_soft : PAL.text,
                     entry->path);
        if (current) ui_text_right(ui, x + w - 32.0f, ry + 18.0f, FONT_CAPTION, PAL.mint,
                                   text_zh_or_en(en, "当前", "Current"));
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void render_overlay_program_menu(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 24.0f, y + 18.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 24.0f, y + 28.0f, FONT_TITLE, PAL.text, text_zh_or_en(en, "游戏菜单", "Game menu"));
    ui_text_right(ui, x + w - 24.0f, y + 36.0f, FONT_CAPTION, PAL.faint, "Y");

    char subtitle[400];
    if (logic->program_focus >= 0 && programs && logic->program_focus < programs->count) {
        snprintf(subtitle, sizeof(subtitle), "%s%s",
                 program_is_favorite(scene->favorites, &programs->items[logic->program_focus])
                     ? text_zh_or_en(en, "[收藏] ", "[Favorite] ") : "",
                 programs->items[logic->program_focus].name);
    } else {
        snprintf(subtitle, sizeof(subtitle), "%s", text_zh_or_en(en, "没有可选的 J2ME 游戏", "No J2ME game selected"));
    }
    ui_text_ellipsis(ui, x + 24.0f, y + 66.0f, FONT_CAPTION, PAL.muted, subtitle, w - 48.0f);

    const char *labels_en[] = { "Add to favorites", "Remove from favorites", "Game profile", "Sort order", "Delete JAR", "Back" };
    const char *labels_zh[] = { "添加收藏", "取消收藏", "游戏专属配置", "排列方式", "删除游戏", "返回" };
    const char *subs_en[] = { "Mark the focused game", "Unmark the focused game", "Per-game screen size and key mapping",
                              "Name or size ordering", "Delete the focused .jar file", "Close this menu" };
    const char *subs_zh[] = { "将当前游戏加入收藏", "从收藏中移除当前游戏", "这个游戏专用的显示与按键设置",
                              "按名称或大小排列", "永久删除当前 JAR 文件", "关闭游戏菜单" };
    bool has_program = programs && programs->count > 0;
    float rows_y = y + 92.0f, row_h = 50.0f, gap = 4.0f;
    for (int i = 0; i < 6; ++i) {
        bool disabled = !has_program && (i == 0 || i == 1 || i == 2 || i == 4);
        bool selected = logic->program_menu_focus == i;
        float ry = rows_y + i * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 248) : color_rgba(19, 34, 54, 236);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 18.0f, ry, w - 36.0f, row_h, 10.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 18.0f, ry + 9.0f, 3.0f, row_h - 18.0f, 1.5f, PAL.accent);
        ui_text_bold(ui, x + 36.0f, ry, FONT_BODY,
                     disabled ? PAL.faint : (selected ? PAL.accent_soft : PAL.text),
                     en ? labels_en[i] : labels_zh[i]);
        ui_text_ellipsis(ui, x + 36.0f, ry + 25.0f, FONT_CAPTION, disabled ? PAL.faint : PAL.muted,
                         en ? subs_en[i] : subs_zh[i], w - 88.0f);
        ui_text_right(ui, x + w - 30.0f, ry + 8.0f, FONT_TITLE, selected && !disabled ? PAL.accent : PAL.faint, ">");
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

/* Per-game profile menu: [0] enable switch, [1] display settings, [2] key
 * mapping.  With the switch OFF the game uses the system-wide settings. */
static void render_overlay_game_config(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 22.0f, y + 16.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 22.0f, y + 26.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "游戏专属配置", "Game profile"));
    overlay_tag_right(ui, x + w - 22.0f, y + 28.0f, "PROFILE");
    char sub[400];
    if (programs && logic->program_focus >= 0 && logic->program_focus < programs->count)
        snprintf(sub, sizeof(sub), "%s", programs->items[logic->program_focus].name);
    else
        snprintf(sub, sizeof(sub), "%s", text_zh_or_en(en, "没有可选的 J2ME 游戏", "No J2ME game selected"));
    ui_text_ellipsis(ui, x + 24.0f, y + 62.0f, FONT_CAPTION, PAL.muted, sub, w - 48.0f);

    float rx = x + 20.0f, rw = w - 40.0f;
    float rows_y = y + 96.0f, row_h = 64.0f, gap = 8.0f;
    for (int i = 0; i < 3; ++i) {
        float ry = rows_y + i * (row_h + gap);
        bool selected = logic->game_config_focus == i;
        SDL_Color bg = selected ? color_rgba(47, 43, 40, 250) : color_rgba(18, 33, 53, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(44, 67, 97, 220);
        ui_round_outline(ui, rx, ry, rw, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, rx, ry + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);
        const char *label = i == 0 ? text_zh_or_en(en, "启用专属配置", "Use game profile")
                          : i == 1 ? text_zh_or_en(en, "显示设置", "Display settings")
                                   : text_zh_or_en(en, "按键映射", "Key mapping");
        const char *desc = i == 0
            ? (logic->game_config_enabled ? text_zh_or_en(en, "开：这个游戏使用专属设置", "On: this game uses its own settings")
                                          : text_zh_or_en(en, "关：使用系统默认设置", "Off: use the system defaults"))
            : i == 1 ? text_zh_or_en(en, "屏幕尺寸、缩放、方向与帧率", "Screen size, scaling, orientation, frame rate")
                     : text_zh_or_en(en, "这个游戏专用的按键对应", "Buttons for this game");
        ui_text_bold(ui, rx + 16.0f, ry + 4.0f, FONT_BODY, PAL.text, label);
        if (i == 0) {
            const char *value = logic->game_config_enabled ? text_zh_or_en(en, "开", "ON")
                                                           : text_zh_or_en(en, "关", "OFF");
            /* Reserve room for the ">" arrow first: the value used to be drawn
             * over it, so the switch read like "< 开" with a broken glyph. */
            float aw = ui_text_width(ui, FONT_TITLE, ">");
            float vw = ui_text_width(ui, FONT_BODY, value);
            float right_edge = rx + rw - 14.0f - aw - 6.0f;
            float vx = right_edge - vw;
            ui_text(ui, vx - 30.0f, ry + 8.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, "<");
            ui_text_bold(ui, vx, ry + 10.0f, FONT_BODY, selected ? PAL.accent : PAL.muted, value);
            ui_text_right(ui, rx + rw - 14.0f, ry + 8.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, ">");
            ui_text_ellipsis(ui, rx + 16.0f, ry + 36.0f, FONT_CAPTION, selected ? PAL.muted : PAL.faint,
                             desc, rw - 32.0f);
        } else {
            ui_text_ellipsis(ui, rx + 16.0f, ry + 36.0f, FONT_CAPTION, selected ? PAL.muted : PAL.faint,
                             desc, rw - 70.0f);
            ui_text_right(ui, rx + rw - 16.0f, ry + 8.0f, FONT_TITLE, selected ? PAL.accent : PAL.faint, ">");
        }
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A / 左右", text_zh_or_en(en, "更改", "Change") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void render_overlay_program_sort(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(520.0f, ui->vw - 24.0f);
    float h = fminf(380.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_text_bold(ui, x + 24.0f, y + 24.0f, FONT_TITLE, PAL.text, text_zh_or_en(en, "排列方式", "Sort order"));
    ui_text(ui, x + 25.0f, y + 66.0f, FONT_CAPTION, PAL.muted,
            text_zh_or_en(en, "选择游戏列表的排列顺序", "Choose how the game list is ordered"));
    float rows_y = y + 104.0f, row_h = 52.0f, gap = 8.0f;
    for (int i = 0; i < PROGRAM_SORT_COUNT; ++i) {
        bool selected = logic->program_sort_focus == i;
        float ry = rows_y + i * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 248) : color_rgba(19, 34, 54, 236);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 20.0f, ry, w - 40.0f, row_h, 10.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 10.0f, 3.0f, row_h - 20.0f, 1.5f, PAL.accent);
        ui_text_bold(ui, x + 40.0f, ry + 9.0f, FONT_BODY, selected ? PAL.accent_soft : PAL.text, settings_sort_label(i, en));
        if (scene->settings->sort_mode == i) {
            ui_text_right(ui, x + w - 32.0f, ry + 11.0f, FONT_CAPTION, PAL.mint, en ? "current" : "当前");
        }
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 3, FONT_CAPTION);
}

static void render_overlay_delete_program(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    float w = fminf(580.0f, ui->vw - 24.0f);
    float h = 280.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_text_bold(ui, x + 24.0f, y + 22.0f, FONT_TITLE, PAL.text, text_zh_or_en(en, "删除 JAR 文件？", "Delete JAR file?"));
    if (programs && logic->program_focus >= 0 && logic->program_focus < programs->count) {
        ui_text_ellipsis(ui, x + 25.0f, y + 68.0f, FONT_BODY, PAL.accent_soft, programs->items[logic->program_focus].name, w - 50.0f);
    }
    ui_text(ui, x + 25.0f, y + 108.0f, FONT_CAPTION, PAL.muted,
            text_zh_or_en(en, "此操作会删除该文件，无法撤销。", "This deletes the file permanently."));
    Hint hints[] = {
        { "A", text_zh_or_en(en, "确认删除", "Delete") },
        { "B", text_zh_or_en(en, "取消", "Cancel") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 38.0f, hints, 2, FONT_CAPTION);
}

static void render_overlay_about(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    float w = fminf(608.0f, ui->vw - 24.0f);
    float h = fminf(464.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    float icon_y = y + 16.0f;
    draw_logo(ui, x + 22.0f, icon_y, 50.0f);
    float about_title_h = ui_text_height(ui, FONT_TITLE, "EasyJ2me");
    float about_title_y = icon_y + (50.0f - about_title_h) * 0.5f;
    ui_text_bold(ui, x + 86.0f, about_title_y, FONT_TITLE, PAL.text, "EasyJ2me");
    char version[80];
    snprintf(version, sizeof(version), "v%s  ·  FreeJ2ME core", scene->version ? scene->version : "1.0.0");
    ui_text(ui, x + 87.0f, about_title_y + about_title_h - 1.0f, FONT_CAPTION, PAL.faint, version);
    overlay_tag_right(ui, x + w - 22.0f, y + 22.0f, "ABOUT");

    const char *lines_en[] = {
        "A J2ME (MIDP 2.0 / CLDC) game player for Gizlet OS, built on the FreeJ2ME engine (GPL-3.0).",
        "Runs on Gizlet OS's shared OpenJDK 21 runtime; start .jar games from the library.",
        "Games live in /home/EasyJ2me, /media/tf1/EasyJ2me or /media/tf2/EasyJ2me; all are scanned, and starting one installs it to j2me-data.",
        "L2/R2 switch All / Favorites / History; L1/R1 page. SELECT opens the menu, START returns home, A/B confirm and go back.",
        "Display settings cover 1x-4x game speed, 1x-4x HD rendering and a smooth picture filter; pad buttons can be remapped."
    };
    const char *lines_zh[] = {
        "Gizlet OS 上的 J2ME（MIDP 2.0 / CLDC）游戏播放器，基于 FreeJ2ME 引擎（GPL-3.0）。",
        "使用 Gizlet OS 共享的 OpenJDK 21 运行时启动 .jar 游戏。",
        "游戏放在 /home/EasyJ2me、/media/tf1/EasyJ2me 或 /media/tf2/EasyJ2me，启动时全部扫描；运行时会安装到 j2me-data。",
        "L2/R2 切换全部、收藏、历史；L1/R1 翻页。SELECT 打开菜单，START 返回主页，A/B 确认与返回。",
        "显示设置支持 1x-4x 游戏速度、1x-4x 高清渲染与细腻画面滤镜；手柄按键可重新映射。"
    };
    float ty = y + 104.0f;
    for (int i = 0; i < 5; ++i) {
        ui_rect(ui, x + 24.0f, ty + 10.0f, 6.0f, 6.0f, PAL.accent);
        ty = ui_wrapped(ui, x + 42.0f, ty, w - 66.0f, FONT_CAPTION, PAL.muted, en ? lines_en[i] : lines_zh[i], 29.0f, false, 0.0f) + 4.0f;
    }
    if (scene->runtime_ready) {
        ui_text(ui, x + 24.0f, y + h - 66.0f, FONT_CAPTION, PAL.mint,
                text_zh_or_en(en, "运行时：共享 OpenJDK 21 已就绪", "Runtime: shared OpenJDK 21 ready"));
    } else {
        char broken[360];
        snprintf(broken, sizeof(broken), "%s%s", text_zh_or_en(en, "运行时缺失：", "Runtime missing: "),
                 scene->runtime_error ? scene->runtime_error : "");
        ui_text_ellipsis(ui, x + 24.0f, y + h - 66.0f, FONT_CAPTION, PAL.rose, broken, w - 48.0f);
    }
    Hint hints[] = {
        { "B", text_zh_or_en(en, "返回", "Back") },
        { "SELECT", text_zh_or_en(en, "菜单", "Menu") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 36.0f, hints, 2, FONT_CAPTION);
}

static void render_overlay_about(J2meUi *ui, const UiScene *scene);

void ui_draw_overlay(J2meUi *ui, const UiScene *scene)
{
    fill_px(ui, 0, 0, ui->width, ui->height, color_rgba(4, 9, 17, 164));
    if (scene->about_overlay) {
        render_overlay_about(ui, scene);
        return;
    }
    switch (scene->logic->overlay) {
        case OVERLAY_ROOT_MENU: render_overlay_root(ui, scene); break;
        case OVERLAY_DISPLAY_SETTINGS: render_overlay_display(ui, scene); break;
        case OVERLAY_PHONE_SETTINGS: render_overlay_phone(ui, scene); break;
        case OVERLAY_MAPPING_LIST: render_overlay_mapping(ui, scene); break;
        case OVERLAY_MAPPING_PICKER: render_overlay_picker(ui, scene); break;
        case OVERLAY_DIRECTORY_PICKER: render_overlay_directory(ui, scene); break;
        case OVERLAY_CONFIRM_EXIT_GAME:
        case OVERLAY_CONFIRM_EXIT_APP:
        case OVERLAY_CONFIRM_HOME: render_overlay_confirm(ui, scene); break;
        case OVERLAY_PROGRAM_MENU: render_overlay_program_menu(ui, scene); break;
        case OVERLAY_PROGRAM_SORT: render_overlay_program_sort(ui, scene); break;
        case OVERLAY_CONFIRM_DELETE_PROGRAM: render_overlay_delete_program(ui, scene); break;
        case OVERLAY_GAME_CONFIG: render_overlay_game_config(ui, scene); break;
        default: break;
    }
}

/* Number of lines ui_wrapped() would produce for this text. */
static int ui_wrapped_lines(J2meUi *ui, float max_width, float size, const char *text)
{
    char line[512];
    size_t used = 0;
    int lines = 0;
    const char *p = text;
    while (true) {
        if (*p == '\0' || *p == '\n') {
            line[used] = '\0';
            if (used > 0) ++lines;
            used = 0;
            if (*p == '\0') break;
            ++p;
            continue;
        }
        const char *start = p;
        utf8_next(&p);
        size_t bytes = (size_t)(p - start);
        if (used + bytes >= sizeof(line)) {
            if (used > 0) ++lines;
            used = 0;
        }
        memcpy(line + used, start, bytes);
        used += bytes;
        line[used] = '\0';
        if (ui_text_width(ui, size, line) > max_width && used > bytes) {
            used -= bytes;
            line[used] = '\0';
            ++lines;
            used = 0;
            memcpy(line, start, bytes);
            used = bytes;
            line[used] = '\0';
        }
    }
    return lines > 0 ? lines : 1;
}

static void render_toast(J2meUi *ui, const UiScene *scene)
{
    if (!scene->toast || !scene->toast[0] || !scene->toast_visible) return;
    float maxw = ui->vw - 24.0f;
    if (maxw < 120.0f) maxw = 120.0f;
    float tw = ui_text_width(ui, FONT_CAPTION, scene->toast) + 28.0f;
    if (tw > maxw) tw = maxw;
    float textw = tw - 28.0f;
    /* Short toasts stay one line; a long one (e.g. the Java launch error)
     * wraps instead of being cut off with an ellipsis. */
    int lines = ui_wrapped_lines(ui, textw, FONT_CAPTION, scene->toast);
    float lh = 31.0f;
    float th = (float)lines * lh + 14.0f;
    float x = (ui->vw - tw) * 0.5f;
    float y = ui->vh - 96.0f - (float)(lines - 1) * lh;
    if (y < 10.0f) y = 10.0f;
    ui_round_outline(ui, x, y, tw, th, 12.0f, color_rgba(255, 184, 77, 150), color_rgba(12, 25, 42, 248));
    ui_wrapped(ui, x + 14.0f, y + 6.0f, textw, FONT_CAPTION, PAL.accent_soft, scene->toast, lh, false, 0.0f);
}

void ui_draw_loading(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    fill_px(ui, 0, 0, ui->width, ui->height, color_rgba(4, 9, 17, 190));
    float w = fminf(560.0f, ui->vw - 24.0f);
    float h = 250.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 24.0f, y + 20.0f, 34.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 24.0f, y + 32.0f, FONT_TITLE, PAL.text,
                 text_zh_or_en(en, "正在启动游戏…", "Starting game…"));
    ui_text_ellipsis(ui, x + 25.0f, y + 86.0f, FONT_BODY, PAL.accent_soft,
                     scene->starting_name ? scene->starting_name : "", w - 50.0f);
    ui_text(ui, x + 25.0f, y + 128.0f, FONT_CAPTION, PAL.muted,
                text_zh_or_en(en, "正在启动 Java 运行时…", "Starting the Java runtime…"));
    float bar_w = w - 50.0f;
    ui_round_rect(ui, x + 25.0f, y + 180.0f, bar_w, 7.0f, 3.5f, color_rgba(27, 48, 73, 255));
    ui_round_rect(ui, x + 25.0f, y + 180.0f, bar_w * 0.68f, 7.0f, 3.5f, PAL.accent);
}

void ui_draw_library(J2meUi *ui, const UiScene *scene)
{
    render_library(ui, scene);
}

void ui_draw_scene(J2meUi *ui, const UiScene *scene)
{
    ui_begin_frame(ui, ui->width, ui->height);
    ui->english = ui->english;
    SDL_SetRenderDrawColor((SDL_Renderer *)ui->renderer, 8, 17, 31, 255);
    SDL_RenderClear((SDL_Renderer *)ui->renderer);

    bool running = scene->logic && scene->logic->screen == APP_SCREEN_RUNNING;
    if (running) {
        render_background(ui);
        /* v0.1.11: before the first real frame arrives (the loading phase of a
         * game whose LCD is 320x240 while the default preset is 240x320) the
         * empty 240x320 texture showed as a vertical black box.  Keep drawing
         * only the wallpaper until a frame has actually been taken. */
        if (scene->lcd_frame_valid) draw_game_screen(ui, scene);
    } else {
        render_library(ui, scene);
    }
    /* The loading panel goes UNDER the overlays: SELECT opens the program
     * menu while the JVM is still starting, and the menu must be on top. */
    if (scene->starting_program) ui_draw_loading(ui, scene);
    if ((scene->logic && scene->logic->overlay != OVERLAY_NONE) || scene->about_overlay) ui_draw_overlay(ui, scene);
    render_toast(ui, scene);
}

void ui_shutdown(J2meUi *ui)
{
    if (ui->app_icon) {
        SDL_DestroyTexture((SDL_Texture *)ui->app_icon);
        ui->app_icon = NULL;
    }
    {
        IconTexture *entry = (IconTexture *)ui->icons;
        while (entry) {
            IconTexture *next = entry->next;
            if (entry->texture) SDL_DestroyTexture(entry->texture);
            free(entry->path);
            free(entry);
            entry = next;
        }
        ui->icons = NULL;
    }
    if (ui->bg_cache) {
        SDL_DestroyTexture((SDL_Texture *)ui->bg_cache);
        ui->bg_cache = NULL;
    }
    ui_clear_text_cache(ui);
    free(g_font.data);
    memset(&g_font, 0, sizeof(g_font));
    ui->font_ready = false;
}
