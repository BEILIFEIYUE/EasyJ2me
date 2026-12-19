#include "port.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

size_t u8_decode(const char *s, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    if (!p || !*p) { *cp = 0; return 0; }
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0 && p[1]) { *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F); return 2; }
    if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return 3;
    }
    if ((p[0] & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
        *cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
              ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        return 4;
    }
    *cp = '?';
    return 1;
}

size_t u8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

size_t u8_advance(const char *s, size_t count)
{
    size_t used = 0;
    size_t chars = 0;
    while (s[used] && chars < count) {
        uint32_t cp;
        used += u8_decode(s + used, &cp);
        chars++;
    }
    return used;
}

void u8_truncate(const char *in, char *out, size_t out_size, size_t max_chars)
{
    if (out_size == 0) return;
    if (!in) { out[0] = '\0'; return; }
    size_t used = u8_advance(in, max_chars);
    if (used >= out_size) used = out_size - 1;
    memcpy(out, in, used);
    out[used] = '\0';
}

const char *u8_ellipsis(void)
{
    return "\xE2\x80\xA6";
}

size_t str_lower_copy(const char *in, char *out, size_t out_size)
{
    size_t n = 0;
    if (out_size == 0) return 0;
    while (in && in[n] && n + 1 < out_size) {
        unsigned char c = (unsigned char)in[n];
        out[n] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
        n++;
    }
    out[n] = '\0';
    return n;
}

void native_to_utf8(const char *name, char *out, size_t out_size)
{
    if (out_size == 0) return;
#ifdef _WIN32
    int wide_length = MultiByteToWideChar(CP_ACP, 0, name, -1, NULL, 0);
    if (wide_length > 0) {
        wchar_t *wide = (wchar_t *)malloc((size_t)wide_length * sizeof(wchar_t));
        if (wide) {
            if (MultiByteToWideChar(CP_ACP, 0, name, -1, wide, wide_length) > 0 &&
                WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)out_size, NULL, NULL) > 0) {
                free(wide);
                return;
            }
            free(wide);
        }
    }
#endif
    snprintf(out, out_size, "%s", name);
}
