/* Números por extenso em português do Brasil. */
#include <string.h>
#include "internal.h"

static const char *U[20] = {
    "zero", "um", "dois", "três", "quatro", "cinco", "seis", "sete", "oito",
    "nove", "dez", "onze", "doze", "treze", "catorze", "quinze", "dezesseis",
    "dezessete", "dezoito", "dezenove"
};
static const char *T[10] = {
    "", "", "vinte", "trinta", "quarenta", "cinquenta", "sessenta",
    "setenta", "oitenta", "noventa"
};
static const char *H[10] = {
    "", "cento", "duzentos", "trezentos", "quatrocentos", "quinhentos",
    "seiscentos", "setecentos", "oitocentos", "novecentos"
};
static const char *HF[10] = {
    "", "cento", "duzentas", "trezentas", "quatrocentas", "quinhentas",
    "seiscentas", "setecentas", "oitocentas", "novecentas"
};

static void unit(int u, int fem, strbuf *o)
{
    if (fem && u == 1) sb_word(o, "uma");
    else if (fem && u == 2) sb_word(o, "duas");
    else sb_word(o, U[u]);
}

static void group(int g, int fem, strbuf *o)
{
    if (g == 100) { sb_word(o, "cem"); return; }
    int h = g / 100, r = g % 100;
    if (h) {
        sb_word(o, fem ? HF[h] : H[h]);
        if (r) sb_word(o, "e");
    }
    if (r) {
        if (r < 20) unit(r, fem, o);
        else {
            sb_word(o, T[r / 10]);
            if (r % 10) { sb_word(o, "e"); unit(r % 10, fem, o); }
        }
    }
}

void num_cardinal(uint64_t n, int fem, strbuf *o)
{
    static const char *S1[] = { "", "mil", "milhão", "bilhão", "trilhão", "quatrilhão", "quintilhão" };
    static const char *SP[] = { "", "mil", "milhões", "bilhões", "trilhões", "quatrilhões", "quintilhões" };
    if (n == 0) { sb_word(o, "zero"); return; }

    int g[7], ng = 0;
    while (n && ng < 7) { g[ng++] = (int)(n % 1000); n /= 1000; }

    int low = 0;
    while (low < ng && g[low] == 0) low++;

    for (int k = ng - 1; k >= 0; k--) {
        if (!g[k]) continue;
        /* "mil e cem", "dois mil e cinco", mas "mil duzentos e trinta" */
        if (k < ng - 1 && k == low && (g[k] < 100 || g[k] % 100 == 0))
            sb_word(o, "e");
        if (k == 1 && g[k] == 1) { sb_word(o, "mil"); continue; }
        group(g[k], k <= 1 ? fem : 0, o);
        if (k >= 1) sb_word(o, g[k] == 1 ? S1[k] : SP[k]);
    }
}

static const char *OU[10] = {
    "", "primeiro", "segundo", "terceiro", "quarto", "quinto", "sexto",
    "sétimo", "oitavo", "nono"
};
static const char *OT[10] = {
    "", "décimo", "vigésimo", "trigésimo", "quadragésimo", "quinquagésimo",
    "sexagésimo", "septuagésimo", "octogésimo", "nonagésimo"
};
static const char *OH[10] = {
    "", "centésimo", "ducentésimo", "trecentésimo", "quadringentésimo",
    "quingentésimo", "sexcentésimo", "septingentésimo", "octingentésimo",
    "noningentésimo"
};

void num_ordinal(unsigned n, int fem, strbuf *o)
{
    if (n == 0 || n > 999) { num_cardinal(n, fem, o); return; }
    const char *w[3];
    int k = 0;
    if (n / 100) w[k++] = OH[n / 100];
    if ((n / 10) % 10) w[k++] = OT[(n / 10) % 10];
    if (n % 10) w[k++] = OU[n % 10];
    for (int i = 0; i < k; i++) {
        char tmp[64];
        strncpy(tmp, w[i], sizeof tmp - 1);
        tmp[sizeof tmp - 1] = 0;
        size_t l = strlen(tmp);
        if (fem && l && tmp[l - 1] == 'o') tmp[l - 1] = 'a';
        sb_word(o, tmp);
    }
}
