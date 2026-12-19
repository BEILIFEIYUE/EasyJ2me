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
    Program *p = &list->items[list->count++];
    memset(p, 0, sizeof(*p));
    join_path(p->path, sizeof(p->path), root, relative);
    snprintf(p->rel_path, sizeof(p->rel_path), "%s", relative);
    program_display_name(name, p->name, sizeof(p->name));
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

static int compare_programs(const void *left, const void *right, int mode)
{
    const Program *a = (const Program *)left;
    const Program *b = (const Program *)right;
    int by_name = easy_strcasecmp(a->name, b->name);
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

static void ui_circle(J2meUi *ui, float cx, float cy, float radius, SDL_Color c)
{
    float s = ui->scale;
    int r = (int)lroundf(radius * s);
    int ox = (int)lroundf(cx * s), oy = (int)lroundf(cy * s);
    if (r <= 0) return;
    set_draw_color(ui, c);
    for (int dy = -r; dy <= r; ++dy) {
        int half = (int)sqrtf((float)(r * r - dy * dy));
        SDL_Rect row = { ox - half, oy + dy, half * 2 + 1, 1 };
        SDL_RenderFillRect((SDL_Renderer *)ui->renderer, &row);
    }
}

static void ui_round_rect(J2meUi *ui, float x, float y, float w, float h, float radius, SDL_Color c)
{
    float s = ui->scale;
    int ix = (int)lroundf(x * s), iy = (int)lroundf(y * s);
    int iw = (int)lroundf(w * s), ih = (int)lroundf(h * s);
    int r = (int)lroundf(radius * s);
    if (iw <= 0 || ih <= 0) return;
    if (r > iw / 2) r = iw / 2;
    if (r > ih / 2) r = ih / 2;
    if (r < 1) { fill_px(ui, ix, iy, iw, ih, c); return; }
    set_draw_color(ui, c);
    for (int row = 0; row < ih; ++row) {
        int inset = 0;
        if (row < r) {
            float dy = (float)(r - row) - 0.5f;
            inset = r - (int)floorf(sqrtf(fmaxf(0.0f, (float)(r * r) - dy * dy)));
        } else if (row >= ih - r) {
            float dy = (float)(row - (ih - r)) + 0.5f;
            inset = r - (int)floorf(sqrtf(fmaxf(0.0f, (float)(r * r) - dy * dy)));
        }
        if (inset < 0) inset = 0;
        if (inset > iw / 2) inset = iw / 2;
        SDL_Rect line = { ix + inset, iy + row, iw - inset * 2, 1 };
        if (line.w > 0) SDL_RenderFillRect((SDL_Renderer *)ui->renderer, &line);
    }
}

static void ui_round_outline(J2meUi *ui, float x, float y, float w, float h, float radius,
                             SDL_Color border, SDL_Color fill)
{
    ui_round_rect(ui, x, y, w, h, radius, border);
    ui_round_rect(ui, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, fmaxf(1.0f, radius - 1.0f), fill);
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
    int px = (int)lroundf(size * ui->scale);
    return (text_advance(px, text) + 5.0f) / ui->scale;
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

static void render_background(J2meUi *ui)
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
    ui_circle(ui, ui->vw - 70.0f, 46.0f, 185.0f, color_rgba(255, 184, 77, 10));
    ui_circle(ui, ui->vw - 70.0f, 46.0f, 110.0f, color_rgba(255, 184, 77, 7));
    ui_circle(ui, 42.0f, ui->vh - 24.0f, 210.0f, color_rgba(83, 216, 179, 7));
    for (float dy = 18.0f; dy < ui->vh; dy += 26.0f) {
        for (float dx = 18.0f; dx < ui->vw; dx += 26.0f) {
            ui_rect(ui, dx, dy, 1.6f, 1.6f, color_rgba(132, 164, 204, 17));
        }
    }
}

/* The EasyJ2me mark: a rounded amber tile with a dark J2ME phone and a mint
 * play badge, drawn as vectors so it never depends on an external bitmap. */
static void draw_logo(J2meUi *ui, float x, float y, float size)
{
    float s = size;
    ui_round_rect(ui, x, y, s, s, s * 0.21f, color_rgba(245, 158, 57, 255));
    ui_round_rect(ui, x + s * 0.04f, y + s * 0.04f, s * 0.92f, s * 0.40f, s * 0.17f, color_rgba(255, 196, 110, 120));
    float px = x + s * 0.30f, py = y + s * 0.14f, pw = s * 0.40f, ph = s * 0.66f;
    ui_round_rect(ui, px, py, pw, ph, s * 0.08f, color_rgba(18, 37, 61, 255));
    ui_rect(ui, px + pw * 0.16f, py + ph * 0.12f, pw * 0.68f, ph * 0.32f, color_rgba(255, 224, 153, 255));
    ui_text_center(ui, px + pw * 0.5f, py + ph * 0.13f, s * 0.165f, color_rgba(18, 37, 61, 255), "J2ME");
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 3; ++col) {
            ui_circle(ui, px + pw * (0.27f + 0.23f * col), py + ph * (0.65f + 0.17f * row), s * 0.035f,
                      color_rgba(255, 224, 153, 255));
        }
    }
    ui_circle(ui, x + s * 0.78f, y + s * 0.76f, s * 0.115f, color_rgba(83, 216, 179, 255));
    ui_text_center(ui, x + s * 0.775f, y + s * 0.695f, s * 0.16f, color_rgba(10, 19, 33, 255), ">");
}

static void draw_keycap(J2meUi *ui, float x, float y, const char *key, float size, bool strong)
{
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
    draw_logo(ui, left, 25.0f, 40.0f);
    ui_text_bold(ui, left + 52.0f, 21.0f, 29.0f, PAL.text, "EasyJ2me");
    ui_text(ui, left + 53.0f, 57.0f, 12.5f, PAL.muted,
            text_zh_or_en(en, "掌机 J2ME 游戏库", "Handheld J2ME"));
    char badge[40];
    snprintf(badge, sizeof(badge), "v%s", scene->version ? scene->version : "1.0.0");
    float bw = ui_text_width(ui, 11.5f, badge) + 22.0f;
    ui_round_outline(ui, right - bw, 30.0f, bw, 25.0f, 12.0f, color_rgba(66, 88, 120, 255),
                     color_rgba(20, 35, 55, 235));
    ui_text_center(ui, right - bw * 0.5f, 35.2f, 11.5f, PAL.accent_soft, badge);
    ui_rect(ui, left, 87.0f, right - left, 1.0f, color_rgba(66, 93, 128, 80));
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
    ui_text_center(ui, cx, y + 27.0f * scale, 14.0f * scale, PAL.dark, "J2ME");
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
    int cx = (int)lroundf(scene->lcd_center_x * ui->scale);
    int cy = (int)lroundf(scene->lcd_center_y * ui->scale);
    int half_w = (int)lroundf(scene->lcd_dst_w * ui->scale * 0.5f) + 6;
    int half_h = (int)lroundf(scene->lcd_dst_h * ui->scale * 0.5f) + 6;
    fill_px(ui, cx - half_w, cy - half_h, half_w * 2, half_h * 2, color_rgba(2, 5, 10, 255));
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
    float footer_y = ui->vh - 46.0f;
    float list_y = 141.0f;
    float list_bottom = footer_y - 13.0f;
    float cw = right - left;

    ui_text_bold(ui, left, 103.0f, 20.0f, PAL.text,
                 text_zh_or_en(en, "我的 J2ME 游戏", "My games"));
    char count_text[80];
    int total = programs ? programs->count : 0;
    snprintf(count_text, sizeof(count_text), en ? "%d games" : "共 %d 个", total);
    ui_text_right(ui, right, 107.0f, 12.5f, PAL.muted, count_text);

    if (total == 0) {
        ui_round_outline(ui, left, list_y, cw, list_bottom - list_y, 18.0f,
                         color_rgba(48, 72, 103, 255), color_rgba(12, 24, 41, 225));
        float cx = ui->vw * 0.5f;
        draw_cartridge(ui, cx, list_y + 22.0f, 0.95f, en);
        ui_text_bold_center(ui, cx, list_y + 122.0f, 19.5f, PAL.text,
                            text_zh_or_en(en, "还没有可运行的 Java 游戏", "No J2ME games yet"));
        char guide[EASYJ2ME_MAX_PATH + 240];
        snprintf(guide, sizeof(guide), en
                 ? "Copy .jar files into %s, then come back here to run them."
                 : "将 .jar 文件放入 %s，然后返回这里即可运行。", scene->data_root ? scene->data_root : "");
        ui_wrapped(ui, 0.0f, list_y + 158.0f, cw - 100.0f, 13.0f, PAL.muted, guide, 21.0f, true, cx);
        const char *tip = text_zh_or_en(en,
            "支持子文件夹 · 内置 Java 运行时 · X 刷新 · Y 菜单",
            "Subfolders · built-in runtime · X refresh · Y menu");
        ui_text_center(ui, cx, list_y + 228.0f, 11.0f, PAL.faint, tip);
    } else {
        float gap = 8.0f, row_h = 62.0f;
        int visible = (int)floorf((list_bottom - list_y + gap) / (row_h + gap));
        if (visible < 1) visible = 1;
        if (visible > total) visible = total;
        int focus = logic ? logic->program_focus : 0;
        int first = focus - visible / 2;
        if (first < 0) first = 0;
        if (first + visible > total) first = total - visible;

        for (int row = 0; row < visible; ++row) {
            int index = first + row;
            const Program *p = &programs->items[index];
            float y = list_y + row * (row_h + gap);
            bool selected = index == focus;
            SDL_Color bg = selected ? color_rgba(32, 48, 70, 250) : color_rgba(16, 30, 49, 230);
            SDL_Color border = selected ? color_rgba(255, 184, 77, 205) : color_rgba(46, 69, 99, 220);
            ui_round_outline(ui, left, y, cw, row_h, 13.0f, border, bg);
            if (selected) ui_round_rect(ui, left + 1.0f, y + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);
            /* Phone icon tile (same square rhythm as EasyMrp's MRP tile). */
            ui_round_rect(ui, left + 16.0f, y + 15.0f, 40.0f, 32.0f, 10.0f,
                          selected ? color_rgba(255, 184, 77, 255) : color_rgba(37, 61, 93, 255));
            ui_rect(ui, left + 24.0f, y + 21.0f, 24.0f, 12.0f, selected ? color_rgba(18, 37, 61, 255) : color_rgba(255, 224, 153, 255));
            ui_text_center(ui, left + 36.0f, y + 21.2f, 7.5f,
                           selected ? color_rgba(255, 224, 153, 255) : color_rgba(18, 37, 61, 255), "J2ME");
            ui_circle(ui, left + 30.0f, y + 40.0f, 1.9f, selected ? color_rgba(18, 37, 61, 255) : color_rgba(111, 148, 191, 255));
            ui_circle(ui, left + 36.0f, y + 40.0f, 1.9f, selected ? color_rgba(18, 37, 61, 255) : color_rgba(111, 148, 191, 255));
            ui_circle(ui, left + 42.0f, y + 40.0f, 1.9f, selected ? color_rgba(18, 37, 61, 255) : color_rgba(111, 148, 191, 255));
            char shown_name[320];
            if (program_is_favorite(scene->favorites, p)) {
                snprintf(shown_name, sizeof(shown_name), "%s  %s",
                         text_zh_or_en(en, "[收藏]", "[Favorite]"), p->name);
            } else {
                snprintf(shown_name, sizeof(shown_name), "%s", p->name);
            }
            ui_text_ellipsis(ui, left + 70.0f, y + 10.0f, 18.0f, PAL.text, shown_name, cw - 170.0f);
            char meta[512], size_text[48];
            format_size(p->size, size_text, sizeof(size_text));
            if (p->folder[0]) snprintf(meta, sizeof(meta), "%s  ·  %s", p->folder, size_text);
            else snprintf(meta, sizeof(meta), "%s  ·  %s",
                          text_zh_or_en(en, "J2ME 游戏目录", "J2ME games"), size_text);
            ui_text_ellipsis(ui, left + 70.0f, y + 36.0f, 11.5f, PAL.muted, meta, cw - 160.0f);
            if (selected) {
                draw_keycap(ui, left + cw - 76.0f, y + 17.0f, "A", 11.5f, true);
                ui_text(ui, left + cw - 52.0f, y + 20.0f, 12.0f, PAL.accent_soft,
                        text_zh_or_en(en, "运行", "Run"));
            }
        }
        float footer_list_y = list_y + visible * (row_h + gap) - gap + 7.0f;
        if (total > visible) {
            char range[80];
            snprintf(range, sizeof(range), en ? "Showing %d-%d of %d" : "显示第 %d–%d 个，共 %d 个",
                     first + 1, first + visible, total);
            ui_text_right(ui, right, footer_list_y, 10.5f, PAL.faint, range);
        }
    }

    ui_rect(ui, left, footer_y, right - left, 1.0f, color_rgba(66, 93, 128, 80));
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "运行", "Run") },
        { "X", text_zh_or_en(en, "刷新", "Refresh") },
        { "Y", text_zh_or_en(en, "游戏菜单", "Game menu") },
        { "SELECT", text_zh_or_en(en, "菜单", "Menu") },
    };
    draw_hints(ui, left, footer_y + 12.0f, hints, 5, 10.0f);
    if (total > 0) {
        ui_text_right(ui, right, footer_y + 15.0f, 10.5f, PAL.faint,
                      text_zh_or_en(en, "J2ME · MIDP 2.0", "J2ME · MIDP 2.0"));
    }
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
    float w = ui_text_width(ui, 9.0f, text) + 18.0f;
    ui_round_rect(ui, x, y, w, 20.0f, 6.0f, color_rgba(255, 184, 77, 24));
    ui_text(ui, x + 9.0f, y + 4.5f, 9.0f, PAL.accent_soft, text);
}

static void render_overlay_root(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(430.0f, ui->vw - 40.0f);
    float h = fminf(452.0f, ui->vh - 14.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 26.0f, y + 22.0f, 34.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 26.0f, y + 36.0f, 26.0f, PAL.text,
                 text_zh_or_en(en, "程序菜单", "Program menu"));
    ui_text_right(ui, x + w - 26.0f, y + 43.0f, 9.5f, PAL.faint, "MENU");
    ui_text(ui, x + 27.0f, y + 76.0f, 12.0f, PAL.muted,
            text_zh_or_en(en, "显示、按键、机型、目录与退出",
                          "Display, key mapping, phone model and J2ME directory"));

    const char *labels_en[] = { "Display settings", "Key mapping", "Phone & sound", "J2ME directory", "About", "Exit" };
    const char *labels_zh[] = { "显示设置", "按键映射", "机型与声音", "J2ME 目录", "关于", "退出" };
    const char *subs_en[] = { "Position · scaling · orientation · frame rate", "What each pad input sends to the game",
                              "Phone key layout, volume and frame rate", "Choose where .jar games live",
                              "Version, runtime and credits", "Leave the running game" };
    const char *subs_zh[] = { "位置 · 缩放方式 · 旋转方向 · 帧率", "设置实体按键发送给游戏的按键",
                              "手机键位、音量与帧率", "自定义 J2ME 游戏所在目录", "版本、运行时与致谢", "停止当前游戏或退出模拟器" };
    const char *nums[] = { "01", "02", "03", "04", "05", "06" };
    float rows_y = y + 104.0f, row_h = 46.0f, gap = 6.0f;
    for (int i = 0; i < LOGIC_ROOT_ITEMS; ++i) {
        float ry = rows_y + i * (row_h + gap);
        bool selected = logic->root_focus == i;
        bool available = !(i == ROOT_DIRECTORY && logic->screen == APP_SCREEN_RUNNING);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 250) : color_rgba(19, 34, 54, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 20.0f, ry, w - 40.0f, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 9.0f, 4.0f, row_h - 18.0f, 2.0f, PAL.accent);
        ui_text(ui, x + 37.0f, ry + 8.0f, 10.5f, selected ? PAL.accent : PAL.faint, nums[i]);
        ui_text_bold(ui, x + 66.0f, ry + 5.0f, 17.0f, available ? PAL.text : PAL.faint,
                     en ? labels_en[i] : labels_zh[i]);
        const char *sub = en ? subs_en[i] : subs_zh[i];
        if (i == ROOT_DIRECTORY && !available) sub = en ? "Return home first to change the directory" : "请先退出游戏再修改目录";
        ui_text_ellipsis(ui, x + 66.0f, ry + 27.0f, 10.2f, available ? PAL.muted : PAL.faint, sub, w - 120.0f);
        ui_text_right(ui, x + w - 36.0f, ry + 13.0f, 18.0f, selected && available ? PAL.accent : PAL.faint, ">");
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 34.0f, hints, 3, 10.0f);
}

static const char *display_field_description(int field, bool en)
{
    if (field == 0) return en ? "Vertical placement of the phone screen" : "手机画面在屏幕上的垂直位置";
    if (field == 1) return en ? "Fit keeps proportions; integer scales never overflow" : "自适应保持比例；整数缩放按屏幕可容纳的最大倍率显示";
    if (field == 2) return en ? "Rotate the original phone picture" : "旋转原始手机画面";
    return en ? "Cap the host frame rate; Auto follows the game" : "限制画面帧率；自动则跟随游戏";
}

static void render_overlay_display(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const Settings *settings = scene->settings;
    float w = fminf(548.0f, ui->vw - 36.0f);
    float h = fminf(450.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 25.0f, y + 21.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 25.0f, y + 34.0f, 25.0f, PAL.text,
                 text_zh_or_en(en, "显示设置", "Display settings"));
    overlay_tag(ui, x + w - 97.0f, y + 33.0f, "DISPLAY");
    ui_text(ui, x + 26.0f, y + 72.0f, 11.5f, PAL.muted,
            text_zh_or_en(en, "更改立即生效并自动保存", "Changes apply and save instantly"));

    float rows_y = y + 94.0f, row_h = 59.0f, gap = 5.0f, rx = x + 22.0f, rw = w - 44.0f;
    for (int field = 0; field < DISPLAY_FIELD_COUNT; ++field) {
        float ry = rows_y + field * (row_h + gap);
        bool selected = logic->display_focus == field;
        SDL_Color bg = selected ? color_rgba(47, 43, 40, 250) : color_rgba(18, 33, 53, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(44, 67, 97, 220);
        ui_round_outline(ui, rx, ry, rw, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, rx, ry + 12.0f, 4.0f, row_h - 24.0f, 2.0f, PAL.accent);
        static const char *field_en[] = { "Position", "Mode", "Orientation", "Frame rate" };
        static const char *field_zh[] = { "显示位置", "显示方式", "显示方向", "帧率" };
        ui_text_bold(ui, rx + 18.0f, ry + 7.0f, 17.5f, PAL.text, en ? field_en[field] : field_zh[field]);
        ui_text(ui, rx + 18.0f, ry + 33.0f, 10.8f, selected ? PAL.muted : PAL.faint,
                display_field_description(field, en));
        const char *value = field == 0 ? settings_position_label(settings->position, en) :
                            field == 1 ? settings_mode_label(settings->mode, en) :
                            field == 2 ? settings_orientation_label(settings->orientation, en) :
                                         settings_frame_rate_label(settings->frame_rate, en);
        float vw = ui_text_width(ui, 17.0f, value);
        float group_x = rx + rw - 24.0f - (vw + 48.0f);
        ui_text(ui, group_x, ry + 12.0f, 18.0f, selected ? PAL.accent : PAL.faint, "<");
        ui_text(ui, group_x + 21.0f, ry + 11.0f, 17.0f, selected ? PAL.accent_soft : PAL.muted, value);
        ui_text(ui, group_x + 29.0f + vw, ry + 12.0f, 18.0f, selected ? PAL.accent : PAL.faint, ">");
    }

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
    ui_text(ui, x + 26.0f, y + h - 54.0f, 10.8f, PAL.mint, summary);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "左右 / A", text_zh_or_en(en, "更改", "Change") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 31.0f, hints, 3, 10.0f);
}

static void render_overlay_phone(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const Settings *settings = scene->settings;
    float w = fminf(500.0f, ui->vw - 36.0f);
    float h = fminf(400.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 25.0f, y + 21.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 25.0f, y + 34.0f, 25.0f, PAL.text,
                 text_zh_or_en(en, "机型与声音", "Phone & sound"));
    overlay_tag(ui, x + w - 88.0f, y + 33.0f, "DEVICE");
    ui_text(ui, x + 26.0f, y + 72.0f, 11.5f, PAL.muted,
            text_zh_or_en(en, "选择模拟的手机键位与声音", "Choose the emulated phone layout and sound"));

    float rx = x + 22.0f, rw = w - 44.0f, rows_y = y + 98.0f, row_h = 66.0f, gap = 7.0f;
    for (int i = 0; i < 3; ++i) {
        float ry = rows_y + i * (row_h + gap);
        bool selected = logic->phone_focus == i;
        SDL_Color bg = selected ? color_rgba(47, 43, 40, 250) : color_rgba(18, 33, 53, 235);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(44, 67, 97, 220);
        ui_round_outline(ui, rx, ry, rw, row_h, 12.0f, border, bg);
        if (selected) ui_round_rect(ui, rx, ry + 13.0f, 4.0f, row_h - 26.0f, 2.0f, PAL.accent);
        static const char *labels_en[] = { "Phone model", "Volume", "Frame rate" };
        static const char *labels_zh[] = { "手机机型", "音量", "帧率" };
        static const char *subs_en[] = { "Changes which key codes MIDlets receive",
                                         "Master volume for WAV, MIDI and tones",
                                         "Caps how fast frames are presented" };
        static const char *subs_zh[] = { "决定游戏收到的按键代码（诺基亚 / 西门子 / 摩托罗拉）",
                                         "WAV、MIDI 与提示音的总音量",
                                         "限制画面的刷新速度" };
        ui_text_bold(ui, rx + 18.0f, ry + 8.0f, 17.5f, PAL.text, en ? labels_en[i] : labels_zh[i]);
        ui_text(ui, rx + 18.0f, ry + 38.0f, 10.8f, selected ? PAL.muted : PAL.faint, en ? subs_en[i] : subs_zh[i]);
        char value[64];
        if (i == 0) snprintf(value, sizeof(value), "%s", settings_phone_label(settings->phone, en));
        else if (i == 1) snprintf(value, sizeof(value), "%d%%", settings->volume);
        else snprintf(value, sizeof(value), "%s", settings_frame_rate_label(settings->frame_rate, en));
        float vw = ui_text_width(ui, 17.0f, value);
        float group_x = rx + rw - 24.0f - (vw + 48.0f);
        ui_text(ui, group_x, ry + 16.0f, 18.0f, selected ? PAL.accent : PAL.faint, "<");
        ui_text(ui, group_x + 21.0f, ry + 15.0f, 17.0f, selected ? PAL.accent_soft : PAL.muted, value);
        ui_text(ui, group_x + 29.0f + vw, ry + 16.0f, 18.0f, selected ? PAL.accent : PAL.faint, ">");
        if (i == 1) {
            float bar_w = 86.0f;
            ui_round_rect(ui, rx + 18.0f, ry + 24.0f, bar_w, 7.0f, 3.5f, color_rgba(27, 48, 73, 255));
            ui_round_rect(ui, rx + 18.0f, ry + 24.0f, bar_w * settings->volume / 100.0f, 7.0f, 3.5f, PAL.mint);
        }
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "左右 / A", text_zh_or_en(en, "更改", "Change") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 31.0f, hints, 3, 10.0f);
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
    float w = fminf(580.0f, ui->vw - 30.0f);
    float h = 424.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 23.0f, y + 18.0f, 28.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 23.0f, y + 29.0f, 23.0f, PAL.text,
                 text_zh_or_en(en, "按键映射", "Key mapping"));
    ui_text(ui, x + 24.0f, y + 61.0f, 10.8f, PAL.muted,
            text_zh_or_en(en, "仅影响游戏；模拟器菜单按键固定", "Games only · menus keep fixed controls"));
    char progress[80];
    snprintf(progress, sizeof(progress), "%d / %d", logic->mapping_focus + 1, MAP_SOURCE_COUNT);
    ui_text_right(ui, x + w - 28.0f, y + 37.0f, 12.0f, PAL.accent, progress);

    const int visible = 9;
    const float row_h = 31.0f, gap = 3.0f;
    float list_y = y + 80.0f;
    int first = logic_mapping_visible_first(logic, visible);
    for (int row = 0; row < visible; ++row) {
        int index = first + row;
        if (index >= MAP_SOURCE_COUNT) break;
        float ry = list_y + row * (row_h + gap);
        bool selected = index == logic->mapping_focus;
        SDL_Color bg = selected ? color_rgba(49, 44, 39, 250) : color_rgba(18, 33, 53, 220);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 170) : color_rgba(41, 62, 90, 160);
        ui_round_outline(ui, x + 18.0f, ry, w - 40.0f, row_h, 8.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 18.0f, ry + 6.0f, 3.0f, row_h - 12.0f, 1.5f, PAL.accent);
        ui_text(ui, x + 34.0f, ry + 6.0f, 14.2f, selected ? PAL.text : color_rgba(208, 220, 236, 255),
                settings_source_label(index, en));
        ui_text(ui, x + 214.0f, ry + 5.0f, 14.0f, PAL.faint, ">");
        int target = settings_selected_mapping(scene->settings, index);
        SDL_Color target_color = target == J2ME_TARGET_NONE ? PAL.faint : (selected ? PAL.accent : PAL.accent_soft);
        ui_text(ui, x + 238.0f, ry + 6.0f, 14.2f, target_color, settings_target_label(target, en));
        if (target != J2ME_TARGET_NONE && default_mapping_value(index) == target) {
            ui_text_right(ui, x + w - 38.0f, ry + 8.0f, 9.5f, PAL.faint, text_zh_or_en(en, "默认", "default"));
        }
    }
    draw_scrollbar(ui, x + w - 26.0f, list_y + 2.0f, visible * (row_h + gap) - gap - 4.0f,
                   first, visible, MAP_SOURCE_COUNT);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "修改", "Edit") },
        { "X", text_zh_or_en(en, "恢复默认", "Reset") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 34.0f, hints, 4, 10.0f);
}

static void render_overlay_picker(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(446.0f, ui->vw - 44.0f);
    float h = 420.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 23.0f, y + 18.0f, 28.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 23.0f, y + 29.0f, 23.0f, PAL.text,
                 text_zh_or_en(en, "选择目标按键", "Choose target key"));
    char subtitle[160];
    snprintf(subtitle, sizeof(subtitle), "%s  →  %s",
             settings_source_label(logic->mapping_focus, en),
             settings_target_label(settings_selected_mapping(scene->settings, logic->mapping_focus), en));
    ui_text(ui, x + 24.0f, y + 62.0f, 11.5f, PAL.muted, subtitle);

    const int visible = 9;
    const float row_h = 31.0f, gap = 3.0f;
    float list_y = y + 83.0f;
    int first = logic_picker_visible_first(logic, visible);
    int assigned = settings_selected_mapping(scene->settings, logic->mapping_focus);
    for (int row = 0; row < visible; ++row) {
        int index = first + row;
        if (index >= J2ME_TARGET_CHOICE_COUNT) break;
        float ry = list_y + row * (row_h + gap);
        bool selected = index == logic->picker_focus;
        SDL_Color bg = selected ? color_rgba(49, 44, 39, 250) : color_rgba(18, 33, 53, 220);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 170) : color_rgba(41, 62, 90, 160);
        ui_round_outline(ui, x + 20.0f, ry, w - 44.0f, row_h, 8.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 6.0f, 3.0f, row_h - 12.0f, 1.5f, PAL.accent);
        SDL_Color label_color = index == J2ME_TARGET_NONE ? PAL.faint : (selected ? PAL.text : color_rgba(208, 220, 236, 255));
        ui_text(ui, x + 36.0f, ry + 6.0f, 14.2f, label_color, settings_target_label(index, en));
        if (assigned == index) {
            const char *current = text_zh_or_en(en, "当前", "current");
            float tw = ui_text_width(ui, 9.5f, current) + 14.0f;
            ui_round_rect(ui, x + w - 38.0f - tw, ry + 5.0f, tw, 20.0f, 6.0f, color_rgba(83, 216, 179, 26));
            ui_text(ui, x + w - 38.0f - tw + 7.0f, ry + 8.5f, 9.5f, PAL.mint, current);
        }
    }
    draw_scrollbar(ui, x + w - 26.0f, list_y + 2.0f, visible * (row_h + gap) - gap - 4.0f,
                   first, visible, J2ME_TARGET_CHOICE_COUNT);
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确定", "Apply") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 34.0f, hints, 3, 10.0f);
}

static void render_overlay_confirm(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(458.0f, ui->vw - 42.0f);
    float h = 274.0f;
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
    float tw = ui_text_width(ui, 12.0f, tag) + 24.0f;
    ui_round_rect(ui, x + 26.0f, y + 26.0f, tw, 28.0f, 8.0f, color_alpha(tag_color, 34));
    ui_text_bold(ui, x + 38.0f, y + 32.0f, 12.0f, tag_color, tag);
    ui_text_bold(ui, x + 26.0f, y + 72.0f, 24.0f, PAL.text, title);
    ui_wrapped(ui, x + 26.0f, y + 116.0f, w - 52.0f, 13.2f, PAL.muted, body, 22.0f, false, 0.0f);
    draw_hints_centered(ui, x + w * 0.5f, y + h - 38.0f, hints, 2, 11.0f);
}

static void render_overlay_directory(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const DirectoryBrowser *browser = scene->directory;
    float w = fminf(568.0f, ui->vw - 36.0f);
    float h = fminf(430.0f, ui->vh - 28.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    ui_round_rect(ui, x + 25.0f, y + 21.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 25.0f, y + 34.0f, 25.0f, PAL.text,
                 text_zh_or_en(en, "J2ME 目录设置", "J2ME directory"));
    overlay_tag(ui, x + w - 93.0f, y + 32.0f, "FOLDER");
    ui_text(ui, x + 26.0f, y + 70.0f, 10.5f, PAL.muted, text_zh_or_en(en, "当前浏览", "Browsing"));
    ui_text_ellipsis(ui, x + 26.0f, y + 84.0f, 14.5f, PAL.accent_soft, browser->current, w - 52.0f);
    char default_line[EASYJ2ME_MAX_PATH + 24];
    snprintf(default_line, sizeof(default_line), "%s%s",
             en ? "Default: " : "默认：", scene->default_data_root ? scene->default_data_root : "");
    ui_text_ellipsis(ui, x + 26.0f, y + 106.0f, 10.5f, PAL.faint, default_line, w - 52.0f);

    float rows_y = y + 130.0f, row_h = 35.0f, gap = 3.0f;
    int visible = 6;
    if (visible > browser->count) visible = browser->count;
    int first = logic->dir_focus - visible / 2;
    if (first < 0) first = 0;
    if (first + visible > browser->count) first = browser->count - visible;
    if (first < 0) first = 0;
    if (browser->count == 0) {
        ui_text(ui, x + 30.0f, rows_y + 10.0f, 13.0f, PAL.muted,
                browser->error[0] ? browser->error : text_zh_or_en(en, "没有可浏览的目录", "No directory to browse"));
    }
    for (int row = 0; row < visible; ++row) {
        int index = first + row;
        const DirectoryEntry *entry = &browser->entries[index];
        bool selected = logic->dir_focus == index;
        float ry = rows_y + row * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 250) : color_rgba(19, 34, 54, 232);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 22.0f, ry, w - 44.0f, row_h, 9.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 22.0f, ry + 8.0f, 3.0f, row_h - 16.0f, 1.5f, PAL.accent);
        char label[320];
        const char *text;
        if (entry->kind == DIRECTORY_ENTRY_APPLY) text = text_zh_or_en(en, "使用此目录", "Use this directory");
        else if (entry->kind == DIRECTORY_ENTRY_PARENT) text = text_zh_or_en(en, "上一级目录", "Parent folder");
        else if (entry->kind == DIRECTORY_ENTRY_DEFAULT) text = text_zh_or_en(en, "恢复默认目录", "Use the default directory");
        else {
            snprintf(label, sizeof(label), "%s%s", en ? "[DIR] " : "目录  ", entry->name);
            text = label;
        }
        ui_text_ellipsis(ui, x + 40.0f, ry + 8.0f, 13.0f, selected ? PAL.accent_soft : PAL.text, text, w - 86.0f);
        if (entry->kind == DIRECTORY_ENTRY_APPLY) {
            ui_text_right(ui, x + w - 31.0f, ry + 8.0f, 12.0f, selected ? PAL.accent : PAL.faint, "A");
        } else if (entry->kind == DIRECTORY_ENTRY_SUBDIR) {
            ui_text_right(ui, x + w - 31.0f, ry + 8.0f, 14.0f, selected ? PAL.accent : PAL.faint, ">");
        }
    }
    if (browser->count > 0) {
        char position[64];
        snprintf(position, sizeof(position), "%d / %d", logic->dir_focus + 1, browser->count);
        ui_text_right(ui, x + w - 26.0f, y + h - 53.0f, 10.0f, PAL.faint, position);
        ui_text(ui, x + 26.0f, y + h - 53.0f, 10.0f, PAL.faint,
                text_zh_or_en(en, "只显示文件夹；不会跟随符号链接", "Folders only; symlinks are not followed"));
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "进入 / 设定", "Open / apply") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 30.0f, hints, 3, 10.0f);
}

static void render_overlay_program_menu(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    float w = fminf(430.0f, ui->vw - 40.0f);
    float h = fminf(450.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 24.0f, y + 18.0f, 30.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 24.0f, y + 30.0f, 24.0f, PAL.text, text_zh_or_en(en, "游戏菜单", "Game menu"));
    ui_text_right(ui, x + w - 24.0f, y + 38.0f, 9.0f, PAL.faint, "Y");

    char subtitle[400];
    if (logic->program_focus >= 0 && programs && logic->program_focus < programs->count) {
        snprintf(subtitle, sizeof(subtitle), "%s%s",
                 program_is_favorite(scene->favorites, &programs->items[logic->program_focus])
                     ? text_zh_or_en(en, "[收藏] ", "[Favorite] ") : "",
                 programs->items[logic->program_focus].name);
    } else {
        snprintf(subtitle, sizeof(subtitle), "%s", text_zh_or_en(en, "没有可选的 J2ME 游戏", "No J2ME game selected"));
    }
    ui_text_ellipsis(ui, x + 25.0f, y + 68.0f, 12.0f, PAL.muted, subtitle, w - 50.0f);

    const char *labels_en[] = { "Add to favorites", "Remove from favorites", "Sort order", "Delete JAR", "Back" };
    const char *labels_zh[] = { "添加收藏", "取消收藏", "排列方式", "删除游戏", "返回" };
    const char *subs_en[] = { "Mark the focused game", "Unmark the focused game", "Name or size ordering",
                              "Delete the focused .jar file", "Close this menu" };
    const char *subs_zh[] = { "将当前游戏加入收藏", "从收藏中移除当前游戏", "按名称或大小排列",
                              "永久删除当前 JAR 文件", "关闭游戏菜单" };
    bool has_program = programs && programs->count > 0;
    float rows_y = y + 98.0f, row_h = 52.0f, gap = 6.0f;
    for (int i = 0; i < 5; ++i) {
        bool disabled = !has_program && (i == 0 || i == 1 || i == 3);
        bool selected = logic->program_menu_focus == i;
        float ry = rows_y + i * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 248) : color_rgba(19, 34, 54, 236);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 20.0f, ry, w - 40.0f, row_h, 10.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 10.0f, 3.0f, row_h - 20.0f, 1.5f, PAL.accent);
        ui_text_bold(ui, x + 40.0f, ry + 5.0f, 16.0f,
                     disabled ? PAL.faint : (selected ? PAL.accent_soft : PAL.text),
                     en ? labels_en[i] : labels_zh[i]);
        ui_text_ellipsis(ui, x + 40.0f, ry + 29.0f, 10.0f, disabled ? PAL.faint : PAL.muted,
                         en ? subs_en[i] : subs_zh[i], w - 92.0f);
        ui_text_right(ui, x + w - 32.0f, ry + 15.0f, 18.0f, selected && !disabled ? PAL.accent : PAL.faint, ">");
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 30.0f, hints, 3, 9.5f);
}

static void render_overlay_program_sort(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    float w = fminf(430.0f, ui->vw - 40.0f);
    float h = fminf(370.0f, ui->vh - 16.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_text_bold(ui, x + 24.0f, y + 28.0f, 24.0f, PAL.text, text_zh_or_en(en, "排列方式", "Sort order"));
    ui_text(ui, x + 25.0f, y + 68.0f, 11.5f, PAL.muted,
            text_zh_or_en(en, "选择游戏列表的排列顺序", "Choose how the game list is ordered"));
    float rows_y = y + 100.0f, row_h = 48.0f, gap = 6.0f;
    for (int i = 0; i < PROGRAM_SORT_COUNT; ++i) {
        bool selected = logic->program_sort_focus == i;
        float ry = rows_y + i * (row_h + gap);
        SDL_Color bg = selected ? color_rgba(52, 45, 38, 248) : color_rgba(19, 34, 54, 236);
        SDL_Color border = selected ? color_rgba(255, 184, 77, 190) : color_rgba(45, 68, 98, 220);
        ui_round_outline(ui, x + 20.0f, ry, w - 40.0f, row_h, 10.0f, border, bg);
        if (selected) ui_round_rect(ui, x + 20.0f, ry + 9.0f, 3.0f, row_h - 18.0f, 1.5f, PAL.accent);
        ui_text_bold(ui, x + 42.0f, ry + 12.0f, 17.0f, selected ? PAL.accent_soft : PAL.text, settings_sort_label(i, en));
        if (scene->settings->sort_mode == i) {
            ui_text_right(ui, x + w - 34.0f, ry + 15.0f, 10.5f, PAL.mint, en ? "current" : "当前");
        }
    }
    Hint hints[] = {
        { "十字键", text_zh_or_en(en, "选择", "Select") },
        { "A", text_zh_or_en(en, "确认", "Confirm") },
        { "B", text_zh_or_en(en, "返回", "Back") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 27.0f, hints, 3, 9.5f);
}

static void render_overlay_delete_program(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    const AppLogic *logic = scene->logic;
    const ProgramList *programs = scene->programs;
    float w = fminf(470.0f, ui->vw - 40.0f);
    float h = 228.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_text_bold(ui, x + 24.0f, y + 24.0f, 23.0f, PAL.text, text_zh_or_en(en, "删除 JAR 文件？", "Delete JAR file?"));
    if (programs && logic->program_focus >= 0 && logic->program_focus < programs->count) {
        ui_text_ellipsis(ui, x + 25.0f, y + 68.0f, 14.0f, PAL.accent_soft, programs->items[logic->program_focus].name, w - 50.0f);
    }
    ui_text(ui, x + 25.0f, y + 100.0f, 11.5f, PAL.muted,
            text_zh_or_en(en, "此操作会删除该文件，无法撤销。", "This deletes the file permanently."));
    Hint hints[] = {
        { "A", text_zh_or_en(en, "确认删除", "Delete") },
        { "B", text_zh_or_en(en, "取消", "Cancel") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 34.0f, hints, 2, 10.0f);
}

static void render_overlay_about(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    float w = fminf(560.0f, ui->vw - 36.0f);
    float h = fminf(436.0f, ui->vh - 20.0f);
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 20.0f);
    draw_logo(ui, x + 24.0f, y + 22.0f, 44.0f);
    ui_text_bold(ui, x + 80.0f, y + 24.0f, 25.0f, PAL.text, "EasyJ2me");
    char version[80];
    snprintf(version, sizeof(version), "v%s  ·  FreeJ2ME core", scene->version ? scene->version : "1.0.0");
    ui_text(ui, x + 81.0f, y + 55.0f, 11.0f, PAL.faint, version);
    overlay_tag(ui, x + w - 86.0f, y + 30.0f, "ABOUT");

    const char *lines_en[] = {
        "A button-first J2ME (MIDP 2.0 / CLDC) game player for Gizlet OS.",
        "The emulator core is FreeJ2ME (GPL-3.0); games run on the Java 8 runtime bundled with this app.",
        "Copy .jar games into the J2ME directory (default /home/j2me) or pick another folder in the menu.",
        "SELECT opens this menu at any time; START asks to return home; A/B confirm and go back.",
        "The bundled Magic Bean Saga is an original demo built for this project.",
        "Credits: FreeJ2ME by Recompile and Hex; Gizlet OS by Gizlet; UI modelled on EasyMrp."
    };
    const char *lines_zh[] = {
        "Gizlet OS 上按键优先的 J2ME（MIDP 2.0 / CLDC）游戏播放器。",
        "模拟器核心为 FreeJ2ME（GPL-3.0）；游戏运行在本应用内置的 Java 8 运行时上。",
        "把 .jar 游戏放入 J2ME 目录（默认 /home/j2me），或在菜单中选择其他文件夹。",
        "SELECT 随时打开本菜单，START 询问是否返回主页，A/B 确认与返回。",
        "内置的《豆豆大冒险》是为本项目原创的示例游戏。",
        "致谢：FreeJ2ME 作者 Recompile 与 Hex；Gizlet OS；界面参考 EasyMrp。"
    };
    float ty = y + 92.0f;
    for (int i = 0; i < 6; ++i) {
        ui_circle(ui, x + 30.0f, ty + 9.0f, 2.4f, PAL.accent);
        ty = ui_wrapped(ui, x + 42.0f, ty, w - 70.0f, 12.0f, PAL.muted, en ? lines_en[i] : lines_zh[i], 20.0f, false, 0.0f) + 6.0f;
    }
    if (scene->runtime_ready) {
        ui_text(ui, x + 26.0f, y + h - 58.0f, 10.5f, PAL.mint,
                text_zh_or_en(en, "Runtime: bundled Java 8 ready", "运行时：内置 Java 8 已就绪"));
    } else {
        char broken[360];
        snprintf(broken, sizeof(broken), "%s%s", text_zh_or_en(en, "Runtime missing: ", "运行时缺失："),
                 scene->runtime_error ? scene->runtime_error : "");
        ui_text_ellipsis(ui, x + 26.0f, y + h - 58.0f, 10.5f, PAL.rose, broken, w - 52.0f);
    }
    Hint hints[] = {
        { "B", text_zh_or_en(en, "返回", "Back") },
        { "SELECT", text_zh_or_en(en, "菜单", "Menu") },
    };
    draw_hints_centered(ui, x + w * 0.5f, y + h - 30.0f, hints, 2, 10.0f);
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
        default: break;
    }
}

static void render_toast(J2meUi *ui, const UiScene *scene)
{
    if (!scene->toast || !scene->toast[0] || !scene->toast_visible) return;
    float tw = ui_text_width(ui, 12.0f, scene->toast) + 34.0f;
    if (tw > ui->vw - 40.0f) tw = ui->vw - 40.0f;
    float x = (ui->vw - tw) * 0.5f;
    float y = ui->vh - 92.0f;
    ui_round_outline(ui, x, y, tw, 34.0f, 12.0f, color_rgba(255, 184, 77, 150), color_rgba(12, 25, 42, 248));
    ui_text_ellipsis(ui, x + 17.0f, y + 8.0f, 12.0f, PAL.accent_soft, scene->toast, tw - 34.0f);
}

void ui_draw_loading(J2meUi *ui, const UiScene *scene)
{
    bool en = ui->english;
    fill_px(ui, 0, 0, ui->width, ui->height, color_rgba(4, 9, 17, 190));
    float w = fminf(470.0f, ui->vw - 40.0f);
    float h = 204.0f;
    float x = (ui->vw - w) * 0.5f, y = (ui->vh - h) * 0.5f;
    overlay_panel(ui, x, y, w, h, 18.0f);
    ui_round_rect(ui, x + 24.0f, y + 20.0f, 34.0f, 4.0f, 2.0f, PAL.accent);
    ui_text_bold(ui, x + 24.0f, y + 34.0f, 24.0f, PAL.text,
                 text_zh_or_en(en, "正在启动游戏…", "Starting game…"));
    ui_text_ellipsis(ui, x + 25.0f, y + 79.0f, 14.0f, PAL.accent_soft,
                     scene->starting_name ? scene->starting_name : "", w - 50.0f);
    ui_text(ui, x + 25.0f, y + 110.0f, 11.5f, PAL.muted,
            text_zh_or_en(en, "正在启动内置 Java 运行时…", "Starting the bundled Java runtime…"));
    float bar_w = w - 50.0f;
    ui_round_rect(ui, x + 25.0f, y + 148.0f, bar_w, 7.0f, 3.5f, color_rgba(27, 48, 73, 255));
    ui_round_rect(ui, x + 25.0f, y + 148.0f, bar_w * 0.68f, 7.0f, 3.5f, PAL.accent);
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
        draw_game_screen(ui, scene);
    } else {
        render_library(ui, scene);
    }
    if ((scene->logic && scene->logic->overlay != OVERLAY_NONE) || scene->about_overlay) ui_draw_overlay(ui, scene);
    if (scene->starting_program) ui_draw_loading(ui, scene);
    render_toast(ui, scene);
}

void ui_shutdown(J2meUi *ui)
{
    if (ui->app_icon) {
        SDL_DestroyTexture((SDL_Texture *)ui->app_icon);
        ui->app_icon = NULL;
    }
    ui_clear_text_cache(ui);
    free(g_font.data);
    memset(&g_font, 0, sizeof(g_font));
    ui->font_ready = false;
}
