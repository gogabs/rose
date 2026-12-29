/*
 * Normalização do inglês: texto UTF-8 -> palavras (minúsculas) e pausas.
 *
 * Mesmo princípio do português: formato ambíguo só é interpretado com pista
 * no texto. 1999 vira ano depois de "in", "since", "year"...; 10:30 vira
 * hora depois de "at", "from"... ou antes de am/pm; 12/10/2026 fica literal.
 * Siglas soltas nunca viram unidade: "cm", "MG" e afins só são unidade logo
 * depois de um número e na grafia certa (5 cm, 2 GB).
 */
#include <stdlib.h>
#include <string.h>
#include "internal.h"

/* ---------------------------------------------------------------- números */

static const char *ONES[20] = {
    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
    "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen",
    "seventeen", "eighteen", "nineteen"
};
static const char *TENS[10] = {
    "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"
};

static void group_en(int g, strbuf *o)
{
    if (g >= 100) { sb_word(o, ONES[g / 100]); sb_word(o, "hundred"); g %= 100; }
    if (!g) return;
    if (g < 20) sb_word(o, ONES[g]);
    else { sb_word(o, TENS[g / 10]); if (g % 10) sb_word(o, ONES[g % 10]); }
}

void num_en_cardinal(uint64_t n, strbuf *o)
{
    static const char *SC[] = { "", "thousand", "million", "billion", "trillion", "quadrillion", "quintillion" };
    if (n == 0) { sb_word(o, "zero"); return; }
    int g[7], ng = 0;
    while (n && ng < 7) { g[ng++] = (int)(n % 1000); n /= 1000; }
    for (int k = ng - 1; k >= 0; k--) {
        if (!g[k]) continue;
        group_en(g[k], o);
        if (k) sb_word(o, SC[k]);
    }
}

/* última palavra do cardinal -> ordinal: twenty one -> twenty first */
void num_en_ordinal(uint64_t n, strbuf *o)
{
    static const struct { const char *c, *o; } IRR[] = {
        { "one", "first" }, { "two", "second" }, { "three", "third" }, { "five", "fifth" },
        { "eight", "eighth" }, { "nine", "ninth" }, { "twelve", "twelfth" },
    };
    strbuf t;
    sb_init(&t);
    num_en_cardinal(n, &t);
    char *last = strrchr(t.s, ' ');
    if (last) { *last++ = 0; sb_word(o, t.s); }
    else last = t.s;
    char ow[48];
    size_t l = strlen(last);
    int done = 0;
    for (size_t k = 0; k < sizeof IRR / sizeof *IRR && !done; k++)
        if (!strcmp(last, IRR[k].c)) { strcpy(ow, IRR[k].o); done = 1; }
    if (!done && l < 40) {
        if (l && last[l - 1] == 'y') { memcpy(ow, last, l - 1); strcpy(ow + l - 1, "ieth"); }
        else { memcpy(ow, last, l); strcpy(ow + l, "th"); }
    }
    sb_word(o, ow);
    sb_free(&t);
}
/* ano: 1999 nineteen ninety nine, 1905 nineteen oh five, 2005 two thousand five */
static void say_year(uint64_t y, strbuf *o)
{
    int hi = (int)(y / 100), lo = (int)(y % 100);
    if (y >= 2000 && y <= 2009) { num_en_cardinal(y, o); return; }
    if (hi % 10 == 0 && lo == 0) { num_en_cardinal(y, o); return; }   /* 1000, 2000 */
    group_en(hi, o);
    if (lo == 0) sb_word(o, "hundred");
    else if (lo < 10) { sb_word(o, "oh"); sb_word(o, ONES[lo]); }
    else group_en(lo, o);
}

/* ---------------------------------------------------------------- itens */

static char *xstrdup(const char *s)
{
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

static void push_item(itemvec *o, int type, const char *text, int brk)
{
    if (o->n == o->cap) {
        o->cap = o->cap ? o->cap * 2 : 64;
        o->v = realloc(o->v, (size_t)o->cap * sizeof *o->v);
    }
    o->v[o->n].type = type;
    o->v[o->n].text = text ? xstrdup(text) : NULL;
    o->v[o->n].brk = brk;
    o->n++;
}

static void emit_words(itemvec *o, const char *text)
{
    const char *p = text;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *e = p;
        while (*e && *e != ' ') e++;
        char tmp[256];
        size_t n = (size_t)(e - p);
        if (n >= sizeof tmp) n = sizeof tmp - 1;
        memcpy(tmp, p, n);
        tmp[n] = 0;
        push_item(o, IT_WORD, tmp, 0);
        p = e;
    }
}

static void emit_sb(itemvec *o, strbuf *b)
{
    if (b->n) emit_words(o, b->s);
    b->n = 0;
    if (b->s) b->s[0] = 0;
}

static void emit_break(itemvec *o, int brk)
{
    if (brk == BRK_NONE || o->n == 0) return;
    item *last = &o->v[o->n - 1];
    if (last->type == IT_BREAK) {
        if (brk > last->brk) last->brk = brk;
        return;
    }
    push_item(o, IT_BREAK, NULL, brk);
}

static int isalnum_cp(uint32_t c) { return uc_isalpha(c) || uc_isdigit(c); }
static int is_apos(uint32_t c) { return c == '\'' || c == 0x2019; }

static const char *prevw(const itemvec *o, int k)
{
    for (int i = o->n - 1; i >= 0; i--) {
        if (o->v[i].type == IT_BREAK) return NULL;
        if (k-- == 0) return o->v[i].text;
    }
    return NULL;
}

static int in_list(const char *w, const char *const *l)
{
    if (!w) return 0;
    for (; *l; l++) if (!strcmp(w, *l)) return 1;
    return 0;
}

/* palavra ASCII minúscula que começa em c[k] (pula espaços); *end = fim */
static int word_after(const uint32_t *c, int n, int k, char *w, int wl, int *end)
{
    while (k < n && c[k] == ' ') k++;
    int s = k, m = 0;
    while (k < n && (uc_isalpha(c[k]) || (c[k] == '.' && k > s && k + 1 < n && uc_isalpha(c[k + 1])))) k++;
    if (k < n && c[k] == '.' && k > s) k++;   /* a.m. */
    if (k == s) return 0;
    for (int q = s; q < k && m < wl - 1; q++) {
        uint32_t lc = uc_lower(c[q]);
        if (lc >= 128) return 0;
        if (lc != '.') w[m++] = (char)lc;
    }
    w[m] = 0;
    *end = k;
    return 1;
}

/* ---------------------------------------------------------------- letras */

static void spell(itemvec *o, const uint32_t *c, int n)
{
    for (int i = 0; i < n; i++) {
        uint32_t l = uc_lower(c[i]);
        if (l >= 0xE0 && l <= 0xE5) l = 'a';
        else if (l >= 0xE8 && l <= 0xEB) l = 'e';
        else if (l >= 0xEC && l <= 0xEF) l = 'i';
        else if (l >= 0xF2 && l <= 0xF6) l = 'o';
        else if (l >= 0xF9 && l <= 0xFC) l = 'u';
        else if (l == 0xE7) l = 'c';
        else if (l == 0xF1) l = 'n';
        if (l >= 'a' && l <= 'z') {
            char t[3] = { (char)l, '_', 0 };
            push_item(o, IT_WORD, t, 0);
        } else if (uc_isdigit(l)) {
            push_item(o, IT_WORD, ONES[l - '0'], 0);
        }
    }
}

static int lvow(uint32_t c) { c = uc_lower(c); return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y'; }

/* sigla em maiúsculas que se lê como palavra (NASA, NATO, JSON)? */
static int pronounceable(const uint32_t *c, int n)
{
    int hasv = 0, hasc = 0, run = 0;
    for (int k = 0; k < n; k++) {
        if (lvow(c[k])) { hasv = 1; run = 0; }
        else { hasc = 1; if (++run > 2) return 0; }
    }
    if (!hasv || !hasc) return 0;
    if (!lvow(c[0]) && n > 1 && !lvow(c[1])) {
        /* começo com duas consoantes só se for encontro do inglês */
        uint32_t a = uc_lower(c[0]), b = uc_lower(c[1]);
        static const char *OK2[] = { "bl", "br", "cl", "cr", "dr", "fl", "fr", "gl", "gr", "pl", "pr", "sc", "sk",
                                     "sl", "sm", "sn", "sp", "st", "sw", "tr", "tw", "th", "sh", "ch", "wh", "ph", NULL };
        char t[3] = { (char)a, (char)b, 0 };
        if (a >= 128 || b >= 128 || !in_list(t, OK2)) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- contexto */

static const char *const MONTHS[] = {
    "january", "february", "march", "april", "may", "june", "july", "august",
    "september", "october", "november", "december", NULL
};
static const char *const YEAR_BEFORE[] = {
    "in", "since", "until", "till", "by", "from", "year", "years", "of", "during",
    "before", "after", "around", "circa", "early", "late", "mid", "between", "summer",
    "winter", "spring", "fall", "autumn", NULL
};
static const char *const TIME_BEFORE[] = {
    "at", "from", "until", "till", "by", "around", "about", "before", "after", "between", "to", NULL
};
static int is_ampm(const char *w)
{
    return !strcmp(w, "am") || !strcmp(w, "pm");
}

/* ---------------------------------------------------------------- unidades */

static const struct { const char *sym, *one, *many; } UNITS[] = {
    { "km/h", "kilometer per hour", "kilometers per hour" },
    { "mph", "mile per hour", "miles per hour" },
    { "\xC2\xB0" "C", "degree celsius", "degrees celsius" },
    { "\xC2\xB0" "F", "degree fahrenheit", "degrees fahrenheit" },
    { "\xC2\xB0", "degree", "degrees" },
    { "km", "kilometer", "kilometers" },
    { "cm", "centimeter", "centimeters" },
    { "mm", "millimeter", "millimeters" },
    { "m\xC2\xB2", "square meter", "square meters" },
    { "m", "meter", "meters" },
    { "kg", "kilogram", "kilograms" },
    { "mg", "milligram", "milligrams" },
    { "g", "gram", "grams" },
    { "lbs", "pound", "pounds" },
    { "lb", "pound", "pounds" },
    { "oz", "ounce", "ounces" },
    { "ft", "foot", "feet" },
    { "ml", "milliliter", "milliliters" },
    { "mL", "milliliter", "milliliters" },
    { "L", "liter", "liters" },
    { "ms", "millisecond", "milliseconds" },
    { "TB", "terabyte", "terabytes" },
    { "GB", "gigabyte", "gigabytes" },
    { "MB", "megabyte", "megabytes" },
    { "KB", "kilobyte", "kilobytes" },
    { "kB", "kilobyte", "kilobytes" },
    { "GHz", "gigahertz", "gigahertz" },
    { "MHz", "megahertz", "megahertz" },
    { "kHz", "kilohertz", "kilohertz" },
    { "Hz", "hertz", "hertz" },
};

static int unit_at(const uint32_t *c, int n, int k, int *len, const char **one, const char **many)
{
    for (size_t u = 0; u < sizeof UNITS / sizeof *UNITS; u++) {
        uint32_t *sc;
        int sl = (int)utf8_to_cps(UNITS[u].sym, strlen(UNITS[u].sym), &sc);
        int ok = k + sl <= n;
        for (int q = 0; ok && q < sl; q++) if (c[k + q] != sc[q]) ok = 0;
        free(sc);
        if (!ok) continue;
        if (k + sl < n && isalnum_cp(c[k + sl])) continue;
        *len = sl; *one = UNITS[u].one; *many = UNITS[u].many;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- números */

enum { CUR_NONE, CUR_USD, CUR_EUR, CUR_GBP };

static uint64_t to_u64(const uint32_t *d, int n)
{
    uint64_t v = 0;
    for (int i = 0; i < n; i++) if (uc_isdigit(d[i])) v = v * 10 + (d[i] - '0');
    return v;
}

static void say_digits(strbuf *b, const uint32_t *d, int n)
{
    for (int i = 0; i < n; i++) if (uc_isdigit(d[i])) sb_word(b, ONES[d[i] - '0']);
}

static void say_int(strbuf *b, const uint32_t *d, int n)
{
    if (n > 15 || (n > 1 && d[0] == '0')) say_digits(b, d, n);
    else num_en_cardinal(to_u64(d, n), b);
}

static void say_money(strbuf *b, int cur, uint64_t ip, int has_c, uint64_t cents)
{
    static const char *one[] = { "", "dollar", "euro", "pound" }, *many[] = { "", "dollars", "euros", "pounds" };
    if (ip || !(has_c && cents)) {
        num_en_cardinal(ip, b);
        sb_word(b, ip == 1 ? one[cur] : many[cur]);
    }
    if (has_c && cents) {
        if (ip) sb_word(b, "and");
        num_en_cardinal(cents, b);
        sb_word(b, cur == CUR_GBP ? (cents == 1 ? "penny" : "pence") : (cents == 1 ? "cent" : "cents"));
    }
}

static int parse_number(const uint32_t *c, int n, int i, int *cur, itemvec *o)
{
    strbuf b;
    sb_init(&b);
    /* parte inteira com vírgulas de milhar (1,234,567) */
    int j = i;
    while (j < n && uc_isdigit(c[j])) j++;
    int int_ok = 1;
    if (j < n && c[j] == ',' && j - i <= 3) {
        int k = j;
        while (k + 3 < n + 1 && k < n && c[k] == ',' && k + 3 <= n &&
               uc_isdigit(c[k + 1]) && uc_isdigit(c[k + 2]) && uc_isdigit(c[k + 3]) &&
               !(k + 4 < n && uc_isdigit(c[k + 4])))
            k += 4;
        if (k > j) j = k;
    }
    uint32_t dg[64];
    int nd = 0;
    for (int k = i; k < j && nd < 64; k++) if (uc_isdigit(c[k])) dg[nd++] = c[k];

    /* hora: 10:30 (só com pista) */
    if (j + 2 < n && c[j] == ':' && uc_isdigit(c[j + 1]) && uc_isdigit(c[j + 2]) &&
        !(j + 3 < n && uc_isdigit(c[j + 3])) && nd <= 2) {
        uint64_t h = to_u64(dg, nd), m = to_u64(c + j + 1, 2);
        char w[8];
        int we = j + 3, ap = word_after(c, n, j + 3, w, sizeof w, &we) && is_ampm(w);
        if (h < 24 && m < 60 && (ap || in_list(prevw(o, 0), TIME_BEFORE))) {
            num_en_cardinal(h, &b);
            if (m == 0) { if (!ap) sb_word(&b, "o'clock"); }
            else if (m < 10) { sb_word(&b, "oh"); num_en_cardinal(m, &b); }
            else num_en_cardinal(m, &b);
            if (ap) { sb_word(&b, w[0] == 'a' ? "a_" : "p_"); sb_word(&b, "m_"); }
            emit_sb(o, &b);
            sb_free(&b);
            return ap ? we : j + 3;
        }
    }
    /* 10am, 5 pm */
    if (nd <= 2 && int_ok) {
        char w[8];
        int we;
        if (word_after(c, n, j, w, sizeof w, &we) && is_ampm(w) && to_u64(dg, nd) >= 1 && to_u64(dg, nd) <= 12) {
            num_en_cardinal(to_u64(dg, nd), &b);
            sb_word(&b, w[0] == 'a' ? "a_" : "p_");
            sb_word(&b, "m_");
            emit_sb(o, &b);
            sb_free(&b);
            return we;
        }
    }
    /* outros com dois pontos ou barra: literal */
    if (j + 1 < n && (c[j] == ':' || c[j] == '/') && uc_isdigit(c[j + 1])) {
        say_int(&b, dg, nd);
        int k = j;
        while (k + 1 < n && (c[k] == ':' || c[k] == '/') && uc_isdigit(c[k + 1])) {
            sb_word(&b, c[k] == ':' ? "colon" : "slash");
            int s = ++k;
            while (k < n && uc_isdigit(c[k])) k++;
            say_int(&b, c + s, k - s);
        }
        emit_sb(o, &b);
        sb_free(&b);
        return k;
    }
    /* 192.168.0.1 */
    {
        int k = j, dots = 0;
        while (k + 1 < n && c[k] == '.' && uc_isdigit(c[k + 1])) {
            dots++;
            k++;
            while (k < n && uc_isdigit(c[k])) k++;
        }
        if (dots >= 2) {
            say_int(&b, dg, nd);
            int q = j;
            while (q + 1 < n && c[q] == '.' && uc_isdigit(c[q + 1])) {
                sb_word(&b, "dot");
                int s = ++q;
                while (q < n && uc_isdigit(c[q])) q++;
                say_int(&b, c + s, q - s);
            }
            emit_sb(o, &b);
            sb_free(&b);
            return q;
        }
    }
    /* decimal */
    int fs = -1, fl = 0;
    if (j + 1 < n && c[j] == '.' && uc_isdigit(c[j + 1])) {
        fs = j + 1;
        int k = fs;
        while (k < n && uc_isdigit(c[k])) k++;
        fl = k - fs;
        j = k;
    }

    if (*cur != CUR_NONE) {
        int has_c = fs >= 0 && fl <= 2;
        uint64_t cents = has_c ? to_u64(c + fs, fl) * (fl == 1 ? 10 : 1) : 0;
        if (fs >= 0 && fl > 2) {
            say_int(&b, dg, nd);
            sb_word(&b, "point");
            say_digits(&b, c + fs, fl);
            static const char *many[] = { "", "dollars", "euros", "pounds" };
            sb_word(&b, many[*cur]);
        } else {
            uint64_t ip = to_u64(dg, nd);
            /* $5 million */
            char w[16];
            int we;
            if (!has_c && word_after(c, n, j, w, sizeof w, &we) &&
                (!strcmp(w, "million") || !strcmp(w, "billion") || !strcmp(w, "trillion") || !strcmp(w, "thousand"))) {
                num_en_cardinal(ip, &b);
                sb_word(&b, w);
                static const char *many[] = { "", "dollars", "euros", "pounds" };
                sb_word(&b, many[*cur]);
                j = we;
            } else say_money(&b, *cur, ip, has_c, cents);
        }
        *cur = CUR_NONE;
        emit_sb(o, &b);
        sb_free(&b);
        return j;
    }

    /* ordinal: 1st, 22nd, 3rd, 4th */
    if (fs < 0 && j + 1 < n) {
        uint32_t a = uc_lower(c[j]), z = uc_lower(c[j + 1]);
        int ord = (a == 's' && z == 't') || (a == 'n' && z == 'd') || (a == 'r' && z == 'd') || (a == 't' && z == 'h');
        if (ord && !(j + 2 < n && uc_isalpha(c[j + 2]))) {
            num_en_ordinal(to_u64(dg, nd), &b);
            emit_sb(o, &b);
            sb_free(&b);
            return j + 2;
        }
    }
    /* década: 1990s, '90s */
    if (fs < 0 && nd == 4 && j < n && c[j] == 's' && !(j + 1 < n && uc_isalpha(c[j + 1])) && dg[3] == '0') {
        uint64_t y = to_u64(dg, nd);
        strbuf t;
        sb_init(&t);
        say_year(y, &t);
        /* última palavra no plural: nineties, hundreds, thousands */
        char *last = strrchr(t.s, ' ');
        last = last ? last + 1 : t.s;
        size_t L = strlen(last);
        sb_putn(&b, t.s, (size_t)(last - t.s));
        if (last[L - 1] == 'y') { sb_putn(&b, last, L - 1); sb_puts(&b, "ies"); }
        else { sb_puts(&b, last); sb_puts(&b, "s"); }
        sb_free(&t);
        emit_sb(o, &b);
        sb_free(&b);
        return j + 1;
    }
    /* ano, só com pista: in 1999, since 2010, May 1990 */
    if (fs < 0 && nd == 4 && j - i == 4) {
        uint64_t y = to_u64(dg, nd);
        const char *p0 = prevw(o, 0);
        int ctx = in_list(p0, YEAR_BEFORE) || in_list(p0, MONTHS);
        /* "May 5, 1990": número de dia + vírgula antes */
        if (!ctx && o->n >= 3 && o->v[o->n - 1].type == IT_BREAK && o->v[o->n - 1].brk == BRK_COMMA) ctx = 1;
        if (ctx && y >= 1100 && y <= 2099) {
            say_year(y, &b);
            emit_sb(o, &b);
            sb_free(&b);
            return j;
        }
    }
    /* dia depois do mês: December 22 -> December twenty second */
    if (fs < 0 && nd <= 2 && in_list(prevw(o, 0), MONTHS)) {
        uint64_t dd = to_u64(dg, nd);
        if (dd >= 1 && dd <= 31) {
            num_en_ordinal(dd, &b);
            emit_sb(o, &b);
            sb_free(&b);
            return j;
        }
    }

    say_int(&b, dg, nd);
    if (fs >= 0) { sb_word(&b, "point"); say_digits(&b, c + fs, fl); }
    int k = j;
    if (k < n && c[k] == ' ') k++;
    if (k < n && c[k] == '%') {
        sb_word(&b, "percent");
        j = k + 1;
    } else {
        int ul;
        const char *u1, *un;
        if (unit_at(c, n, k, &ul, &u1, &un)) {
            sb_word(&b, (fs < 0 && to_u64(dg, nd) == 1) ? u1 : un);
            j = k + ul;
        }
    }
    emit_sb(o, &b);
    sb_free(&b);
    return j;
}

/* ---------------------------------------------------------------- palavras */

static int parse_word(const rose_data *d, const uint32_t *c, int n, int i, int *cur, itemvec *o)
{
    int j = i;
    while (j < n && (uc_isalpha(c[j]) || (is_apos(c[j]) && j + 1 < n && uc_isalpha(c[j + 1]) && j > i))) j++;
    /* posse no plural: the boys' room */
    if (j < n && is_apos(c[j]) && j > i && uc_lower(c[j - 1]) == 's' && !(j + 1 < n && uc_isalpha(c[j + 1]))) j++;
    int len = j - i;

    strbuf w;
    sb_init(&w);
    int allupper = 1, nlet = 0;
    for (int k = i; k < j; k++) {
        if (uc_isalpha(c[k])) { nlet++; if (!uc_isupper(c[k])) allupper = 0; }
        sb_putcp(&w, is_apos(c[k]) ? '\'' : uc_lower(c[k]));
    }

    /* e.g., i.e., a.m., U.S.A.: letras soltas com pontos */
    if (len == 1 && j + 1 < n && c[j] == '.' && uc_isalpha(c[j + 1]) && (j + 2 >= n || !uc_isalpha(c[j + 2]))) {
        int k = j, nl = 1;
        uint32_t L[16];
        L[0] = c[i];
        while (k + 1 < n && c[k] == '.' && uc_isalpha(c[k + 1]) && (k + 2 >= n || !uc_isalpha(c[k + 2])) && nl < 16) {
            L[nl++] = c[k + 1];
            k += 2;
        }
        if (k < n && c[k] == '.') k++;
        char key[40];
        int m = 0;
        for (int q = 0; q < nl && m < 36; q++) { key[m++] = (char)uc_lower(L[q]); key[m++] = '.'; }
        key[m] = 0;
        const char *v = kv_find(d->abbr, d->nabbr, key);
        if (v) emit_words(o, v);
        else spell(o, L, nl);
        sb_free(&w);
        return k;
    }

    /* $ depois de US: US$ 5 */
    if (j < n && c[j] == '$' && !strcmp(w.s, "us")) {
        int k = j + 1;
        if (k < n && c[k] == ' ') k++;
        if (k < n && uc_isdigit(c[k])) { *cur = CUR_USD; sb_free(&w); return j + 1; }
    }

    /* abreviação com ponto: Mr., Dr., etc. */
    if (j < n && c[j] == '.') {
        strbuf key;
        sb_init(&key);
        sb_puts(&key, w.s);
        sb_putc(&key, '.');
        const char *v = kv_find(d->abbr, d->nabbr, key.s);
        int k = j + 1;
        while (k < n && c[k] == ' ') k++;
        /* St. Louis (saint) x Main St. (street) */
        if (!strcmp(key.s, "st.")) {
            int q = i - 1;
            while (q >= 0 && c[q] == ' ') q--;
            while (q > 0 && isalnum_cp(c[q - 1])) q--;
            int prev_name = q >= 0 && q < i && (uc_isupper(c[q]) || uc_isdigit(c[q]));
            v = (k < n && uc_isupper(c[k]) && !prev_name) ? "saint" : "street";
        }
        /* No. 5 */
        if (!strcmp(key.s, "no.") && !(k < n && uc_isdigit(c[k]))) v = NULL;
        sb_free(&key);
        if (v) {
            emit_words(o, v);
            sb_free(&w);
            if (k >= n || c[k] == '\n') emit_break(o, BRK_PERIOD);
            return j + 1;
        }
    }

    /* plural de sigla: CDs, URLs */
    if (len >= 3 && c[j - 1] == 's') {
        int up = 1;
        for (int k = i; k < j - 1; k++) if (!uc_isupper(c[k])) up = 0;
        if (up && !pronounceable(c + i, len - 1)) {
            spell(o, c + i, len - 2);
            char t[8] = { (char)uc_lower(c[j - 2]), '_', 's', 0 };
            push_item(o, IT_WORD, t, 0);
            sb_free(&w);
            return j;
        }
    }

    /* abreviação sem ponto, só formas que nunca são palavra */
    const char *v = kv_find(d->abbr, d->nabbr, w.s);
    if (v) { emit_words(o, v); sb_free(&w); return j; }

    if (nlet == 1) {
        /* "a" e "I" são palavras; outras letras soltas, o nome da letra */
        if (!strcmp(w.s, "a") || (!strcmp(w.s, "i") && c[i] == 'I')) push_item(o, IT_WORD, w.s, 0);
        else spell(o, c + i, 1);
        sb_free(&w);
        return j;
    }

    int hasv = 0;
    for (int k = i; k < j; k++) if (lvow(c[k])) hasv = 1;
    if (!hasv && uc_lower(c[i]) < 128 && !(len == 3 && !strcmp(w.s, "hmm"))) {
        /* sem vogal: sigla (HTML, MP3) — "rhythm" tem y e passa */
        spell(o, c + i, len);
        sb_free(&w);
        return j;
    }
    if (allupper && nlet >= 2) {
        int known = kv_find(d->dict, d->ndict, w.s) || kv_find(d->lex, d->nlex, w.s);
        if (nlet <= 3 && !kv_find(d->lex, d->nlex, w.s)) { spell(o, c + i, len); sb_free(&w); return j; }
        if (nlet <= 5 && !(known && pronounceable(c + i, len))) { spell(o, c + i, len); sb_free(&w); return j; }
    }
    push_item(o, IT_WORD, w.s, 0);
    sb_free(&w);
    return j;
}

/* ---------------------------------------------------------------- laço */

/* emoji name read as ordinary text: capitals, acronyms (ATM, OK, SOS) */
static void emit_name(const rose_data *d, const char *name, itemvec *o)
{
    uint32_t *cc;
    int m = (int)utf8_to_cps(name, strlen(name), &cc);
    int cur = CUR_NONE;
    for (int j = 0; j < m;) {
        if (uc_isalpha(cc[j])) j = parse_word(d, cc, m, j, &cur, o);
        else j++;
    }
    free(cc);
}

void normalize_en(const rose_data *d, const char *utf8, int level, itemvec *o)
{
    uint32_t *c;
    int n = (int)utf8_to_cps(utf8, strlen(utf8), &c);

    /* um caractere sozinho: nome da letra ou do símbolo */
    {
        int a = 0, b = n;
        while (a < b && uc_isspace(c[a])) a++;
        while (b > a && uc_isspace(c[b - 1])) b--;
        if (b - a == 1 && !uc_isdigit(c[a])) {
            if (uc_isalpha(c[a])) { spell(o, c + a, 1); if (o->n) { free(c); return; } }
            for (int s = 0; s < d->nsym; s++)
                if (d->sym[s].len == 1 && d->sym[s].cp[0] == c[a] && d->sym[s].text[0]) {
                    emit_words(o, d->sym[s].text);
                    free(c);
                    return;
                }
        }
    }

    int cur = CUR_NONE;
    int i = 0;
    while (i < n) {
        uint32_t ch = c[i];
        if (ch == 0xFE0F || ch == 0xFE0E || ch == 0x200D || ch == 0xFEFF || ch == 0x200B || ch == 0xAD) { i++; continue; }
        if (uc_isspace(ch)) {
            int nl = 0;
            while (i < n && uc_isspace(c[i])) { if (c[i] == '\n') nl++; i++; }
            if (nl >= 2) emit_break(o, BRK_PARA);
            continue;
        }
        /* keycap (1️⃣, #️⃣) */
        if (i + 1 < n && (c[i + 1] == 0xFE0F || c[i + 1] == 0x20E3) && (uc_isdigit(ch) || ch == '#' || ch == '*')) {
            const char *en = NULL;
            int el = emoji_match(d, c, n, i, &en);
            if (el > 1) { if (level >= 1) emit_name(d, en, o); i += el; continue; }
        }
        if (uc_isdigit(ch)) { i = parse_number(c, n, i, &cur, o); continue; }
        if (uc_isalpha(ch)) { i = parse_word(d, c, n, i, &cur, o); continue; }

        int prev_alpha = i > 0 && uc_isalpha(c[i - 1]);
        int next_alpha = i + 1 < n && uc_isalpha(c[i + 1]);
        /* well-known: palavras separadas sem pausa */
        if ((ch == '-' || ch == 0x2010) && prev_alpha && next_alpha) { i++; continue; }
        /* file.txt, www.example.com */
        if (ch == '.' && i > 0 && isalnum_cp(c[i - 1]) && i + 1 < n && isalnum_cp(c[i + 1])) {
            push_item(o, IT_WORD, "dot", 0);
            i++;
            continue;
        }
        /* -5 */
        if ((ch == '-' || ch == 0x2212) && i + 1 < n && uc_isdigit(c[i + 1]) && (i == 0 || !isalnum_cp(c[i - 1]))) {
            push_item(o, IT_WORD, "minus", 0);
            i++;
            continue;
        }
        /* $5, €10, £3 */
        if (ch == '$' || ch == 0x20AC || ch == 0xA3) {
            int k = i + 1;
            if (k < n && c[k] == ' ') k++;
            if (k < n && uc_isdigit(c[k])) {
                cur = ch == '$' ? CUR_USD : ch == 0x20AC ? CUR_EUR : CUR_GBP;
                i++;
                continue;
            }
        }
        const symdef *best = NULL;
        for (int s = 0; s < d->nsym; s++) {
            const symdef *sd = &d->sym[s];
            if (sd->len > n - i) continue;
            if (best && sd->len <= best->len) continue;
            int ok = 1;
            for (int k = 0; k < sd->len; k++) if (c[i + k] != sd->cp[k]) { ok = 0; break; }
            if (ok) best = sd;
        }
        /* emoji: wins when longer than the symbol (skin tone, family, flag) */
        if (ch >= 0x2000) {
            const char *en = NULL;
            int el = emoji_match(d, c, n, i, &en);
            if (el > (best ? best->len : 0)) {
                if (level >= 1) emit_name(d, en, o);
                i += el;
                continue;
            }
        }
        if (best) {
            if (best->level <= level) emit_words(o, best->text);
            emit_break(o, best->brk);
            i += best->len;
            continue;
        }
        i++;
    }
    free(c);
}
