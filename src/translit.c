/*
 * Transliteração antes da normalização.
 *
 * - Grego e cirílico viram letras latinas numa grafia que as regras do
 *   português leem de forma próxima (Москва -> Moskva, Ελλάδα -> Elláda).
 * - Alfabetos sem transliteração viram um aviso ("texto em árabe"), uma vez
 *   por trecho, em vez de silêncio.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

typedef struct { uint32_t *v; int n, cap; } cpbuf;

static void put(cpbuf *b, uint32_t c)
{
    if (b->n + 1 >= b->cap) {
        b->cap = b->cap ? b->cap * 2 : 256;
        b->v = realloc(b->v, (size_t)b->cap * sizeof *b->v);
    }
    b->v[b->n++] = c;
}

/* texto UTF-8; maiúscula na 1ª letra se up */
static void puts8(cpbuf *b, const char *s, int up)
{
    uint32_t *c;
    int n = (int)utf8_to_cps(s, strlen(s), &c);
    for (int i = 0; i < n; i++) {
        uint32_t x = c[i];
        if (up && i == 0 && x >= 'a' && x <= 'z') x -= 32;
        put(b, x);
    }
    free(c);
}

static int is_vowel_out(uint32_t c)
{
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ||
           c == 0xE1 || c == 0xE9 || c == 0xED || c == 0xF3 || c == 0xFA;
}

static int last_is_vowel(const cpbuf *b)
{
    if (!b->n) return 0;
    uint32_t c = b->v[b->n - 1];
    if (c >= 'A' && c <= 'Z') c += 32;
    return is_vowel_out(c);
}

/* ---------------- cirílico ---------------- */

static const char *cyr_lower(uint32_t c)
{
    static const char *ru[32] = {
        "a", "b", "v", "g", "d", "e", "j", "z", "i", "i", "k", "l", "m", "n", "o", "p",
        "r", "s", "t", "u", "f", "rr", "ts", "tch", "ch", "ch", "", "i", "", "e", "iu", "ia" };
    if (c >= 0x430 && c <= 0x44F) return ru[c - 0x430];
    switch (c) {
    case 0x451: return "io";   /* ё */
    case 0x456: return "i";    /* і */
    case 0x457: return "i";    /* ї */
    case 0x454: return "ie";   /* є */
    case 0x491: return "g";    /* ґ */
    case 0x452: return "dj";   /* ђ */
    case 0x458: return "i";    /* ј */
    case 0x459: return "lh";   /* љ */
    case 0x45A: return "nh";   /* њ */
    case 0x45B: return "tch";  /* ћ */
    case 0x45F: return "dj";   /* џ */
    case 0x45E: return "u";    /* ў */
    case 0x453: return "gu";   /* ѓ */
    case 0x45C: return "k";    /* ќ */
    case 0x455: return "dz";   /* ѕ */
    }
    return NULL;
}

static uint32_t cyr_to_lower(uint32_t c, int *up)
{
    *up = 0;
    if (c >= 0x410 && c <= 0x42F) { *up = 1; return c + 0x20; }
    if (c >= 0x400 && c <= 0x40F) { *up = 1; return c + 0x50; }
    if (c == 0x490) { *up = 1; return 0x491; }
    return c;
}

static int is_cyr(uint32_t c) { return (c >= 0x400 && c <= 0x45F) || c == 0x490 || c == 0x491; }

static void translit_cyr(cpbuf *b, const uint32_t *c, int n, int i)
{
    int up;
    uint32_t x = cyr_to_lower(c[i], &up);
    const char *t = cyr_lower(x);
    if (!t) return;
    int nup;
    uint32_t nx = i + 1 < n && is_cyr(c[i + 1]) ? cyr_to_lower(c[i + 1], &nup) : 0;
    const char *tn = nx ? cyr_lower(nx) : NULL;
    int next_vowel = tn && is_vowel_out((unsigned char)tn[0]);
    int next_front = tn && (tn[0] == 'e' || tn[0] == 'i');
    int start = !(i > 0 && is_cyr(c[i - 1]));
    /* с entre vogais: ss; г antes de e/i: gu; х no começo: r (já é R) */
    if (x == 0x441 && last_is_vowel(b) && next_vowel) t = "ss";
    else if (x == 0x433 && next_front) t = "gu";
    else if (x == 0x445 && start) t = "r";
    else if (x == 0x440 && !start && last_is_vowel(b) && next_vowel) t = "r";
    puts8(b, t, up);
}

/* ---------------- grego (pronúncia moderna) ---------------- */

static int is_greek(uint32_t c) { return c >= 0x386 && c <= 0x3CE; }

/* minúscula sem acento; *acc = 1 se tinha acento tônico */
static uint32_t gr_base(uint32_t c, int *up, int *acc)
{
    *up = 0; *acc = 0;
    switch (c) {
    case 0x386: *up = 1; *acc = 1; return 0x3B1;
    case 0x388: *up = 1; *acc = 1; return 0x3B5;
    case 0x389: *up = 1; *acc = 1; return 0x3B7;
    case 0x38A: *up = 1; *acc = 1; return 0x3B9;
    case 0x38C: *up = 1; *acc = 1; return 0x3BF;
    case 0x38E: *up = 1; *acc = 1; return 0x3C5;
    case 0x38F: *up = 1; *acc = 1; return 0x3C9;
    case 0x3AC: *acc = 1; return 0x3B1;
    case 0x3AD: *acc = 1; return 0x3B5;
    case 0x3AE: *acc = 1; return 0x3B7;
    case 0x3AF: *acc = 1; return 0x3B9;
    case 0x3CC: *acc = 1; return 0x3BF;
    case 0x3CD: *acc = 1; return 0x3C5;
    case 0x3CE: *acc = 1; return 0x3C9;
    case 0x390: *acc = 1; return 0x3B9;
    case 0x3B0: *acc = 1; return 0x3C5;
    case 0x3CA: return 0x3B9;
    case 0x3CB: return 0x3C5;
    case 0x3C2: return 0x3C3;
    }
    if (c >= 0x391 && c <= 0x3A9) { *up = 1; return c + 0x20; }
    return c;
}

static const char *gr_letter(uint32_t x)
{
    static const char *t[25] = {
        "a", "v", "g", "d", "e", "z", "i", "t", "i", "k", "l", "m", "n", "ks", "o", "p",
        "r", "s", "s", "t", "i", "f", "rr", "ps", "o" };
    if (x >= 0x3B1 && x <= 0x3C9) return t[x - 0x3B1];
    return NULL;
}

/* vogal acentuada em português (marca a tônica) */
static const char *acc_vowel(char v)
{
    switch (v) {
    case 'a': return "á";
    case 'e': return "é";
    case 'i': return "í";
    case 'o': return "ó";
    case 'u': return "ú";
    }
    return NULL;
}

static int translit_greek(cpbuf *b, const uint32_t *c, int n, int i)
{
    int up, acc, up2, acc2;
    uint32_t x = gr_base(c[i], &up, &acc);
    uint32_t y = i + 1 < n && is_greek(c[i + 1]) ? gr_base(c[i + 1], &up2, &acc2) : 0;
    int start = !(i > 0 && is_greek(c[i - 1]));
    const char *t = NULL;
    int used = 1, a = acc;
    /* dígrafos */
    if (x == 0x3BF && y == 0x3C5) { t = "u"; used = 2; a = acc2; }          /* ου */
    else if (x == 0x3B1 && y == 0x3B9) { t = "e"; used = 2; a = acc2; }     /* αι */
    else if ((x == 0x3B5 || x == 0x3BF) && y == 0x3B9) { t = "i"; used = 2; a = acc2; } /* ει οι */
    else if (x == 0x3BC && y == 0x3C0) { t = start ? "b" : "mb"; used = 2; }  /* μπ */
    else if (x == 0x3BD && y == 0x3C4) { t = start ? "d" : "nd"; used = 2; }  /* ντ */
    else if (x == 0x3B3 && y == 0x3BA) { t = start ? "g" : "ng"; used = 2; }  /* γκ */
    else if (x == 0x3B3 && y == 0x3B3) { t = "ng"; used = 2; }                /* γγ */
    if (!t) {
        t = gr_letter(x);
        if (!t) return 1;
        uint32_t nx = 0;
        if (y) { int u3, a3; nx = gr_base(c[i + 1], &u3, &a3); }
        const char *tn = nx ? gr_letter(nx) : NULL;
        int next_vowel = tn && is_vowel_out((unsigned char)tn[0]);
        if (x == 0x3C3 && last_is_vowel(b) && next_vowel) t = "ss";
        else if (x == 0x3B3 && tn && (tn[0] == 'e' || tn[0] == 'i')) t = "gu";
        else if (x == 0x3C7 && start) t = "r";
        else if (x == 0x3C1 && !start && last_is_vowel(b) && next_vowel) t = "r";
    }
    if (a && strlen(t) == 1 && acc_vowel(t[0])) t = acc_vowel(t[0]);
    puts8(b, t, up);
    return used;
}

/* ---------------- alfabetos só anunciados ---------------- */

enum { SC_NONE, SC_HAN, SC_KANA, SC_HANGUL, SC_ARABIC, SC_HEBREW, SC_DEVA, SC_THAI,
       SC_ARMEN, SC_GEORG, SC_BENGALI, SC_TAMIL, SC_ETHIOPIC };

static int script_of(uint32_t c)
{
    if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) ||
        (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x2FFFF)) return SC_HAN;
    if (c >= 0x3040 && c <= 0x30FF) return SC_KANA;
    if ((c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x1100 && c <= 0x11FF) ||
        (c >= 0x3130 && c <= 0x318F)) return SC_HANGUL;
    if ((c >= 0x600 && c <= 0x6FF) || (c >= 0x750 && c <= 0x77F) ||
        (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) return SC_ARABIC;
    if (c >= 0x590 && c <= 0x5FF) return SC_HEBREW;
    if (c >= 0x900 && c <= 0x97F) return SC_DEVA;
    if (c >= 0xE00 && c <= 0xE7F) return SC_THAI;
    if (c >= 0x530 && c <= 0x58F) return SC_ARMEN;
    if (c >= 0x10A0 && c <= 0x10FF) return SC_GEORG;
    if (c >= 0x980 && c <= 0x9FF) return SC_BENGALI;
    if (c >= 0xB80 && c <= 0xBFF) return SC_TAMIL;
    if (c >= 0x1200 && c <= 0x139F) return SC_ETHIOPIC;
    return SC_NONE;
}

static const char *script_name(int s)
{
    switch (s) {
    case SC_HAN:      return "chinês";
    case SC_KANA:     return "japonês";
    case SC_HANGUL:   return "coreano";
    case SC_ARABIC:   return "árabe";
    case SC_HEBREW:   return "hebraico";
    case SC_DEVA:     return "híndi";
    case SC_THAI:     return "tailandês";
    case SC_ARMEN:    return "armênio";
    case SC_GEORG:    return "georgiano";
    case SC_BENGALI:  return "bengali";
    case SC_TAMIL:    return "tâmil";
    case SC_ETHIOPIC: return "amárico";
    }
    return "";
}

/* ---------------- chinês: pinyin -> grafia lida pelo português ---------------- */

static int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

/* uma sílaba de pinyin sem tom ("zhong", "xie", "nv") */
static void pinyin_pt(cpbuf *b, const char *py)
{
    char out[32] = "";
    const char *ini = "", *f = py;
    static const char *I2[][2] = { {"zh", "dj"}, {"ch", "tch"}, {"sh", "ch"} };
    static const char I1[] = "bpmfdtnlgkhjqxrzcsyw";
    static const char *I1pt[] = { "b", "p", "m", "f", "d", "t", "n", "l", "g", "k", "r", "dj",
                                  "tch", "ch", "j", "dz", "ts", "s", "i", "u" };
    char ic = 0;
    for (int k = 0; k < 3; k++)
        if (starts(py, I2[k][0])) { ini = I2[k][1]; f = py + 2; ic = 'Z'; break; }
    if (!*ini && py[0]) {
        const char *q = strchr(I1, py[0]);
        if (q) { ini = I1pt[q - I1]; f = py + 1; ic = py[0]; }
    }
    int palatal = ic == 'j' || ic == 'q' || ic == 'x' || ic == 'y';
    /* finais */
    const char *fin = f;
    char tmp[16];
    if (ic == 'y' || ic == 'w') {
        /* y/w só marcam o começo: yi -> i, ya -> ia, wu -> u, wo -> uo */
        if ((ic == 'y' && f[0] == 'i') || (ic == 'w' && f[0] == 'u')) ini = "";
    }
    if (palatal && f[0] == 'u') {          /* ju, xue, yun: u é ü */
        snprintf(tmp, sizeof tmp, "v%s", f + 1);
        fin = tmp;
        if (ic == 'y') ini = "";
    }
    static const char *F[][2] = {
        {"iong", "iun"}, {"ong", "un"}, {"ang", "an"}, {"eng", "en"}, {"ing", "in"},
        {"ian", "ien"}, {"iu", "iu"}, {"ui", "uêi"}, {"un", "uen"}, {"uo", "uô"},
        {"ie", "ié"}, {"ve", "iué"}, {"van", "iuen"}, {"vn", "iun"}, {"v", "iu"},
        {"e", "ê"}, {"o", "ô"}, {"er", "ar"} };
    const char *fp = fin;
    for (size_t k = 0; k < sizeof F / sizeof F[0]; k++)
        if (!strcmp(fin, F[k][0])) { fp = F[k][1]; break; }
    char tmp2[16];
    if (fp == fin) {                       /* outras finais em -ng: só a nasal */
        size_t L = strlen(fin);
        if (L >= 3 && !strcmp(fin + L - 2, "ng")) { snprintf(tmp2, sizeof tmp2, "%.*s", (int)(L - 1), fin); fp = tmp2; }
    }
    /* g antes de e/i vira gu */
    if (!strcmp(ini, "g") && (fp[0] == 'e' || fp[0] == 'i' || starts(fp, "ê")))
        ini = "gu";
    snprintf(out, sizeof out, "%s%s", ini, fp);
    puts8(b, out, 0);
}

/* ---------------- japonês: kana -> romaji (Hepburn) ---------------- */

static const char *KANA[] = {   /* U+3041..U+3096 */
    "a", "a", "i", "i", "u", "u", "e", "e", "o", "o", "ka", "ga", "ki", "gi", "ku", "gu",
    "ke", "ge", "ko", "go", "sa", "za", "shi", "ji", "su", "zu", "se", "ze", "so", "zo", "ta", "da",
    "chi", "ji", "", "tsu", "zu", "te", "de", "to", "do", "na", "ni", "nu", "ne", "no", "ha", "ba",
    "pa", "hi", "bi", "pi", "fu", "bu", "pu", "he", "be", "pe", "ho", "bo", "po", "ma", "mi", "mu",
    "me", "mo", "ya", "ya", "yu", "yu", "yo", "yo", "ra", "ri", "ru", "re", "ro", "wa", "wa", "i",
    "e", "o", "n", "vu", "ka", "ke" };

static int kana_index(uint32_t c)
{
    if (c >= 0x3041 && c <= 0x3096) return (int)(c - 0x3041);
    if (c >= 0x30A1 && c <= 0x30F6) return (int)(c - 0x30A1);
    return -1;
}

/* romaji (Hepburn, minúsculo) -> grafia lida pelo português */
static void romaji_pt(cpbuf *b, const char *r)
{
    char o[128];
    int m = 0;
    for (int i = 0; r[i] && m < (int)sizeof o - 6; i++) {
        const char *s = r + i;
        int prev_v = m > 0 && strchr("aeiou", o[m - 1]);
        if (starts(s, "sh")) { memcpy(o + m, "ch", 2); m += 2; i++; }
        else if (starts(s, "ch")) { memcpy(o + m, "tch", 3); m += 3; i++; }
        else if (s[0] == 'j') { memcpy(o + m, "dj", 2); m += 2; }
        else if (s[0] == 'y') { o[m++] = 'i'; }
        else if (s[0] == 'w') { o[m++] = 'u'; }
        else if (s[0] == 'h' && i > 0) { memcpy(o + m, "rr", 2); m += 2; }
        else if (s[0] == 'h') { o[m++] = 'r'; }
        else if (s[0] == 's' && prev_v) { memcpy(o + m, "ss", 2); m += 2; }
        else if (s[0] == 'g' && (s[1] == 'e' || s[1] == 'i')) { memcpy(o + m, "gu", 2); m += 2; }
        else if (starts(s, "ou") || starts(s, "oo")) { memcpy(o + m, "ô", 2); m += 2; i++; }
        else if (starts(s, "uu")) { o[m++] = 'u'; i++; }
        else o[m++] = s[0];
    }
    o[m] = 0;
    puts8(b, o, 0);
}

/* um trecho de kana contínuo -> uma palavra */
static int kana_run(cpbuf *b, const uint32_t *c, int n, int i)
{
    char r[256];
    int m = 0;
    while (i < n && m < (int)sizeof r - 8) {
        uint32_t x = c[i];
        if (x == 0x30FC || x == 0x30FB) { i++; continue; }     /* ー ・ */
        int k = kana_index(x);
        if (k < 0) break;
        const char *s = KANA[k];
        int small = (k == 66 || k == 68 || k == 70);             /* ゃゅょ */
        if (small && m >= 2 && r[m - 1] == 'i') {
            /* kya, sha, cha, ja */
            m--;
            if (m >= 2 && (r[m - 1] == 'h' || r[m - 1] == 'j')) s = s + 1;  /* shi+ya -> sha */
        } else if (k == 0x22) {   /* っ: dobra a consoante seguinte (aqui, só some) */
            i++;
            continue;
        }
        /* こんにちは, こんばんは: o は final é a partícula, lida wa */
        if (x == 0x306F && i >= 4 && c[i - 4] == 0x3053 && c[i - 3] == 0x3093 &&
            ((c[i - 2] == 0x306B && c[i - 1] == 0x3061) || (c[i - 2] == 0x3070 && c[i - 1] == 0x3093)))
            s = "wa";
        int L = (int)strlen(s);
        memcpy(r + m, s, (size_t)L);
        m += L;
        i++;
    }
    r[m] = 0;
    if (m) { romaji_pt(b, r); put(b, ' '); }
    return i;
}

/* ---------------- coreano: hangul -> romanização ---------------- */

static void hangul_word(cpbuf *b, const uint32_t *c, int n, int *pi)
{
    static const char *L[] = { "g", "k", "n", "d", "t", "r", "m", "b", "p", "s", "s", "", "dj",
                               "tch", "tch", "k", "t", "p", "r" };
    static const char *V[] = { "a", "é", "ia", "ié", "ó", "e", "ió", "ie", "o", "ua", "ué", "ué",
                               "io", "u", "uó", "ué", "ui", "iu", "u", "ui", "i" };
    static const char *T[] = { "", "k", "k", "k", "n", "n", "n", "t", "l", "k", "m", "l", "l", "l",
                               "p", "l", "m", "p", "p", "t", "t", "n", "t", "t", "k", "t", "p", "t" };
    char o[256];
    int m = 0, i = *pi;
    while (i < n && c[i] >= 0xAC00 && c[i] <= 0xD7A3 && m < (int)sizeof o - 12) {
        int s = (int)(c[i] - 0xAC00);
        const char *l = L[s / 588], *v = V[(s % 588) / 28], *t = T[s % 28];
        int prev_v = m > 0 && strchr("aeiou", o[m - 1]);
        if (m > 0 && !strcmp(l, "r") && s / 588 == 18) l = "";   /* ㅎ no meio: some */
        if (prev_v && !strcmp(l, "s")) l = "ss";
        if ((!strcmp(l, "g")) && (v[0] == 'e' || v[0] == 'i')) l = "gu";
        m += snprintf(o + m, sizeof o - (size_t)m, "%s%s%s", l, v, t);
        i++;
    }
    o[m] = 0;
    puts8(b, o, 0);
    put(b, ' ');
    *pi = i;
}

/* sinais que não quebram um trecho (espaço, pontuação CJK, marcas) */
static int run_glue(uint32_t c)
{
    return c == ' ' || (c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFF0F) ||
           c == 0x200C || c == 0x200D || (c >= 0x64B && c <= 0x65F);
}

int translit(const rose_data *d, uint32_t **pc, int n)
{
    uint32_t *c = *pc;
    int need = 0;
    for (int i = 0; i < n && !need; i++)
        if (c[i] >= 0x370) need = 1;
    if (!need) return n;

    cpbuf b = {0};
    int i = 0;
    int last_sc = SC_NONE;  /* anuncia o idioma só quando muda */
    while (i < n) {
        uint32_t x = c[i];
        if (uc_isalpha(x) || uc_isdigit(x) || is_greek(x) || is_cyr(x)) last_sc = SC_NONE;
        if (is_greek(x)) { i += translit_greek(&b, c, n, i); continue; }
        if (is_cyr(x)) { translit_cyr(&b, c, n, i); i++; continue; }
        int sc = script_of(x);
        if (sc != SC_NONE) {
            /* trecho: o mesmo alfabeto (chinês e japonês contam juntos) e cola */
            int j = i, kana = 0, hanko = (sc == SC_HAN || sc == SC_KANA);
            while (j < n) {
                int s2 = script_of(c[j]);
                if (s2 == sc || (hanko && (s2 == SC_HAN || s2 == SC_KANA))) {
                    if (s2 == SC_KANA) kana = 1;
                    j++;
                } else if (run_glue(c[j])) j++;
                else break;
            }
            while (j > i && c[j - 1] == ' ') j--;
            if (hanko) sc = kana ? SC_KANA : SC_HAN;
            int can = (sc == SC_HAN && d->ncjm) || (sc == SC_KANA) || (sc == SC_HANGUL);
            put(&b, ' ');
            if (sc != last_sc) {
                if (!can) puts8(&b, "texto em ", 0);
                puts8(&b, script_name(sc), 0);
                put(&b, ' ');
            }
            last_sc = sc;
            if (can) {
                /* romaniza o trecho: chinês e kanji sílaba a sílaba, kana e
                   hangul por palavra; pontuação CJK vira vírgula/ponto */
                int k = i;
                while (k < j) {
                    uint32_t y = c[k];
                    int s2 = script_of(y);
                    if (s2 == SC_HANGUL && y >= 0xAC00 && y <= 0xD7A3) { hangul_word(&b, c, j, &k); continue; }
                    if (s2 == SC_KANA) {
                        int k2 = kana_run(&b, c, j, k);
                        k = k2 > k ? k2 : k + 1;  /* marca sem leitura (゚ ヽ): pula */
                        continue;
                    }
                    if (s2 == SC_HAN) {
                        const char *r = sc == SC_KANA ? cjk_reading(d->cjj, d->ncjj, y)
                                                      : cjk_reading(d->cjm, d->ncjm, y);
                        if (r) {
                            if (sc == SC_KANA) romaji_pt(&b, r); else pinyin_pt(&b, r);
                            put(&b, ' ');
                        }
                        k++;
                        continue;
                    }
                    if (y == 0x3002 || y == 0xFF0E) puts8(&b, ". ", 0);
                    else if (y == 0x3001 || y == 0xFF0C) puts8(&b, ", ", 0);
                    else if (y == 0xFF1F) puts8(&b, "? ", 0);
                    else if (y == 0xFF01) puts8(&b, "! ", 0);
                    else put(&b, ' ');
                    k++;
                }
            }
            i = j;
            continue;
        }
        put(&b, x);
        i++;
    }
    put(&b, 0);
    free(c);
    *pc = b.v;
    return b.n - 1;
}
