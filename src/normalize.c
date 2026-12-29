/*
 * Normalização: texto UTF-8 -> lista de palavras (minúsculas) e pausas.
 * Números, datas, horas, moeda, porcentagem, ordinais, siglas,
 * abreviações e símbolos (com níveis de pontuação do NVDA).
 */
#include <stdlib.h>
#include <string.h>
#include "internal.h"

enum { CUR_NONE, CUR_BRL, CUR_USD, CUR_EUR, CUR_GBP };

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
    if (brk == BRK_NONE) return;
    if (o->n == 0) return;
    item *last = &o->v[o->n - 1];
    if (last->type == IT_BREAK) {
        if (brk > last->brk) last->brk = brk;
        return;
    }
    push_item(o, IT_BREAK, NULL, brk);
}

static int isalnum_cp(uint32_t c) { return uc_isalpha(c) || uc_isdigit(c); }

/* ---- contexto ----
 * Formatos ambíguos (12:44, 12/10/2026, XXI) só são interpretados quando o
 * texto confirma: "às 12:44", "dia 12/10", "século XXI". Sem pista, leitura
 * literal. Uma expansão também vale para a seguinte ligada por "e", "a",
 * "às"...: "das 10:00 às 12:00", "séculos XIX e XX". */
enum { CTX_NONE, CTX_TIME, CTX_DATE, CTX_ROM_CARD, CTX_ROM_ORD, CTX_ROM_ORDF };
typedef struct { int end, kind; } nctx;

/* k-ésima palavra antes da posição atual (0 = a última), sem atravessar pausa */
static const char *prevw(const itemvec *o, int k)
{
    for (int i = o->n - 1; i >= 0; i--) {
        if (o->v[i].type == IT_BREAK) return NULL;
        if (k-- == 0) return o->v[i].text;
    }
    return NULL;
}

/* palavra antes de uma vírgula: "segunda, 12/10" */
static const char *prevw_comma(const itemvec *o)
{
    int i = o->n - 1;
    if (i < 1 || o->v[i].type != IT_BREAK || o->v[i].brk > BRK_COMMA) return NULL;
    return o->v[i - 1].type == IT_WORD ? o->v[i - 1].text : NULL;
}

static int in_list(const char *w, const char *const *l)
{
    if (!w) return 0;
    for (; *l; l++) if (!strcmp(w, *l)) return 1;
    return 0;
}

static const char *const CHAIN_W[] = { "e", "a", "à", "às", "ao", "aos", "até", "ou", NULL };

/* continuação de uma expansão anterior do mesmo tipo? */
static int chained(const itemvec *o, const nctx *x, int kind)
{
    if (x->kind != kind || x->end <= 0 || x->end > o->n) return 0;
    for (int i = x->end; i < o->n; i++) if (o->v[i].type == IT_BREAK) return 0;
    if (o->n == x->end) return 1;                     /* 10:00-12:00 */
    return o->n - x->end == 1 && in_list(o->v[o->n - 1].text, CHAIN_W);
}

/* palavra (só letras, minúsculas) que começa em c[k], pulando um espaço */
static int word_after(const uint32_t *c, int n, int k, char *w, int wl, int *end)
{
    if (k < n && c[k] == ' ') k++;
    int s = k, m = 0;
    while (k < n && uc_isalpha(c[k])) k++;
    if (k == s) return 0;
    for (int q = s; q < k && m < wl - 1; q++) {
        uint32_t lc = uc_lower(c[q]);
        if (lc >= 128) return 0;
        w[m++] = (char)lc;
    }
    w[m] = 0;
    *end = k;
    return 1;
}

static const char *const TIME_BEFORE[] = {
    "às", "as", "das", "até", "desde", "pelas", "entre", "hora", "horas",
    "horário", "horários", NULL
};
static const char *const TIME_AFTER[] = { "h", "hs", "hr", "hrs", "hora", "horas", NULL };
static const char *const WEEKDAYS[] = {
    "segunda", "terça", "quarta", "quinta", "sexta", "sábado", "domingo",
    "feira", "hoje", "ontem", "amanhã", NULL
};
/* data com dia, mês e ano */
static const char *const DATE3_BEFORE[] = {
    "dia", "dias", "em", "de", "desde", "até", "entre", "no", "data", "datas",
    "datado", "datada", "vencimento", "nascimento", "nascido", "nascida", NULL
};
/* dia e mês sem ano ("1/2" é ambíguo demais): só com pista forte */
static const char *const DATE2_BEFORE[] = { "dia", "dias", NULL };

static int time_ctx(const itemvec *o, const nctx *x)
{
    return in_list(prevw(o, 0), TIME_BEFORE) || chained(o, x, CTX_TIME);
}

static int date_ctx(const itemvec *o, const nctx *x, int with_year)
{
    const char *p = prevw(o, 0);
    if (in_list(p, with_year ? DATE3_BEFORE : DATE2_BEFORE) || in_list(p, WEEKDAYS)) return 1;
    if (in_list(prevw_comma(o), WEEKDAYS)) return 1;
    return chained(o, x, CTX_DATE);
}

/* ---- letras ---- */

static const char *letter_name(uint32_t c)
{
    static const char *names[26] = {
        "á", "bê", "cê", "dê", "é", "éfe", "gê", "agá", "i", "jóta", "cá",
        "éle", "ême", "êne", "ó", "pê", "quê", "érre", "ésse", "tê", "u",
        "vê", "dáblio", "xis", "ípsilon", "zê"
    };
    c = uc_lower(c);
    if (c >= 'a' && c <= 'z') return names[c - 'a'];
    switch (c) {
    case 0xE7: return "cê cedilha";
    case 0xE1: case 0xE0: case 0xE2: case 0xE3: return "á";
    case 0xE9: case 0xEA: return "é";
    case 0xED: return "i";
    case 0xF3: case 0xF4: case 0xF5: return "ó";
    case 0xFA: case 0xFC: return "u";
    }
    return NULL;
}

/* Nome de um caractere sozinho (soletrando, digitando): "o" é "ó", não o artigo. */
static const char *char_name(uint32_t c)
{
    c = uc_lower(c);
    switch (c) {
    case 0xE1: return "á agudo";
    case 0xE0: return "á crase";
    case 0xE2: return "á circunflexo";
    case 0xE3: return "á til";
    case 0xE4: return "á trema";
    case 0xE5: return "á com anel";
    case 0xE6: return "á é ligados";
    case 0xE9: return "é agudo";
    case 0xE8: return "é grave";
    case 0xEA: return "ê circunflexo";
    case 0xEB: return "é trema";
    case 0xED: return "i agudo";
    case 0xEC: return "i grave";
    case 0xEE: return "i circunflexo";
    case 0xEF: return "i trema";
    case 0xF3: return "ó agudo";
    case 0xF2: return "ó grave";
    case 0xF4: return "ô circunflexo";
    case 0xF5: return "ó til";
    case 0xF6: return "ó trema";
    case 0xF8: return "ó cortado";
    case 0xFA: return "u agudo";
    case 0xF9: return "u grave";
    case 0xFB: return "u circunflexo";
    case 0xFC: return "u trema";
    case 0xFD: return "ípsilon agudo";
    case 0xF1: return "êne til";
    case 0xE7: return "cê cedilha";
    case 0xDF: return "ésse alemão";
    }
    static const char *greek[] = {
        "alfa", "beta", "gama", "delta", "épsilon", "zeta", "eta", "teta", "iota", "capa",
        "lambda", "mi", "ni", "csi", "ômicron", "pi", "rô", "sigma final", "sigma", "tau",
        "ípsilon", "fi", "qui", "psi", "ômega"
    };
    if (c >= 0x3B1 && c <= 0x3C9) return greek[c - 0x3B1];
    return letter_name(c);
}
static void spell(itemvec *o, const uint32_t *c, int n)
{
    for (int i = 0; i < n; i++) {
        const char *nm = letter_name(c[i]);
        if (nm) emit_words(o, nm);
    }
}

static uint32_t base_letter(uint32_t c)
{
    c = uc_lower(c);
    switch (c) {
    case 0xE1: case 0xE0: case 0xE2: case 0xE3: return 'a';
    case 0xE9: case 0xEA: return 'e';
    case 0xED: return 'i';
    case 0xF3: case 0xF4: case 0xF5: return 'o';
    case 0xFA: case 0xFC: return 'u';
    case 0xE7: return 'c';
    }
    return c;
}

static int isv(uint32_t c)
{
    c = base_letter(c);
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y';
}

static int onset2(uint32_t a, uint32_t b)
{
    a = base_letter(a); b = base_letter(b);
    return a < 128 && strchr("pbtdcgfvk", (int)a) && (b == 'l' || b == 'r');
}

/* Sigla em maiúsculas: dá para ler como palavra? (ONU sim, CPF/IBGE não) */
static int pronounceable(const uint32_t *c, int n)
{
    int hasv = 0, hasc = 0;
    for (int k = 0; k < n; k++) { if (isv(c[k])) hasv = 1; else hasc = 1; }
    if (!hasv || !hasc) return 0;   /* EUA, UE: só vogais também soletra */
    for (int k = 0; k < n; k++) {
        if (isv(c[k])) continue;
        uint32_t b = base_letter(c[k]);
        if (k + 1 < n && isv(c[k + 1])) continue;
        if (k + 1 < n && base_letter(c[k + 1]) == 'h' && (b == 'c' || b == 'l' || b == 'n')) continue;
        if (k + 2 < n && onset2(c[k], c[k + 1]) && isv(c[k + 2])) continue;
        /* uma consoante de fim de sílaba, logo depois da vogal (ONU, Detran);
           duas seguidas (INSS, OMS) não */
        if (k > 0 && isv(c[k - 1]) && b < 128 && strchr("lrsmnzx", (int)b)) continue;
        return 0;
    }
    return 1;
}

/* ---- algarismos romanos ---- */

/* valor de I..MMMCMXCIX em maiúsculas e na forma canônica; 0 se não for */
static int roman_value(const uint32_t *c, int len)
{
    static const char *R[4][10] = {
        { "", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX" },
        { "", "X", "XX", "XXX", "XL", "L", "LX", "LXX", "LXXX", "XC" },
        { "", "C", "CC", "CCC", "CD", "D", "DC", "DCC", "DCCC", "CM" },
        { "", "M", "MM", "MMM", "", "", "", "", "", "" },
    };
    if (len < 1 || len > 15) return 0;
    char s[16];
    for (int k = 0; k < len; k++) {
        if (c[k] >= 128 || !strchr("IVXLCDM", (int)c[k])) return 0;
        s[k] = (char)c[k];
    }
    s[len] = 0;
    /* tenta as dezenas de milhar para baixo, casando o prefixo mais longo */
    int pos = 0, v = 0;
    for (int g = 3, mul = 1000; g >= 0; g--, mul /= 10) {
        int best = 0, bl = 0;
        for (int dgt = 1; dgt <= 9; dgt++) {
            size_t l = strlen(R[g][dgt]);
            if (l && (int)l > bl && !strncmp(s + pos, R[g][dgt], l)) { best = dgt; bl = (int)l; }
        }
        pos += bl;
        v += best * mul;
    }
    return pos == len ? v : 0;
}

static const char *const ROM_CARD_BEFORE[] = {
    "século", "séculos", "capítulo", "capítulos", "volume", "volumes", "parte",
    "partes", "tomo", "tomos", "ato", "atos", "livro", "fascículo", "título",
    "anexo", "anexos", "fase", "seção", "cena", NULL
};
static const char *const ROM_TITLES[] = {
    "rei", "rainha", "papa", "imperador", "imperatriz", "dom", "dona", "príncipe",
    "princesa", "czar", "czarina", "duque", "duquesa", "conde", "condessa", NULL
};
static const char *const ROM_TITLES_F[] = {
    "rainha", "imperatriz", "dona", "princesa", "czarina", "duquesa", "condessa", NULL
};
static const char *const ROM_NAMES[] = {
    "pedro", "joão", "paulo", "luís", "luiz", "henrique", "carlos", "jorge",
    "eduardo", "filipe", "felipe", "afonso", "manuel", "fernando", "bento", "pio",
    "leão", "gregório", "napoleão", "ricardo", "guilherme", "frederico",
    "francisco", "inocêncio", "clemente", "bonifácio", "urbano", "sebastião",
    "dinis", "alexandre", "nicolau", "ivan", "gustavo", "constantino", "justiniano",
    "otávio", "luís", "sancho", "jaime", "estêvão", "vítor", "humberto", "juan",
    "elizabeth", "isabel", "maria", "catarina", "vitória", "ana", "leonor", NULL
};
static const char *const ROM_NAMES_F[] = {
    "elizabeth", "isabel", "maria", "catarina", "vitória", "ana", "leonor", NULL
};

/* que leitura o contexto pede para o romano em c[..j)? */
static int roman_ctx(const uint32_t *c, int n, int j, const itemvec *o, const nctx *x)
{
    const char *p0 = prevw(o, 0), *p1 = prevw(o, 1);
    if (in_list(p0, ROM_CARD_BEFORE)) return CTX_ROM_CARD;
    /* D. Pedro II, Luís XIV, rei Fulano III, João Paulo II */
    if (in_list(p0, ROM_NAMES) || (p0 && in_list(p1, ROM_TITLES))) {
        int fem = in_list(p0, ROM_NAMES_F) || in_list(p1, ROM_TITLES_F);
        return fem ? CTX_ROM_ORDF : CTX_ROM_ORD;
    }
    /* I Guerra Mundial */
    char w[16];
    int we;
    if (word_after(c, n, j, w, sizeof w, &we) && !strcmp(w, "guerra")) return CTX_ROM_ORDF;
    for (int k = CTX_ROM_CARD; k <= CTX_ROM_ORDF; k++) if (chained(o, x, k)) return k;
    return CTX_NONE;
}

/* ---- nomes estrangeiros com trema ---- */

/* Müller, Schröder, Händel: ä/ö/ü (fora de gü/qü do português antigo) marcam
   palavra germânica, com acento na primeira sílaba. Escreve a forma
   aportuguesada ("míler" fica com "ll", que a g2p já trata) em *out. */
static int umlaut_word(const uint32_t *low, int ll, strbuf *out)
{
    int has = 0, acc = 0;
    for (int k = 0; k < ll; k++) {
        uint32_t ch = low[k];
        if (ch == 0xE4 || ch == 0xF6) has = 1;
        else if (ch == 0xFC && !(k > 0 && (low[k - 1] == 'g' || low[k - 1] == 'q'))) has = 1;
        else if (ch == 0xE1 || ch == 0xE9 || ch == 0xED || ch == 0xF3 || ch == 0xFA ||
                 ch == 0xE2 || ch == 0xEA || ch == 0xF4) acc = 1;
    }
    if (!has) return 0;
    int done = acc;   /* já tem acento gráfico: respeita */
    for (int k = 0; k < ll; k++) {
        uint32_t ch = low[k];
        int vow = ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u' ||
                  ch == 0xE4 || ch == 0xF6 || ch == 0xFC;
        if (vow && !done) {
            switch (ch) {
            case 'a': ch = 0xE1; break;
            case 'e': case 0xE4: ch = 0xE9; break;
            case 'i': case 0xFC: ch = 0xED; break;
            case 'o': ch = 0xF3; break;
            case 'u': ch = 0xFA; break;
            case 0xF6: ch = 0xEA; break;
            }
            done = 1;
        } else if (ch == 0xE4 || ch == 0xF6) ch = 'e';
        else if (ch == 0xFC && !(k > 0 && (low[k - 1] == 'g' || low[k - 1] == 'q'))) ch = 'i';
        sb_putcp(out, ch);
    }
    return 1;
}

/* ---- números ---- */

/* Unidade logo depois de um número: 5 m, 2 l, 30 °C, 1 km/h */
static const struct { const char *sym, *one, *many; } UNITS[] = {
    { "km/h", "quilômetro por hora", "quilômetros por hora" },
    { "°C", "grau célsios", "graus célsios" },
    { "°F", "grau fárenrráit", "graus fárenrráit" },
    { "°", "grau", "graus" },
    { "km", "quilômetro", "quilômetros" },
    { "cm", "centímetro", "centímetros" },
    { "mm", "milímetro", "milímetros" },
    { "m²", "metro quadrado", "metros quadrados" },
    { "m³", "metro cúbico", "metros cúbicos" },
    { "m", "metro", "metros" },
    { "kg", "quilo", "quilos" },
    { "mg", "miligrama", "miligramas" },
    { "g", "grama", "gramas" },
    { "ml", "mililitro", "mililitros" },
    { "mL", "mililitro", "mililitros" },
    { "l", "litro", "litros" },
    { "L", "litro", "litros" },
    { "ms", "milissegundo", "milissegundos" },
    { "min", "minuto", "minutos" },
    { "s", "segundo", "segundos" },
    { "TB", "terabáite", "terabáites" },
    { "GB", "gigabáite", "gigabáites" },
    { "MB", "megabáite", "megabáites" },
    { "KB", "quilobáite", "quilobáites" },
    { "kB", "quilobáite", "quilobáites" },
    { "GHz", "gigarrértis", "gigarrértis" },
    { "MHz", "megarrértis", "megarrértis" },
    { "kHz", "quilorrértis", "quilorrértis" },
    { "Hz", "rértis", "rértis" },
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
        if (k + sl < n && isalnum_cp(c[k + sl])) continue;   /* "5 mesas" não é 5 metros */
        *len = sl; *one = UNITS[u].one; *many = UNITS[u].many;
        return 1;
    }
    return 0;
}

static void say_digits(strbuf *b, const uint32_t *d, int n)
{
    for (int i = 0; i < n; i++)
        if (uc_isdigit(d[i])) num_cardinal((uint64_t)(d[i] - '0'), 0, b);
}

static uint64_t to_u64(const uint32_t *d, int n)
{
    uint64_t v = 0;
    for (int i = 0; i < n; i++) if (uc_isdigit(d[i])) v = v * 10 + (d[i] - '0');
    return v;
}

/* Inteiro "natural": dígitos soltos se tiver zero à esquerda ou for longo. */
static void say_int(strbuf *b, const uint32_t *d, int n, int fem)
{
    if (n > 15 || (n > 1 && d[0] == '0')) say_digits(b, d, n);
    else num_cardinal(to_u64(d, n), fem, b);
}

static void say_frac(strbuf *b, const uint32_t *d, int n)
{
    int z = 0;
    while (z < n && d[z] == '0') { sb_word(b, "zero"); z++; }
    if (z < n) {
        if (n - z <= 3) num_cardinal(to_u64(d + z, n - z), 0, b);
        else say_digits(b, d + z, n - z);
    }
}

static const char *MONTHS[13] = {
    "", "janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho",
    "agosto", "setembro", "outubro", "novembro", "dezembro"
};

/* Divide c[i..j) por um separador; devolve número de partes. */
static int split_parts(const uint32_t *c, int i, int j, uint32_t sep,
                       int *ps, int *pl, int max)
{
    int np = 0, s = i;
    for (int k = i; k <= j; k++) {
        if (k == j || c[k] == sep) {
            if (np < max) { ps[np] = s; pl[np] = k - s; }
            np++;
            s = k + 1;
        }
    }
    return np;
}

static int all_digits(const uint32_t *c, int s, int l)
{
    if (l == 0) return 0;
    for (int k = 0; k < l; k++) if (!uc_isdigit(c[s + k])) return 0;
    return 1;
}

static void say_time(strbuf *b, uint64_t h, uint64_t m, int has_m, uint64_t s, int has_s)
{
    num_cardinal(h, 1, b);
    sb_word(b, h == 1 ? "hora" : "horas");
    if (has_m && m) {
        sb_word(b, "e");
        num_cardinal(m, 0, b);
        sb_word(b, m == 1 ? "minuto" : "minutos");
    }
    if (has_s && s) {
        sb_word(b, "e");
        num_cardinal(s, 0, b);
        sb_word(b, s == 1 ? "segundo" : "segundos");
    }
}

static void say_currency(strbuf *b, int cur, uint64_t ip, int has_cents, uint64_t cents)
{
    static const char *one[] = { "", "real", "dólar", "euro", "libra" };
    static const char *many[] = { "", "reais", "dólares", "euros", "libras" };
    int fem = (cur == CUR_GBP);
    if (ip || !(has_cents && cents)) {
        num_cardinal(ip, fem, b);
        if (ip >= 1000000 && ip % 1000000 == 0) sb_word(b, "de");
        sb_word(b, ip == 1 ? one[cur] : many[cur]);
    }
    if (has_cents && cents) {
        if (ip) sb_word(b, "e");
        num_cardinal(cents, 0, b);
        sb_word(b, cents == 1 ? "centavo" : "centavos");
    }
}

/*
 * Lê um número a partir de c[i]. Devolve o índice seguinte.
 */
static int parse_number(const uint32_t *c, int n, int i, int *pending_cur, itemvec *o, nctx *x)
{
    strbuf b;
    sb_init(&b);
    int j = i, commas = 0;
    while (j < n) {
        if (uc_isdigit(c[j])) { j++; continue; }
        if ((c[j] == '.' || c[j] == ',' || c[j] == ':' || c[j] == '/') &&
            j + 1 < n && uc_isdigit(c[j + 1])) {
            if (c[j] == ',' && ++commas > 1) break;
            j++;
            continue;
        }
        break;
    }

    int has_slash = 0, has_colon = 0, has_dot = 0, comma_at = -1;
    for (int k = i; k < j; k++) {
        if (c[k] == '/') has_slash = 1;
        else if (c[k] == ':') has_colon = 1;
        else if (c[k] == '.') has_dot = 1;
        else if (c[k] == ',') comma_at = k;
    }

    int ps[8], pl[8];

    if (has_slash) {
        int np = split_parts(c, i, j, '/', ps, pl, 8);
        if ((np == 3 || np == 2) && pl[0] <= 2 && pl[1] <= 2 && (np == 2 || pl[2] == 2 || pl[2] == 4) &&
            all_digits(c, ps[0], pl[0]) && all_digits(c, ps[1], pl[1]) &&
            (np == 2 || all_digits(c, ps[2], pl[2])) && date_ctx(o, x, np == 3)) {
            uint64_t dd = to_u64(c + ps[0], pl[0]), mm = to_u64(c + ps[1], pl[1]);
            if (dd >= 1 && dd <= 31 && mm >= 1 && mm <= 12) {
                if (dd == 1) sb_word(&b, "primeiro"); else num_cardinal(dd, 0, &b);
                sb_word(&b, "de");
                sb_word(&b, MONTHS[mm]);
                if (np == 3) {
                    sb_word(&b, "de");
                    num_cardinal(to_u64(c + ps[2], pl[2]), 0, &b);
                }
                emit_sb(o, &b);
                sb_free(&b);
                x->end = o->n; x->kind = CTX_DATE;
                return j;
            }
        }
        for (int k = 0; k < np && k < 8; k++) {
            if (k) sb_word(&b, "barra");
            say_int(&b, c + ps[k], pl[k], 0);
        }
        emit_sb(o, &b);
        sb_free(&b);
        return j;
    }

    if (has_colon) {
        int np = split_parts(c, i, j, ':', ps, pl, 8);
        if ((np == 2 || np == 3) && pl[0] <= 2 && pl[1] == 2 && (np == 2 || pl[2] == 2)) {
            uint64_t h = to_u64(c + ps[0], pl[0]), m = to_u64(c + ps[1], pl[1]);
            uint64_t s = np == 3 ? to_u64(c + ps[2], pl[2]) : 0;
            char w[8];
            int we = j, after = word_after(c, n, j, w, sizeof w, &we) && in_list(w, TIME_AFTER) &&
                                !(we < n && isalnum_cp(c[we]));
            if (h < 24 && m < 60 && s < 60 && (after || time_ctx(o, x))) {
                say_time(&b, h, m, 1, s, np == 3);
                emit_sb(o, &b);
                sb_free(&b);
                x->end = o->n; x->kind = CTX_TIME;
                return after ? we : j;
            }
        }
        for (int k = 0; k < np && k < 8; k++) {
            if (k) sb_word(&b, "dois pontos");
            say_int(&b, c + ps[k], pl[k], 0);
        }
        emit_sb(o, &b);
        sb_free(&b);
        return j;
    }

    /* parte inteira e fracionária */
    int int_end = comma_at >= 0 ? comma_at : j;
    int frac_s = comma_at >= 0 ? comma_at + 1 : j;
    int frac_l = j - frac_s;
    uint32_t idig[64];
    int ni = 0;
    int dot_decimal = 0;

    if (has_dot) {
        int np = split_parts(c, i, int_end, '.', ps, pl, 8);
        int thousands = np >= 2 && np <= 8 && pl[0] >= 1 && pl[0] <= 3;
        for (int k = 1; k < np && k < 8 && thousands; k++) if (pl[k] != 3) thousands = 0;
        if (np > 8) thousands = 0;
        if (thousands) {
            for (int k = i; k < int_end && ni < 64; k++) if (uc_isdigit(c[k])) idig[ni++] = c[k];
        } else if (np == 2 && comma_at < 0) {
            /* 1.5 -> "um ponto cinco" */
            for (int k = ps[0]; k < ps[0] + pl[0] && ni < 64; k++) idig[ni++] = c[k];
            frac_s = ps[1];
            frac_l = pl[1];
            dot_decimal = 1;
        } else {
            /* 192.168.0.1 e afins */
            for (int k = 0; k < np && k < 8; k++) {
                if (k) sb_word(&b, "ponto");
                say_int(&b, c + ps[k], pl[k], 0);
            }
            if (comma_at >= 0) { sb_word(&b, "vírgula"); say_frac(&b, c + frac_s, frac_l); }
            emit_sb(o, &b);
            sb_free(&b);
            *pending_cur = CUR_NONE;
            return j;
        }
    } else {
        for (int k = i; k < int_end && ni < 64; k++) idig[ni++] = c[k];
    }

    int has_frac = (comma_at >= 0 || dot_decimal) && frac_l > 0;

    /* moeda */
    if (*pending_cur != CUR_NONE) {
        uint64_t cents = 0;
        int has_c = 0;
        if (has_frac && frac_l <= 2) {
            cents = to_u64(c + frac_s, frac_l);
            if (frac_l == 1) cents *= 10;
            has_c = 1;
        }
        if (has_frac && frac_l > 2) {
            say_int(&b, idig, ni, 0);
            sb_word(&b, "vírgula");
            say_frac(&b, c + frac_s, frac_l);
            static const char *many[] = { "", "reais", "dólares", "euros", "libras" };
            sb_word(&b, many[*pending_cur]);
        } else {
            say_currency(&b, *pending_cur, to_u64(idig, ni), has_c, cents);
        }
        *pending_cur = CUR_NONE;
        emit_sb(o, &b);
        sb_free(&b);
        return j;
    }

    /* sufixos: 10h30, 1º, 2ª, 50% */
    if (!has_frac && j < n && (c[j] == 'h' || c[j] == 'H') &&
        !(j + 1 < n && uc_isalpha(c[j + 1]))) {
        uint64_t h = to_u64(idig, ni);
        int k = j + 1, ml = 0;
        while (k + ml < n && ml < 2 && uc_isdigit(c[k + ml])) ml++;
        if (h < 24) {
            uint64_t m = ml ? to_u64(c + k, ml) : 0;
            if (m < 60 && !(k + ml < n && isalnum_cp(c[k + ml]))) {
                say_time(&b, h, m, ml > 0, 0, 0);
                emit_sb(o, &b);
                sb_free(&b);
                x->end = o->n; x->kind = CTX_TIME;
                return k + ml;
            }
        }
    }

    if (!has_frac && j < n && (c[j] == 0xBA || c[j] == 0xAA)) {
        num_ordinal((unsigned)to_u64(idig, ni), c[j] == 0xAA, &b);
        emit_sb(o, &b);
        sb_free(&b);
        return j + 1;
    }

    say_int(&b, idig, ni, 0);
    if (has_frac) {
        sb_word(&b, dot_decimal ? "ponto" : "vírgula");
        say_frac(&b, c + frac_s, frac_l);
    }

    int k = j;
    if (k < n && c[k] == ' ') k++;
    if (k < n && c[k] == '%') {
        sb_word(&b, "por cento");
        j = k + 1;
    } else {
        int ul;
        const char *u1, *un;
        if (unit_at(c, n, k, &ul, &u1, &un)) {
            sb_word(&b, (!has_frac && to_u64(idig, ni) == 1) ? u1 : un);
            j = k + ul;
        }
    }
    emit_sb(o, &b);
    sb_free(&b);
    return j;
}

/* ---- palavras ---- */

static int parse_word(const rose_data *d, const uint32_t *c, int n, int i,
                      int *pending_cur, itemvec *o, nctx *x)
{
    int j = i;
    while (j < n && uc_isalpha(c[j])) j++;
    int len = j - i;

    /* palavra composta que está inteira no léxico: e-mail */
    if (j + 1 < n && c[j] == '-' && uc_isalpha(c[j + 1])) {
        int j2 = j;
        while (j2 + 1 < n && c[j2] == '-' && uc_isalpha(c[j2 + 1])) {
            j2++;
            while (j2 < n && uc_isalpha(c[j2])) j2++;
        }
        strbuf h;
        sb_init(&h);
        for (int k = i; k < j2; k++) sb_putcp(&h, uc_lower(c[k]));
        if (kv_find(d->lex, d->nlex, h.s)) {
            push_item(o, IT_WORD, h.s, 0);
            sb_free(&h);
            return j2;
        }
        sb_free(&h);
    }

    uint32_t low[128];
    int ll = len < 128 ? len : 127;
    int allupper = len >= 2;
    strbuf w;
    sb_init(&w);
    for (int k = 0; k < len; k++) {
        if (!uc_isupper(c[i + k])) allupper = 0;
        uint32_t lc = uc_lower(c[i + k]);
        if (k < ll) low[k] = lc;
        sb_putcp(&w, lc);
    }

    /* R$ 10, US$ 5 */
    if (j < n && c[j] == '$' && (!strcmp(w.s, "r") || !strcmp(w.s, "us"))) {
        int k = j + 1;
        if (k < n && c[k] == ' ') k++;
        if (k < n && uc_isdigit(c[k])) {
            *pending_cur = !strcmp(w.s, "r") ? CUR_BRL : CUR_USD;
            sb_free(&w);
            return j + 1;
        }
    }

    /* D. Pedro, D. Maria: "dom"/"dona" só antes de nome de nobre conhecido
       (em "Maria D. Silva" o D. é inicial) */
    if (len == 1 && c[i] == 'D' && j + 2 < n && c[j] == '.' && c[j + 1] == ' ' && uc_isupper(c[j + 2])) {
        strbuf nx;
        sb_init(&nx);
        for (int k = j + 2; k < n && uc_isalpha(c[k]); k++) sb_putcp(&nx, uc_lower(c[k]));
        int royal = in_list(nx.s, ROM_NAMES), fem = in_list(nx.s, ROM_NAMES_F);
        sb_free(&nx);
        if (royal) {
            push_item(o, IT_WORD, fem ? "dona" : "dom", 0);
            sb_free(&w);
            return j + 1;
        }
    }

    /* abreviação com ponto ou indicador ordinal: "sr.", "nº" */
    if (j < n && (c[j] == '.' || c[j] == 0xBA || c[j] == 0xAA)) {
        strbuf key;
        sb_init(&key);
        sb_puts(&key, w.s);
        sb_putcp(&key, c[j]);
        const char *v = kv_find(d->abbr, d->nabbr, key.s);
        sb_free(&key);
        if (v) {
            emit_words(o, v);
            sb_free(&w);
            /* "etc." no fim da frase ainda encerra a frase */
            int k = j + 1;
            while (k < n && c[k] == ' ') k++;
            if (c[j] == '.' && (k >= n || c[k] == '\n')) emit_break(o, BRK_PERIOD);
            return j + 1;
        }
    }

    /* algarismo romano, só com contexto: século XXI, D. Pedro II, II Guerra */
    /* "Maria D. Silva": letra com ponto antes de outro nome é inicial */
    int initial = len == 1 && j + 2 < n && c[j] == '.' && c[j + 1] == ' ' && uc_isupper(c[j + 2]);
    if (len <= 9 && !initial) {
        int rv = roman_value(c + i, len);
        int kind = rv > 0 ? roman_ctx(c, n, j, o, x) : CTX_NONE;
        if (kind != CTX_NONE) {
            strbuf r;
            sb_init(&r);
            if (kind == CTX_ROM_CARD || rv > 10) num_cardinal((uint64_t)rv, 0, &r);
            else num_ordinal((unsigned)rv, kind == CTX_ROM_ORDF, &r);
            emit_sb(o, &r);
            sb_free(&r);
            sb_free(&w);
            x->end = o->n; x->kind = kind;
            return j;
        }
    }

    /* plural de sigla: ONGs, CDs, PMs */
    int plural = 0;
    if (len >= 3 && len < 128 && c[i + len - 1] == 's') {
        plural = 1;
        for (int k = 0; k < len - 1; k++) if (!uc_isupper(c[i + k])) plural = 0;
    }
    if (plural) {
        int bl = ll - 1;
        strbuf base;
        sb_init(&base);
        for (int k = 0; k < bl; k++) sb_putcp(&base, low[k]);
        const char *ab = kv_find(d->abbr, d->nabbr, base.s);
        int n0 = o->n;
        if (ab) emit_words(o, ab);
        else if (!pronounceable(low, bl)) spell(o, low, bl);
        else push_item(o, IT_WORD, base.s, 0);
        sb_free(&base);
        if (o->n > n0 && o->v[o->n - 1].type == IT_WORD) {
            strbuf t;
            sb_init(&t);
            sb_puts(&t, o->v[o->n - 1].text);
            sb_putc(&t, 's');
            free(o->v[o->n - 1].text);
            o->v[o->n - 1].text = t.s;
        }
        sb_free(&w);
        return j;
    }

    const char *v = kv_find(d->abbr, d->nabbr, w.s);
    if (v) {
        emit_words(o, v);
        sb_free(&w);
        return j;
    }

    if (len == 1) {
        uint32_t lc = low[0];
        if (lc == 'a' || lc == 'e' || lc == 'o' || lc == 0xE0 || lc == 0xE9 || lc == 0xE1 || lc == 0xF3 || lc == 0xF4)
            push_item(o, IT_WORD, w.s, 0);
        else
            spell(o, low, 1);
        sb_free(&w);
        return j;
    }

    int hasv = 0;
    for (int k = 0; k < ll; k++) if (isv(low[k])) hasv = 1;
    if (!hasv || (allupper && len <= 6 && !pronounceable(low, ll))) {
        spell(o, low, ll);
        sb_free(&w);
        return j;
    }

    strbuf g;
    sb_init(&g);
    if (umlaut_word(low, ll, &g)) {
        push_item(o, IT_WORD, g.s, 0);
        sb_free(&g);
        sb_free(&w);
        return j;
    }
    sb_free(&g);

    push_item(o, IT_WORD, w.s, 0);
    sb_free(&w);
    return j;
}

/* ---- emojis (emoji.txt, do CLDR) ---- */

int emoji_match(const rose_data *d, const uint32_t *c, int n, int i, const char **name)
{
    if (!d->nemo || i >= n) return 0;
    /* chave sem seletores de variação, e onde cada caractere termina no texto */
    uint32_t key[16];
    int end[16], kl = 0;
    for (int j = i; j < n && kl < 16; j++) {
        if (c[j] == 0xFE0F || c[j] == 0xFE0E) { if (kl) end[kl - 1] = j + 1; continue; }
        key[kl] = c[j];
        end[kl] = j + 1;
        kl++;
    }
    if (!kl) return 0;
    /* primeira entrada que começa com key[0] (busca binária) */
    int lo = 0, hi = d->nemo;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (d->emo[m].cp[0] < key[0]) lo = m + 1; else hi = m;
    }
    int best = 0;
    for (int s = lo; s < d->nemo && d->emo[s].cp[0] == key[0]; s++) {
        const emodef *e = &d->emo[s];
        if (e->len > kl || e->len <= best) continue;
        int ok = 1;
        for (int k = 1; k < e->len; k++) if (e->cp[k] != key[k]) { ok = 0; break; }
        if (ok) { best = e->len; *name = e->text; }
    }
    return best ? end[best - 1] - i : 0;
}

/* nome do emoji lido como texto comum: maiúsculas, siglas (EUA, OK, SOS) */
static void emit_name(const rose_data *d, const char *name, itemvec *o)
{
    uint32_t *cc;
    int m = (int)utf8_to_cps(name, strlen(name), &cc);
    int pend = CUR_NONE;
    nctx x = { 0, CTX_NONE };
    for (int j = 0; j < m;) {
        if (uc_isalpha(cc[j])) j = parse_word(d, cc, m, j, &pend, o, &x);
        else j++;
    }
    free(cc);
}

/* ---- laço principal ---- */

void normalize(const rose_data *d, const char *utf8, int level, itemvec *o)
{
    if (d->lang == LANG_EN) { normalize_en(d, utf8, level, o); return; }
    uint32_t *c;
    int n = (int)utf8_to_cps(utf8, strlen(utf8), &c);

    /* um caractere sozinho (soletrar, digitar): nome da letra ou do símbolo,
       em qualquer nível de pontuação */
    {
        int a = 0, b = n;
        while (a < b && uc_isspace(c[a])) a++;
        while (b > a && uc_isspace(c[b - 1])) b--;
        if (b - a == 1 && !uc_isdigit(c[a])) {
            const char *nm = char_name(c[a]);
            if (!nm) {
                for (int s = 0; s < d->nsym; s++)
                    if (d->sym[s].len == 1 && d->sym[s].cp[0] == c[a]) { nm = d->sym[s].text; break; }
            }
            if (nm && *nm) {
                emit_words(o, nm);
                free(c);
                return;
            }
        }
    }
    n = translit(d, &c, n);
    int pending = CUR_NONE;
    nctx ctx = { 0, CTX_NONE };
    int i = 0;

    while (i < n) {
        uint32_t ch = c[i];

        if (ch == 0xFE0F || ch == 0xFE0E || ch == 0x200D || ch == 0xFEFF ||
            ch == 0x200B || ch == 0xAD) { i++; continue; }

        if (uc_isspace(ch)) {
            int nl = 0;
            while (i < n && uc_isspace(c[i])) { if (c[i] == '\n') nl++; i++; }
            if (nl >= 2) emit_break(o, BRK_PARA);
            continue;
        }

        /* tecla com número (1️⃣, #️⃣) */
        if (i + 1 < n && (c[i + 1] == 0xFE0F || c[i + 1] == 0x20E3) && (uc_isdigit(ch) || ch == '#' || ch == '*')) {
            const char *en = NULL;
            int el = emoji_match(d, c, n, i, &en);
            if (el > 1) { if (level >= 1) emit_name(d, en, o); i += el; continue; }
        }
        if (uc_isdigit(ch)) { i = parse_number(c, n, i, &pending, o, &ctx); continue; }
        if (uc_isalpha(ch)) { i = parse_word(d, c, n, i, &pending, o, &ctx); continue; }

        int prev_alpha = i > 0 && uc_isalpha(c[i - 1]);
        int next_alpha = i + 1 < n && uc_isalpha(c[i + 1]);

        /* guarda-chuva, d'água: separa palavras sem pausa */
        if ((ch == '-' || ch == 0x2010 || ch == '\'' || ch == 0x2019) && prev_alpha && next_alpha) {
            i++;
            continue;
        }
        /* arquivo.txt, www.site.com.br */
        if (ch == '.' && i > 0 && isalnum_cp(c[i - 1]) && i + 1 < n && isalnum_cp(c[i + 1])) {
            push_item(o, IT_WORD, "ponto", 0);
            i++;
            continue;
        }
        /* -5 */
        if ((ch == '-' || ch == 0x2212) && i + 1 < n && uc_isdigit(c[i + 1]) &&
            (i == 0 || !isalnum_cp(c[i - 1]))) {
            push_item(o, IT_WORD, "menos", 0);
            i++;
            continue;
        }
        /* $ 10, € 10, £ 10 */
        if (ch == '$' || ch == 0x20AC || ch == 0xA3) {
            int k = i + 1;
            if (k < n && c[k] == ' ') k++;
            if (k < n && uc_isdigit(c[k])) {
                pending = ch == '$' ? CUR_USD : ch == 0x20AC ? CUR_EUR : CUR_GBP;
                i++;
                continue;
            }
        }

        /* tabela de símbolos: casamento mais longo */
        const symdef *best = NULL;
        for (int s = 0; s < d->nsym; s++) {
            const symdef *sd = &d->sym[s];
            if (sd->len > n - i) continue;
            if (best && sd->len <= best->len) continue;
            int ok = 1;
            for (int k = 0; k < sd->len; k++) if (c[i + k] != sd->cp[k]) { ok = 0; break; }
            if (ok) best = sd;
        }
        /* emoji: vale quando é mais longo que o símbolo (tom de pele, família,
           bandeira); no empate fica o nome de symbols.txt ("joinha") */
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
        i++; /* símbolo desconhecido: ignora */
    }
    free(c);
}
