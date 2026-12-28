#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "internal.h"

/* ---- strbuf ---- */

void sb_init(strbuf *b) { b->s = NULL; b->n = b->cap = 0; }
void sb_free(strbuf *b) { free(b->s); sb_init(b); }

static void sb_grow(strbuf *b, size_t add)
{
    if (b->n + add + 1 > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 64;
        while (c < b->n + add + 1) c *= 2;
        b->s = realloc(b->s, c);
        b->cap = c;
    }
}

void sb_putn(strbuf *b, const char *s, size_t n)
{
    sb_grow(b, n);
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void sb_puts(strbuf *b, const char *s) { sb_putn(b, s, strlen(s)); }
void sb_putc(strbuf *b, char c) { sb_putn(b, &c, 1); }

void sb_putcp(strbuf *b, uint32_t cp)
{
    char t[4];
    int n = utf8_encode(cp, t);
    sb_putn(b, t, (size_t)n);
}

void sb_printf(strbuf *b, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (k < 0) return;
    if ((size_t)k >= sizeof tmp) k = (int)sizeof tmp - 1;
    sb_putn(b, tmp, (size_t)k);
}

void sb_word(strbuf *b, const char *w)
{
    if (!*w) return;
    if (b->n && b->s[b->n - 1] != ' ') sb_putc(b, ' ');
    sb_puts(b, w);
}

/* ---- utf-8 ---- */

int utf8_encode(uint32_t c, char *o)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) {
        o[0] = (char)(0xC0 | (c >> 6));
        o[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        o[0] = (char)(0xE0 | (c >> 12));
        o[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        o[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (c >> 18));
    o[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((c >> 6) & 0x3F));
    o[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

size_t utf8_to_cps(const char *str, size_t len, uint32_t **out)
{
    const unsigned char *s = (const unsigned char *)str;
    uint32_t *v = malloc((len + 1) * sizeof *v);
    size_t i = 0, n = 0;
    while (i < len) {
        unsigned c = s[i];
        uint32_t cp;
        int extra;
        if (c < 0x80)      { cp = c; extra = 0; }
        else if (c < 0xC0) { cp = 0xFFFD; extra = 0; }
        else if (c < 0xE0) { cp = c & 0x1F; extra = 1; }
        else if (c < 0xF0) { cp = c & 0x0F; extra = 2; }
        else               { cp = c & 0x07; extra = 3; }
        i++;
        for (int k = 0; k < extra; k++) {
            if (i >= len || (s[i] & 0xC0) != 0x80) { cp = 0xFFFD; break; }
            cp = (cp << 6) | (s[i] & 0x3F);
            i++;
        }
        v[n++] = cp;
    }
    v[n] = 0;
    *out = v;
    return n;
}

/* ---- classes de caracteres (latim) ---- */

int uc_isupper(uint32_t c)
{
    if (c >= 'A' && c <= 'Z') return 1;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return 1;
    if (c == 0x178) return 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) == 1;
    if (c >= 0x100 && c <= 0x17F) return (c & 1) == 0 && c != 0x138;
    return 0;
}

uint32_t uc_lower(uint32_t c)
{
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
    if (c == 0x178) return 0xFF;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c + 1 : c;
    if (c >= 0x100 && c <= 0x17F && (c & 1) == 0 && c != 0x138) return c + 1;
    return c;
}

int uc_isalpha(uint32_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return 1;
    if (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) return 1;
    return 0;
}

int uc_isdigit(uint32_t c) { return c >= '0' && c <= '9'; }

int uc_isspace(uint32_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v' || c == 0xA0 || c == 0x2028 || c == 0x2029 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000;
}

/* ---- vetores ---- */

void pv_push(phvec *p, const char *s, int stress)
{
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 64;
        p->v = realloc(p->v, (size_t)p->cap * sizeof *p->v);
    }
    ph_t *x = &p->v[p->n++];
    memset(x, 0, sizeof *x);
    strncpy(x->s, s, sizeof x->s - 1);
    x->stress = (unsigned char)(stress == 2 ? 2 : stress ? 1 : 0);   /* 2: tônica secundária (inglês) */
}

void pv_free(phvec *p) { free(p->v); p->v = NULL; p->n = p->cap = 0; }

void items_free(itemvec *v)
{
    for (int i = 0; i < v->n; i++) free(v->v[i].text);
    free(v->v);
    v->v = NULL;
    v->n = v->cap = 0;
}
