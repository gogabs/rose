/*
 * Grafema -> fonema do inglês americano.
 *
 * 1. léxico próprio (lexicon.txt) e formas átonas (fraco.txt), em ARPAbet
 * 2. CMUdict (cmudict.txt): ~126 mil palavras, ARPAbet com tônica
 * 3. palavra derivada de uma do dicionário: -s, -es, -ed, -ing, -er, -ly...,
 *    ou composta de duas (screen + reader)
 * 4. regras de letra para som no estilo NRL (Elovitz et al., 1976), com
 *    tônica por terminação e peso silábico, e redução das átonas
 *
 * Depois, regras de frase (g2p_en_postlex): t/d batido (water), oclusivas
 * aspiradas (pin x spin), l escuro (feel), "the" antes de vogal.
 */
#include <stdlib.h>
#include <string.h>
#include "internal.h"

/* ---------------------------------------------------------------- ARPAbet */

static const struct { const char *arpa, *a, *b; } AMAP[] = {
    { "AA", "A", 0 }, { "AE", "{", 0 }, { "AH", "V", 0 }, { "AO", "O", 0 },
    { "AW", "a", "W" }, { "AY", "a", "Y" }, { "EH", "E", 0 }, { "ER", "3", 0 },
    { "EY", "e", "Y" }, { "IH", "I", 0 }, { "IY", "i", 0 }, { "OW", "o", "W" },
    { "OY", "O", "Y" }, { "UH", "U", 0 }, { "UW", "u", 0 },
    { "B", "b", 0 }, { "CH", "tS", 0 }, { "D", "d", 0 }, { "DH", "D", 0 },
    { "F", "f", 0 }, { "G", "g", 0 }, { "HH", "h", 0 }, { "JH", "dZ", 0 },
    { "K", "k", 0 }, { "L", "l", 0 }, { "M", "m", 0 }, { "N", "n", 0 },
    { "NG", "N", 0 }, { "P", "p", 0 }, { "R", "r", 0 }, { "S", "s", 0 },
    { "SH", "S", 0 }, { "T", "t", 0 }, { "TH", "T", 0 }, { "V", "v", 0 },
    { "W", "w", 0 }, { "Y", "j", 0 }, { "Z", "z", 0 }, { "ZH", "Z", 0 },
};

/* "HH AH0 L OW1" -> h @ l 'o W. Devolve quantos fonemas entraram. */
static int push_arpa(const char *v, phvec *out)
{
    int n0 = out->n;
    const char *p = v;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        char t[8];
        int n = 0;
        while (*p && *p != ' ' && n < 7) t[n++] = *p++;
        while (*p && *p != ' ') p++;
        t[n] = 0;
        int st = -1;
        if (n && t[n - 1] >= '0' && t[n - 1] <= '2') { st = t[n - 1] - '0'; t[--n] = 0; }
        for (size_t k = 0; k < sizeof AMAP / sizeof *AMAP; k++) {
            if (strcmp(t, AMAP[k].arpa)) continue;
            const char *a = AMAP[k].a;
            if (st == 0 && !strcmp(t, "AH")) a = "@";           /* átono: schwa */
            pv_push(out, a, st > 0 ? st : 0);
            if (AMAP[k].b) pv_push(out, AMAP[k].b, 0);
            break;
        }
    }
    return out->n - n0;
}

/* ---------------------------------------------------------------- utilidades */

static int is_vow_sym(const char *s)
{
    return !s[1] ? strchr("iIeE{AOoUuV@3a", s[0]) != NULL : 0;
}

static int is_vletter(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

static int voiceless_sym(const char *s)
{
    return !strcmp(s, "p") || !strcmp(s, "t") || !strcmp(s, "k") || !strcmp(s, "f") || !strcmp(s, "T");
}

static int sibilant_sym(const char *s)
{
    return !strcmp(s, "s") || !strcmp(s, "z") || !strcmp(s, "S") || !strcmp(s, "Z") ||
           !strcmp(s, "tS") || !strcmp(s, "dZ");
}

/* palavra em minúsculas, só a-z e apóstrofo (acentos caem: café -> cafe) */
static int fold_ascii(const char *w, char *o, int max)
{
    uint32_t *c;
    int n = (int)utf8_to_cps(w, strlen(w), &c), m = 0;
    for (int i = 0; i < n && m < max - 1; i++) {
        uint32_t x = uc_lower(c[i]);
        char ch = 0;
        if (x >= 'a' && x <= 'z') ch = (char)x;
        else if (x == '\'' || x == 0x2019) ch = '\'';
        else if (x >= 0xE0 && x <= 0xE5) ch = 'a';
        else if (x == 0xE7) ch = 'c';
        else if (x >= 0xE8 && x <= 0xEB) ch = 'e';
        else if (x >= 0xEC && x <= 0xEF) ch = 'i';
        else if (x == 0xF1) ch = 'n';
        else if ((x >= 0xF2 && x <= 0xF6) || x == 0xF8) ch = 'o';
        else if (x >= 0xF9 && x <= 0xFC) ch = 'u';
        else if (x == 0xFD || x == 0xFF) ch = 'y';
        if (ch) o[m++] = ch;
    }
    o[m] = 0;
    free(c);
    return m;
}

static const char *lookup(const rose_data *d, const char *w)
{
    const char *v = kv_find(d->lex, d->nlex, w);
    if (!v) v = kv_find(d->dict, d->ndict, w);
    return v;
}

/* ---------------------------------------------------------------- derivadas */

static const char *last_sym(const phvec *p, int from)
{
    return p->n > from ? p->v[p->n - 1].s : "";
}

/* base + sufixo; base pode ganhar "e" (liked -> like) ou perder consoante
   dobrada (running -> run). Devolve 1 se achou. */
static int with_base(const rose_data *d, const char *w, int cut, phvec *out)
{
    char b[64];
    int n = (int)strlen(w) - cut;
    if (n < 2 || n > 60) return 0;
    memcpy(b, w, (size_t)n);
    b[n] = 0;
    const char *v = lookup(d, b);
    if (!v && n >= 3 && b[n - 1] == b[n - 2] && !is_vletter(b[n - 1])) {
        b[n - 1] = 0;
        v = lookup(d, b);
        b[n - 1] = b[n - 2];
    }
    if (!v) { b[n] = 'e'; b[n + 1] = 0; v = lookup(d, b); }
    if (!v && n >= 2 && b[n - 1] == 'i') { b[n - 1] = 'y'; b[n] = 0; v = lookup(d, b); }  /* happily, cried */
    if (!v) return 0;
    push_arpa(v, out);
    return 1;
}

static int derived(const rose_data *d, const char *w, phvec *out)
{
    int n = (int)strlen(w), n0 = out->n;
    /* posse: john's, james' */
    if (n > 2 && w[n - 2] == '\'' && w[n - 1] == 's') {
        char b[64];
        if (n - 2 >= 64) return 0;
        memcpy(b, w, (size_t)(n - 2)); b[n - 2] = 0;
        const char *v = lookup(d, b);
        if (!v) return 0;
        push_arpa(v, out);
        const char *l = last_sym(out, n0);
        if (sibilant_sym(l)) { pv_push(out, "I", 0); pv_push(out, "z", 0); }
        else pv_push(out, voiceless_sym(l) ? "s" : "z", 0);
        return 1;
    }
    if (n > 1 && w[n - 1] == '\'') {
        char b[64];
        if (n - 1 >= 64) return 0;
        memcpy(b, w, (size_t)(n - 1)); b[n - 1] = 0;
        const char *v = lookup(d, b);
        if (!v) return 0;
        push_arpa(v, out);
        return 1;
    }
    static const struct { const char *suf, *arpa; } SUF[] = {
        { "ings", "IH0 NG Z" }, { "ing", "IH0 NG" }, { "ers", "ER0 Z" }, { "er", "ER0" },
        { "est", "AH0 S T" }, { "ly", "L IY0" }, { "ness", "N AH0 S" }, { "ments", "M AH0 N T S" },
        { "ment", "M AH0 N T" }, { "ful", "F AH0 L" }, { "less", "L AH0 S" }, { "able", "AH0 B AH0 L" },
        { "ity", "AH0 T IY0" }, { "ism", "IH0 Z AH0 M" }, { "ist", "IH0 S T" }, { "ists", "IH0 S T S" },
        { "ize", "AY2 Z" }, { "ized", "AY2 Z D" }, { "izes", "AY2 Z IH0 Z" },
    };
    for (size_t k = 0; k < sizeof SUF / sizeof *SUF; k++) {
        int sl = (int)strlen(SUF[k].suf);
        if (n - sl >= 3 && !strcmp(w + n - sl, SUF[k].suf) && with_base(d, w, sl, out)) {
            push_arpa(SUF[k].arpa, out);
            return 1;
        }
    }
    if (n > 3 && !strcmp(w + n - 2, "ed") && with_base(d, w, 2, out)) {
        const char *l = last_sym(out, n0);
        if (!strcmp(l, "t") || !strcmp(l, "d")) { pv_push(out, "I", 0); pv_push(out, "d", 0); }
        else pv_push(out, voiceless_sym(l) || !strcmp(l, "s") || !strcmp(l, "S") || !strcmp(l, "tS") ? "t" : "d", 0);
        return 1;
    }
    if (n > 3 && !strcmp(w + n - 2, "es") && with_base(d, w, 2, out) && sibilant_sym(last_sym(out, n0))) {
        pv_push(out, "I", 0); pv_push(out, "z", 0);
        return 1;
    }
    out->n = n0;
    if (n > 2 && w[n - 1] == 's' && w[n - 2] != 's' && with_base(d, w, 1, out)) {
        const char *l = last_sym(out, n0);
        if (sibilant_sym(l)) { pv_push(out, "I", 0); pv_push(out, "z", 0); }
        else pv_push(out, voiceless_sym(l) ? "s" : "z", 0);
        return 1;
    }
    out->n = n0;
    /* prefixos comuns */
    static const struct { const char *pre, *arpa; } PRE[] = {
        { "un", "AH0 N" }, { "re", "R IY2" }, { "non", "N AA2 N" }, { "over", "OW2 V ER0" },
        { "pre", "P R IY2" }, { "mis", "M IH0 S" }, { "dis", "D IH0 S" }, { "multi", "M AH2 L T IY0" },
    };
    for (size_t k = 0; k < sizeof PRE / sizeof *PRE; k++) {
        int pl = (int)strlen(PRE[k].pre);
        if (n - pl >= 4 && !strncmp(w, PRE[k].pre, (size_t)pl)) {
            const char *v = lookup(d, w + pl);
            if (v) {
                push_arpa(PRE[k].arpa, out);
                push_arpa(v, out);
                return 1;
            }
        }
    }
    /* composta: duas palavras do dicionário, a primeira com a tônica principal */
    if (n >= 6 && n < 64) {
        char a[64];
        for (int i = n - 3; i >= 3; i--) {
            memcpy(a, w, (size_t)i); a[i] = 0;
            const char *va = lookup(d, a), *vb = va ? lookup(d, w + i) : NULL;
            if (!va || !vb) continue;
            push_arpa(va, out);
            int m = out->n;
            push_arpa(vb, out);
            for (int q = m; q < out->n; q++) if (out->v[q].stress == 1) out->v[q].stress = 2;
            return 1;
        }
    }
    out->n = n0;
    return 0;
}

/* ---------------------------------------------------------------- regras NRL */

typedef struct { const char *left, *match, *right, *out; } lrule;

/* Contextos: ' ' fronteira, '#' uma ou mais vogais, ':' zero ou mais
   consoantes, '^' uma consoante, '.' consoante sonora, '+' e/i/y,
   '%' sufixo (er, e, es, ed, ing, ely), '&' sibilante, '@' consoante que
   muda o u (t s r d l z n j th ch sh). Primeira regra que casa vence. */
static const lrule RULES[] = {
    /* a */
    { "", "a", " ", "@" }, { " ", "are", " ", "A r" }, { " ", "ar", "o", "@ r" }, { "", "ar", "#", "E r" },
    { "^", "as", "#", "e Y s" }, { "", "a", "wa", "@" }, { "", "aw", "", "O" }, { " :", "any", "", "E n i" },
    { "", "a", "^+#", "e Y" }, { "#:", "ally", "", "@ l i" }, { " ", "al", "#", "@ l" }, { "", "again", "", "@ g E n" },
    { "#:", "ag", "e", "I dZ" }, { "", "a", "^+:#", "{" }, { " :", "a", "^+ ", "e Y" }, { "", "a", "^%", "e Y" },
    { " ", "arr", "", "@ r" }, { "", "arr", "", "{ r" }, { " :", "ar", " ", "A r" }, { "", "ar", " ", "3" },
    { "", "ar", "", "A r" }, { "", "air", "", "E r" }, { "", "ai", "", "e Y" }, { "", "ay", "", "e Y" },
    { "", "au", "", "O" }, { "#:", "al", " ", "@ l" }, { "#:", "als", " ", "@ l z" }, { "", "alk", "", "O k" },
    { "", "al", "^", "O l" }, { " :", "able", "", "e Y b @ l" }, { "", "able", "", "@ b @ l" }, { "", "ang", "+", "e Y n dZ" },
    { "", "a", "", "{" },
    /* b */
    { " ", "be", "^#", "b I" }, { "", "being", "", "b i I N" }, { " ", "both", " ", "b o W T" }, { " ", "bus", "#", "b I z" },
    { "", "buil", "", "b I l" }, { "", "bb", "", "b" }, { "", "b", "", "b" },
    /* c */
    { " ", "ch", "^", "k" }, { "^e", "ch", "", "k" }, { "", "ch", "", "tS" }, { " s", "ci", "#", "s a Y" },
    { "", "ci", "a", "S" }, { "", "ci", "o", "S" }, { "", "ci", "en", "S" }, { "", "c", "+", "s" },
    { "", "ck", "", "k" }, { "", "com", "%", "k V m" }, { "", "cc", "+", "k s" }, { "", "cc", "", "k" }, { "", "c", "", "k" },
    /* d */
    { "#:", "ded", " ", "d I d" }, { ".e", "d", " ", "d" }, { "#^:e", "d", " ", "t" }, { " ", "de", "^#", "d I" },
    { " ", "do", " ", "d u" }, { " ", "does", "", "d V z" }, { " ", "doing", "", "d u I N" }, { " ", "dow", "", "d a W" },
    { "", "du", "a", "dZ u" }, { "", "dd", "", "d" }, { "", "dg", "e", "dZ" }, { "", "d", "", "d" },
    /* e */
    { "#:", "e", " ", "" }, { "'^:", "e", " ", "" }, { " :", "e", " ", "i" }, { "#", "ed", " ", "d" },
    { "#:", "e", "d ", "" }, { "", "ev", "er", "E v" }, { "", "e", "^%", "i" }, { "", "eri", "#", "i r i" },
    { "", "eri", "", "E r I" }, { "#:", "er", "#", "3" }, { "", "er", "#", "E r" }, { "", "er", "", "3" },
    { " ", "even", "", "i v E n" }, { "#:", "e", "w", "" }, { "@", "ew", "", "u" }, { "", "ew", "", "j u" },
    { "", "e", "o", "i" }, { "#:&", "es", " ", "I z" }, { "#:", "e", "s ", "" }, { "#:", "ely", " ", "l i" },
    { "#:", "ement", "", "m E n t" }, { "", "eful", "", "f U l" }, { "", "ee", "", "i" }, { "", "earn", "", "3 n" },
    { " ", "ear", "^", "3" }, { "", "ead", "", "E d" }, { "#:", "ea", " ", "i @" }, { "", "ea", "su", "E" },
    { "", "ea", "", "i" }, { "", "eigh", "", "e Y" }, { "", "ei", "", "i" }, { " ", "eye", "", "a Y" },
    { "", "ey", "", "i" }, { "", "eu", "", "j u" }, { "", "e", "", "E" },
    /* f */
    { "", "ful", "", "f U l" }, { "", "ff", "", "f" }, { "", "f", "", "f" },
    /* g */
    { "", "giv", "", "g I v" }, { " ", "g", "i^", "g" }, { "", "ge", "t", "g E" }, { "su", "gges", "", "g dZ E s" },
    { "", "gg", "", "g" }, { " b#", "g", "", "g" }, { "", "g", "+", "dZ" }, { "", "great", "", "g r e Y t" },
    { "#", "gh", "", "" }, { " ", "gn", "", "n" }, { "", "g", "", "g" },
    /* h */
    { " ", "hav", "", "h { v" }, { " ", "here", "", "h i r" }, { " ", "hour", "", "a W 3" }, { "", "how", "", "h a W" },
    { "", "h", "#", "h" }, { "", "h", "", "" },
    /* i */
    { " ", "in", "", "I n" }, { " ", "i", " ", "a Y" }, { "", "in", "d", "a Y n" }, { "", "ier", "", "i 3" },
    { "#:r", "ied", "", "i d" }, { "", "ied", " ", "a Y d" }, { "", "ien", "", "i E n" }, { "", "ie", "t", "a Y E" },
    { " :", "i", "%", "a Y" }, { "", "i", "%", "i" }, { "", "ie", "", "i" }, { "", "i", "^+:#", "I" },
    { "", "ir", "#", "a Y r" }, { "", "iz", "%", "a Y z" }, { "", "is", "%", "a Y z" }, { "", "i", "d%", "a Y" },
    { "+^", "i", "^+", "I" }, { "", "i", "t%", "a Y" }, { "#^:", "i", "^+", "I" }, { "", "i", "^+", "a Y" },
    { "", "ir", "", "3" }, { "", "igh", "", "a Y" }, { "", "ild", "", "a Y l d" }, { "", "ign", " ", "a Y n" },
    { "", "ign", "^", "a Y n" }, { "", "ign", "%", "a Y n" }, { "", "ique", "", "i k" }, { "", "i", "", "I" },
    /* j k */
    { "", "j", "", "dZ" }, { " ", "k", "n", "" }, { "", "kk", "", "k" }, { "", "k", "", "k" },
    /* l */
    { "", "lo", "c#", "l o W" }, { "l", "l", "", "" }, { "#^:", "l", "%", "@ l" }, { "", "lead", "", "l i d" }, { "", "l", "", "l" },
    /* m */
    { "", "mov", "", "m u v" }, { "", "mm", "", "m" }, { "", "m", "", "m" },
    /* n */
    { "e", "ng", "+", "n dZ" }, { "", "ng", "r", "N g" }, { "", "ng", "#", "N g" }, { "", "ngl", "%", "N g @ l" },
    { "", "ng", "", "N" }, { "", "nk", "", "N k" }, { " ", "now", " ", "n a W" }, { "", "nn", "", "n" }, { "", "n", "", "n" },
    /* o */
    { "", "of", " ", "@ v" }, { "", "orough", "", "3 o W" }, { "#:", "or", " ", "3" }, { "#:", "ors", " ", "3 z" },
    { "", "or", "", "O r" }, { " ", "one", "", "w V n" }, { "", "ow", "", "o W" }, { " ", "over", "", "o W v 3" },
    { "", "ov", "", "V v" }, { "", "o", "^%", "o W" }, { "", "o", "^en", "o W" }, { "", "o", "^i#", "o W" },
    { "", "ol", "d", "o W l" }, { "", "ought", "", "O t" }, { "", "ough", "", "V f" }, { " ", "ou", "", "a W" },
    { "h", "ou", "s#", "a W" }, { "", "ous", "", "@ s" }, { "", "our", "", "O r" }, { "", "ould", "", "U d" },
    { "^", "ou", "^l", "V" }, { "", "oup", "", "u p" }, { "", "ou", "", "a W" }, { "", "oy", "", "O Y" },
    { "", "oing", "", "o W I N" }, { "", "oi", "", "O Y" }, { "", "oor", "", "O r" }, { "", "ook", "", "U k" },
    { "", "ood", "", "U d" }, { "", "oo", "", "u" }, { "", "o", "e", "o W" }, { "", "o", " ", "o W" },
    { "", "oa", "", "o W" }, { " ", "only", "", "o W n l i" }, { " ", "once", "", "w V n s" }, { "", "on't", "", "o W n t" },
    { "c", "o", "n", "A" }, { "", "o", "ng", "O" }, { " :^", "o", "n", "V" }, { "i", "on", "", "@ n" },
    { "#:", "on", " ", "@ n" }, { "#^", "on", "", "@ n" }, { "", "o", "st ", "o W" }, { "", "of", "^", "O f" },
    { "", "other", "", "V D 3" }, { "", "oss", " ", "O s" }, { "#:^", "om", "", "V m" }, { "", "o", "", "A" },
    /* p q r */
    { "", "ph", "", "f" }, { "", "peop", "", "p i p" }, { "", "pow", "", "p a W" }, { "", "put", " ", "p U t" },
    { "", "pp", "", "p" }, { "", "p", "", "p" },
    { "", "quar", "", "k w O r" }, { "", "qu", "", "k w" }, { "", "q", "", "k" },
    { " ", "re", "^#", "r i" }, { "", "rr", "", "r" }, { "", "rh", "", "r" }, { "", "r", "", "r" },
    /* s */
    { "", "sh", "", "S" }, { "#", "sion", "", "Z @ n" }, { "", "some", "", "s V m" }, { "#", "sur", "#", "Z 3" },
    { "", "sur", "#", "S 3" }, { "#", "su", "#", "Z u" }, { "#", "ssu", "#", "S u" }, { "#", "sed", " ", "z d" },
    { "#", "s", "#", "z" }, { "", "said", "", "s E d" }, { "^", "sion", "", "S @ n" }, { "", "s", "s", "" },
    { ".", "s", " ", "z" }, { "#:.e", "s", " ", "z" }, { "#:^##", "s", " ", "z" }, { "#:^#", "s", " ", "s" },
    { "u", "s", " ", "s" }, { " :#", "s", " ", "z" }, { " ", "sch", "", "s k" }, { "", "s", "c+", "" },
    { "#", "sm", "", "z m" }, { "", "s", "", "s" },
    /* t */
    { " ", "the", " ", "D @" }, { "", "to", " ", "t u" }, { "", "that", " ", "D { t" }, { " ", "this", " ", "D I s" },
    { " ", "they", "", "D e Y" }, { " ", "there", "", "D E r" }, { "", "ther", "", "D 3" }, { "", "their", "", "D E r" },
    { " ", "than", " ", "D { n" }, { " ", "them", " ", "D E m" }, { "", "these", " ", "D i z" }, { " ", "then", "", "D E n" },
    { "", "through", "", "T r u" }, { "", "those", "", "D o W z" }, { "", "though", " ", "D o W" }, { " ", "thus", "", "D V s" },
    { "", "th", "", "T" }, { "#:", "ted", " ", "t I d" }, { "s", "ti", "#n", "tS" }, { "", "ti", "o", "S" },
    { "", "ti", "a", "S" }, { "", "tien", "", "S @ n" }, { "", "tur", "#", "tS 3" }, { "", "tu", "a", "tS u" },
    { " ", "two", "", "t u" }, { "", "tch", "", "tS" }, { "", "tt", "", "t" }, { "", "t", "", "t" },
    /* u */
    { " ", "un", "i", "j u n" }, { " ", "un", "", "V n" }, { " ", "upon", "", "@ p O n" }, { "@", "ur", "#", "U r" },
    { "", "ur", "#", "j U r" }, { "", "ur", "", "3" }, { "", "u", "^ ", "V" }, { "", "u", "^^", "V" },
    { "", "uy", "", "a Y" }, { " g", "u", "#", "" }, { "g", "u", "%", "" }, { "g", "u", "#", "w" },
    { "#n", "u", "", "j u" }, { "@", "u", "", "u" }, { "", "u", "", "j u" },
    /* v w */
    { "", "view", "", "v j u" }, { "", "v", "", "v" },
    { " ", "were", "", "w 3" }, { "", "wa", "s", "w A" }, { "", "wa", "t", "w A" }, { "", "where", "", "w E r" },
    { "", "what", "", "w V t" }, { "", "whol", "", "h o W l" }, { "", "who", "", "h u" }, { "", "wh", "", "w" },
    { "", "war", "", "w O r" }, { "", "wor", "^", "w 3" }, { "", "wr", "", "r" }, { "", "w", "", "w" },
    /* x y z */
    { " ", "x", "", "z" }, { "", "x", "", "k s" },
    { "", "young", "", "j V N" }, { " ", "you", "", "j u" }, { " ", "yes", "", "j E s" }, { " ", "y", "", "j" },
    { "#^:", "y", " ", "i" }, { "#^:", "y", "i", "i" }, { " :", "y", " ", "a Y" }, { " :", "y", "#", "a Y" },
    { " :", "y", "^+:#", "I" }, { " :", "y", "^#", "a Y" }, { "", "y", "", "I" },
    { "", "zz", "", "z" }, { "", "z", "", "z" },
    { "", "'", "", "" },
};

static int lvow(char c) { return is_vletter(c); }
static int lcons(char c) { return c >= 'a' && c <= 'z' && !lvow(c); }

/* casa o contexto direito a partir de w[i] */
static int match_right(const char *pat, const char *w, int i)
{
    for (; *pat; pat++) {
        char p = *pat, c = w[i];
        switch (p) {
        case ' ': if (c >= 'a' && c <= 'z') return 0; if (c) i++; break;
        case '#': if (!lvow(c)) return 0; while (lvow(w[i])) i++; break;
        case ':': while (lcons(w[i])) i++; break;
        case '^': if (!lcons(c)) return 0; i++; break;
        case '.': if (!c || !strchr("bdvgjlmnrwz", c)) return 0; i++; break;
        case '+': if (!c || !strchr("eiy", c)) return 0; i++; break;
        case '&':
            if (c && strchr("scgzxj", c)) { i++; break; }
            return 0;
        case '@': if (!c || !strchr("tsrdlznj", c)) return 0; i++; break;
        case '%':
            if (!strncmp(w + i, "ing", 3)) { i += 3; break; }
            if (!strncmp(w + i, "ely", 3)) { i += 3; break; }
            if (w[i] == 'e' && (w[i + 1] == 'r' || w[i + 1] == 's' || w[i + 1] == 'd')) { i += 2; break; }
            if (w[i] == 'e') { i++; break; }
            return 0;
        default: if (c != p) return 0; i++; break;
        }
    }
    return 1;
}

/* contexto esquerdo, lido de trás para frente a partir de w[i] */
static int match_left(const char *pat, const char *w, int i)
{
    int k = (int)strlen(pat) - 1;
    for (; k >= 0; k--) {
        char p = pat[k], c = i >= 0 ? w[i] : ' ';
        switch (p) {
        case ' ': if (c >= 'a' && c <= 'z') return 0; i--; break;
        case '#': if (!lvow(c)) return 0; while (i >= 0 && lvow(w[i])) i--; break;
        case ':': while (i >= 0 && lcons(w[i])) i--; break;
        case '^': if (!lcons(c)) return 0; i--; break;
        case '.': if (!strchr("bdvgjlmnrwz", c) || c == ' ') return 0; i--; break;
        case '+': if (!strchr("eiy", c) || c == ' ') return 0; i--; break;
        case '&': if (!strchr("scgzxj", c) || c == ' ') return 0; i--; break;
        case '@': if (!strchr("tsrdlznj", c) || c == ' ') return 0; i--; break;
        default: if (c != p) return 0; i--; break;
        }
    }
    return 1;
}

/* peso da sílaba: vogal longa/ditongo, ou duas consoantes antes da próxima vogal */
static int heavy(const phvec *p, int v)
{
    const char *s = p->v[v].s;
    if (v + 1 < p->n && (!strcmp(p->v[v + 1].s, "Y") || !strcmp(p->v[v + 1].s, "W"))) return 1;
    if (!strcmp(s, "i") || !strcmp(s, "u") || !strcmp(s, "3")) return 1;
    int c = 0;
    for (int k = v + 1; k < p->n && !is_vow_sym(p->v[k].s); k++) c++;
    return c >= 2;
}

static void rules_word(const char *w, phvec *out)
{
    int n0 = out->n, n = (int)strlen(w);
    for (int i = 0; i < n;) {
        const lrule *best = NULL;
        for (size_t r = 0; r < sizeof RULES / sizeof *RULES; r++) {
            const lrule *R = &RULES[r];
            size_t ml = strlen(R->match);
            if (strncmp(w + i, R->match, ml)) continue;
            if (!match_right(R->right, w, i + (int)ml)) continue;
            if (!match_left(R->left, w, i - 1)) continue;
            best = R;
            break;
        }
        if (!best) { i++; continue; }
        const char *p = best->out;
        while (*p) {
            while (*p == ' ') p++;
            if (!*p) break;
            char t[8];
            int m = 0;
            while (*p && *p != ' ' && m < 7) t[m++] = *p++;
            t[m] = 0;
            pv_push(out, t, 0);
        }
        i += (int)strlen(best->match);
    }

    /* tônica */
    int vs[64], nv = 0;
    for (int k = n0; k < out->n && nv < 64; k++) if (is_vow_sym(out->v[k].s)) vs[nv++] = k;
    if (nv == 0) return;
    int st = 0;
    static const struct { const char *suf; int back; } SST[] = {
        /* back: quantas sílabas antes do fim fica a tônica (contando o sufixo) */
        { "tion", 2 }, { "sion", 2 }, { "cian", 2 }, { "tial", 2 }, { "cial", 2 }, { "ious", 2 },
        { "ic", 2 }, { "ics", 2 }, { "ical", 3 }, { "ity", 3 }, { "ify", 3 }, { "ian", 2 },
        { "eer", 1 }, { "ese", 1 }, { "ique", 1 }, { "ette", 1 }, { "oon", 1 },
    };
    int found = 0;
    for (size_t k = 0; k < sizeof SST / sizeof *SST && !found; k++) {
        int sl = (int)strlen(SST[k].suf);
        if (n > sl && !strcmp(w + n - sl, SST[k].suf)) {
            st = nv - SST[k].back;
            found = 1;
        }
    }
    if (!found) {
        if (nv <= 2) st = 0;
        else st = heavy(out, vs[nv - 2]) ? nv - 2 : nv - 3;
    }
    if (st < 0) st = 0;
    if (st >= nv) st = nv - 1;
    out->v[vs[st]].stress = 1;
    /* átonas curtas e frouxas viram schwa (lemon, sofa), menos i/u/3 e ditongos */
    for (int k = 0; k < nv; k++) {
        if (k == st) continue;
        ph_t *x = &out->v[vs[k]];
        int diph = vs[k] + 1 < out->n && (!strcmp(out->v[vs[k] + 1].s, "Y") || !strcmp(out->v[vs[k] + 1].s, "W"));
        if (diph) continue;
        if (strchr("E{AVO", x->s[0]) && !x->s[1]) strcpy(x->s, "@");
    }
}

/* ---------------------------------------------------------------- palavra */

void g2p_en_word(const rose_data *d, const char *word, phvec *out)
{
    int start = out->n;
    char w[128];
    const char *v = kv_find(d->lex, d->nlex, word);   /* nomes de letras "a_" e afins */
    size_t wl = strlen(word);
    if (v) push_arpa(v, out);
    else if (wl == 3 && word[1] == '_' && word[2] == 's') {
        /* plural de letra soletrada: CDs = c d's */
        char k[3] = { word[0], '_', 0 };
        const char *lv = kv_find(d->lex, d->nlex, k);
        if (lv) {
            push_arpa(lv, out);
            const char *l = out->n > start ? out->v[out->n - 1].s : "";
            if (sibilant_sym(l)) { pv_push(out, "I", 0); pv_push(out, "z", 0); }
            else pv_push(out, "z", 0);
        }
    } else if (fold_ascii(word, w, sizeof w) > 0) {
        v = kv_find(d->weak, d->nweak, w);
        if (!v) v = lookup(d, w);
        if (v) push_arpa(v, out);
        else if (!derived(d, w, out)) rules_word(w, out);
    }
    if (out->n > start) out->v[start].wstart = 1;
}

/* ---------------------------------------------------------------- frase */

static int vowelish_sym(const char *s)
{
    return is_vow_sym(s) || !strcmp(s, "Y") || !strcmp(s, "W") || !strcmp(s, "R") || !strcmp(s, "j") || !strcmp(s, "w");
}

/* depois de i vem n silábico no fim da palavra: @/I átono + n (button, certain) */
static int syl_n_after(const phvec *p, int i)
{
    const ph_t *nx = i + 1 < p->n ? &p->v[i + 1] : NULL;
    return nx && !nx->stress && !nx->wstart && (!strcmp(nx->s, "@") || !strcmp(nx->s, "I")) &&
           i + 2 < p->n && !strcmp(p->v[i + 2].s, "n") && (i + 3 >= p->n || p->v[i + 3].wstart);
}

void g2p_en_postlex(const rose_data *d, phvec *p)
{
    /* r depois de vogal e sem vogal em seguida na palavra (door, park, here):
       vira semivogal de saída, como o Y de "my" - a vogal desliza para o r,
       sem um r consoante esperando outra vogal */
    if (EN_ON(d, EN_RHOTIC))
        for (int i = 1; i < p->n; i++) {
            ph_t *a = &p->v[i];
            if (strcmp(a->s, "r") || a->wstart || !is_vow_sym(p->v[i - 1].s)) continue;
            if (i + 1 < p->n && !p->v[i + 1].wstart && is_vow_sym(p->v[i + 1].s)) continue;
            strcpy(a->s, "R");
        }
    int n = p->n;
    for (int i = 0; i < n; i++) {
        ph_t *a = &p->v[i];
        ph_t *nx = i + 1 < n ? &p->v[i + 1] : NULL;
        ph_t *pv = i > 0 ? &p->v[i - 1] : NULL;

        /* "the" antes de vogal: [Di] (the apple) */
        if (a->wstart && !strcmp(a->s, "D") && nx && !strcmp(nx->s, "@") &&
            i + 2 < n && p->v[i + 2].wstart && is_vow_sym(p->v[i + 2].s))
            strcpy(nx->s, "i");

        /* t/d batido: entre vogal (ou r) e vogal átona, sem começar palavra
           tônica (water, city, get it, ladder) */
        if ((!strcmp(a->s, "t") || !strcmp(a->s, "d")) && pv && nx && !nx->stress &&
            is_vow_sym(nx->s) && (vowelish_sym(pv->s) || !strcmp(pv->s, "r")) &&
            !a->wstart && !(nx->wstart && nx->stress) &&
            !(EN_ON(d, EN_FINALS) && syl_n_after(p, i)))
            strcpy(a->s, "4");

        /* oclusiva surda aspirada: começo de palavra ou antes de tônica,
           não depois de s (pin, top, attack; mas spin, stop) */
        if ((!strcmp(a->s, "p") || !strcmp(a->s, "t") || !strcmp(a->s, "k")) &&
            !(pv && !a->wstart && !strcmp(pv->s, "s"))) {
            int k = i + 1;
            if (k < n && !p->v[k].wstart && (!strcmp(p->v[k].s, "r") || !strcmp(p->v[k].s, "l") ||
                                             !strcmp(p->v[k].s, "w") || !strcmp(p->v[k].s, "j"))) k++;
            if (k < n && is_vow_sym(p->v[k].s) && !p->v[k].wstart && (a->wstart || p->v[k].stress)) {
                char t[8];
                strcpy(t, a->s);
                strcat(t, "_h");
                strcpy(a->s, t);
            }
        }

        /* tr e dr africados: tree = "chree", dream = "jream" */
        if (EN_ON(d, EN_TRDR) && nx && !nx->wstart && !strcmp(nx->s, "r") &&
            !(pv && !a->wstart && (!strcmp(pv->s, "s") || !strcmp(pv->s, "n")))) {   /* street, hundred: não */
            if (!strcmp(a->s, "t") || !strcmp(a->s, "t_h")) strcpy(a->s, "tS");
            else if (!strcmp(a->s, "d")) strcpy(a->s, "dZ");
        }

        /* l escuro em fim de sílaba: antes de consoante ou no fim da palavra */
        if (!strcmp(a->s, "l") && !a->wstart && (!nx || nx->wstart || !vowelish_sym(nx->s)))
            strcpy(a->s, "5");
    }

    if (!EN_ON(d, EN_FINALS)) return;
    for (int i = 0; i < p->n; i++) {
        ph_t *a = &p->v[i];
        ph_t *nx = i + 1 < p->n ? &p->v[i + 1] : NULL;
        ph_t *pv = i > 0 ? &p->v[i - 1] : NULL;
        int wend = !nx || nx->wstart;

        /* t antes de n silábico: glote no lugar (button, mountain, certain) */
        if (!strcmp(a->s, "t") && !a->wstart && pv && syl_n_after(p, i) &&
            (vowelish_sym(pv->s) || !strcmp(pv->s, "n") || !strcmp(pv->s, "r"))) {
            strcpy(a->s, "t_?");
            continue;
        }
        /* nt antes de vogal átona: o t some (winter, twenty, internet, want it) */
        if (!strcmp(a->s, "t") && !a->wstart && pv && !strcmp(pv->s, "n") && nx && !nx->stress &&
            is_vow_sym(nx->s) && !(nx->wstart && nx->stress)) {
            memmove(a, a + 1, (size_t)(p->n - i - 1) * sizeof *a);
            p->n--;
            i--;
            continue;
        }
        /* fim de palavra antes de consoante: t vira glote, p/k sem soltura
           (what time, that boy, stop now, look back) */
        if (wend && nx && !vowelish_sym(nx->s) && strcmp(nx->s, "_") && pv && !a->wstart) {
            if (!strcmp(a->s, "t")) strcpy(a->s, "t_?");
            else if (!strcmp(a->s, "p")) strcpy(a->s, "p_}");
            else if (!strcmp(a->s, "k")) strcpy(a->s, "k_}");
        }
    }
}
