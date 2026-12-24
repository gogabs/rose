/*
 * Grafema -> fonema para português do Brasil.
 *
 * 1. léxico de exceções (lexicon.txt)
 * 2. unidades: vogais, consoantes e dígrafos (ch, lh, nh, qu, gu)
 * 3. ditongos decrescentes e nasais (ai, ei, ou, ão, õe...)
 * 4. divisão silábica e sílaba tônica (acento gráfico ou regra)
 * 5. letra -> fonema conforme posição na sílaba e tonicidade
 *
 * Fonemas em SAMPA (veja data/pt-BR/phonemes.txt).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

/* Erre em fim de sílaba: "R" (carioca/geral) ou "r" (tepe). */
#define CODA_R "R"

enum { A_NONE, A_ACUTE, A_CIRC, A_TILDE, A_GRAVE, A_DIAER };
enum { DG_CH = 0x110000, DG_LH, DG_NH, DG_QK, DG_QKW, DG_GG, DG_GGW, DG_TCH, DG_DJ };
enum { U_V, U_C };
enum { R_ONSET, R_NUC, R_GLIDE, R_CODA };

typedef struct {
    int type;
    uint32_t c;
    int acc;
    int role;
    int syl;
    int absorbed;
    int pos;      /* índice do caractere na palavra */
} unit;

/* vogais.txt: palavra inteira ou "-terminação" -> "aberta"/"fechada".
   Vale só para e/o tônico sem acento gráfico e não nasal; a terminação
   precisa conter a vogal tônica. Palavra inteira vence; depois a mais longa.
   Retorna 1 aberta, 0 fechada, -1 sem regra. */
static int vowel_quality(const rose_data *d, const char *word,
                         const uint32_t *cps, int n, int vpos)
{
    if (!d->nvq) return -1;
    const char *v = kv_find(d->vq, d->nvq, word);
    if (!v) {
        char key[128];
        for (int L = n - 1; L >= 1 && !v; L--) {
            if (n - L > vpos) break;  /* terminação não alcança a tônica */
            int o = 0;
            key[o++] = '-';
            for (int i = n - L; i < n && o < (int)sizeof key - 5; i++)
                o += utf8_encode(cps[i], key + o);
            key[o] = 0;
            v = kv_find(d->vq, d->nvq, key);
        }
    }
    if (!v) return -1;
    return v[0] == 'a' ? 1 : 0;
}

static uint32_t strip_acc(uint32_t c, int *acc)
{
    *acc = A_NONE;
    switch (c) {
    case 0xE1: *acc = A_ACUTE; return 'a';
    case 0xE0: *acc = A_GRAVE; return 'a';
    case 0xE2: *acc = A_CIRC;  return 'a';
    case 0xE3: *acc = A_TILDE; return 'a';
    case 0xE4: *acc = A_DIAER; return 'a';
    case 0xE9: *acc = A_ACUTE; return 'e';
    case 0xE8: *acc = A_GRAVE; return 'e';
    case 0xEA: *acc = A_CIRC;  return 'e';
    case 0xEB: *acc = A_DIAER; return 'e';
    case 0xED: *acc = A_ACUTE; return 'i';
    case 0xEC: *acc = A_GRAVE; return 'i';
    case 0xEE: *acc = A_CIRC;  return 'i';
    case 0xEF: *acc = A_DIAER; return 'i';
    case 0xF3: *acc = A_ACUTE; return 'o';
    case 0xF2: *acc = A_GRAVE; return 'o';
    case 0xF4: *acc = A_CIRC;  return 'o';
    case 0xF5: *acc = A_TILDE; return 'o';
    case 0xF6: *acc = A_DIAER; return 'o';
    case 0xFA: *acc = A_ACUTE; return 'u';
    case 0xF9: *acc = A_GRAVE; return 'u';
    case 0xFB: *acc = A_CIRC;  return 'u';
    case 0xFC: *acc = A_DIAER; return 'u';
    case 0xFD: *acc = A_ACUTE; return 'i';
    case 0xFF: return 'i';
    case 'y':  return 'i';
    case 0xF1: return 'n';
    }
    return c;
}

/* Letras latinas de outras línguas -> grafia que as regras do português
   leem de forma próxima. Reescreve cps (pode crescer: ß -> ss). */
static int fold_foreign(uint32_t **pc, int n)
{
    uint32_t *c = *pc;
    uint32_t *o = malloc(((size_t)n * 3 + 1) * sizeof *o);
    int m = 0;
#define PUT(s) do { const char *_s = (s); while (*_s) o[m++] = (unsigned char)*_s++; } while (0)
    for (int i = 0; i < n; i++) {
        uint32_t x = c[i];
        switch (x) {
        case 0xF1: case 0x148: PUT("nh"); break;            /* ñ ň */
        case 0xDF: PUT("ss"); break;                        /* ß */
        case 0xF8: o[m++] = 0xF4; break;                    /* ø -> ô */
        case 0xE6: case 0x153: o[m++] = 0xE9; break;        /* æ œ -> é */
        case 0xE5: case 0x101: case 0x103: case 0x105: o[m++] = 'a'; break;  /* å ā ă ą */
        case 0x113: case 0x115: case 0x117: case 0x119: case 0x11B: o[m++] = 'e'; break;
        case 0x12B: case 0x12D: case 0x12F: case 0x131: o[m++] = 'i'; break;
        case 0x14D: case 0x14F: o[m++] = 'o'; break;
        case 0x151: o[m++] = 0xF4; break;                   /* ő */
        case 0x16B: case 0x16D: case 0x16F: case 0x171: case 0x173: o[m++] = 'u'; break;
        case 0x142: o[m++] = 'l'; break;                    /* ł */
        case 0x111: case 0xF0: o[m++] = 'd'; break;         /* đ ð */
        case 0xFE: o[m++] = 't'; break;                     /* þ */
        case 0x161: case 0x15B: case 0x15F: PUT("ch"); break;  /* š ś ş */
        case 0x219: o[m++] = 's'; break;                    /* ș */
        case 0x17E: o[m++] = 'j'; break;                    /* ž */
        case 0x17A: case 0x17C: o[m++] = 'z'; break;        /* ź ż */
        case 0x10D: case 0x107: PUT("tch"); break;          /* č ć */
        case 0x163: case 0x21B: case 0x165: o[m++] = 't'; break;  /* ţ ț ť */
        case 0x144: o[m++] = 'n'; break;                    /* ń */
        case 0x159: o[m++] = 'r'; break;                    /* ř */
        case 0x11F: o[m++] = 'g'; break;                    /* ğ */
        case 0x10F: o[m++] = 'd'; break;                    /* ď */
        case 0x13E: case 0x13A: o[m++] = 'l'; break;        /* ľ ĺ */
        case 0x155: o[m++] = 'r'; break;                    /* ŕ */
        default: o[m++] = x; break;
        }
    }
#undef PUT
    free(c);
    *pc = o;
    return m;
}

static int is_vowel(uint32_t c)
{
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}

static int is_cons(const unit *u, uint32_t c) { return u->type == U_C && u->c == c; }

static int front_vowel(const unit *U, int nu, int k)
{
    return k < nu && U[k].type == U_V && (U[k].c == 'e' || U[k].c == 'i');
}

/* c/ç que soa como [s] */
static int soft_c(const unit *U, int nu, int k)
{
    if (k >= nu || U[k].type != U_C) return 0;
    if (U[k].c == 0xE7) return 1;
    return U[k].c == 'c' && front_vowel(U, nu, k + 1);
}

static int onset_cluster(const unit *a, const unit *b)
{
    if (a->type != U_C || b->type != U_C) return 0;
    if (a->c >= 128 || !strchr("pbtdcgfvk", (int)a->c)) return 0;
    return b->c == 'l' || b->c == 'r';
}

/* x em famílias de palavras que o léxico não cobre. Devolve 1 = ks, 2 = s,
   3 = z, 0 = regra geral (ch).
   ks: inflexão, flexível, circunflexo, complexidade, anexar, conexão, fixar,
   sexual, homossexual, tóxico, paradoxo, oxidar, oxigênio, axila, taxista,
   léxico, galáxia, fluxo, marxista, boxeador.
   s: próximos, aproximar, trouxeram, maximizar, auxiliar, sintaxe.
   z: inexistente, inexato, coexistir. */
static int x_class(const unit *U, int nu, int k)
{
    char p1 = k >= 1 ? U[k - 1].c : 0, p2 = k >= 2 ? U[k - 2].c : 0, p3 = k >= 3 ? U[k - 3].c : 0;
    char n1 = k + 1 < nu ? U[k + 1].c : 0, n2 = k + 2 < nu ? U[k + 2].c : 0;
    char p4 = k >= 4 ? U[k - 4].c : 0;
    if (p1 == 'e' && p2 == 'n' && p3 == 'i' && k == 3) return 3;        /* inex */
    if (p1 == 'e' && p2 == 'o' && p3 == 'c' && k == 3) return 3;        /* coex */
    if (p1 == 'o' && p2 == 'r' && p3 == 'p') return 2;                  /* próxim, aproxim */
    if (p1 == 'u' && p2 == 'o' && p3 == 'r' && p4 == 't') return 2;     /* trouxe */
    if (p1 == 'a' && p2 == 'm' && n1 == 'i' && n2 == 'm') return 2;     /* máxim, maximizar */
    if (p1 == 'u' && p2 == 'a' && k == 2 && n1 == 'i' && n2 == 'l') return 2; /* auxil */
    if (p1 == 'a' && p2 == 't' && p3 == 'n' && p4 == 'i') return 2;     /* sintaxe */
    if (p1 == 'a' && p2 == 'l' && p3 == 'a' && p4 == 'g') return 1;     /* galáxia */
    if (p1 == 'u' && p2 == 'l' && p3 == 'f') return 1;                  /* fluxo, influxo */
    if (p1 == 'e' && p2 == 's' && n1 == 'u') return 1;                  /* homossexual, bissexual */
    if (p1 == 'r' && p2 == 'a' && p3 == 'm') return 1;                  /* marxista */
    if (p1 == 'o' && p2 == 'b' && k == 2) return 1;                     /* boxeador */
    if (p1 == 'e' && p2 == 'l' && (p3 == 'f' || p3 == 'p')) return 1;   /* flex, plex */
    if (p1 == 'e' && p2 == 'n' && k >= 3) return 1;                     /* anex, conex */
    if (p1 == 'e' && p2 == 'n' && k == 2) return 1;                     /* nexo */
    if (p1 == 'i' && p2 == 'f') return 1;                               /* fix */
    if (p1 == 'e' && p2 == 's' && k == 2) return 1;                     /* sexo, sexual */
    if (p1 == 'o' && (p2 == 't' || p2 == 'd')) return 1;                /* tox, dox */
    if (p1 == 'o' && k == 1 && n1 == 'i' && (n2 == 'd' || n2 == 'g')) return 1; /* oxidar, oxigênio */
    if (p1 == 'a' && k == 1 && n1 == 'i' && n2 == 'l') return 1;        /* axila */
    if (p1 == 'a' && p2 == 't' && k == 2 && n1 == 'i') return 1;        /* táxi, taxista */
    if (p1 == 'e' && p2 == 'l' && k == 2 && n1 == 'i') return 1;        /* léxico */
    return 0;
}
static void push_lex(const char *v, phvec *out)
{
    const char *p = v;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        int st = 0;
        if (*p == '\'') { st = 1; p++; }
        char tmp[8];
        int n = 0;
        while (*p && *p != ' ' && n < 7) tmp[n++] = *p++;
        while (*p && *p != ' ') p++;
        tmp[n] = 0;
        if (n) pv_push(out, tmp, st);
    }
}

void g2p_word(const rose_data *d, const char *word, phvec *out)
{
    int start = out->n;
    const char *lx = kv_find(d->lex, d->nlex, word);
    if (lx) {
        push_lex(lx, out);
        if (out->n > start) out->v[start].wstart = 1;
        return;
    }

    uint32_t *cps;
    int n = (int)utf8_to_cps(word, strlen(word), &cps);
    n = fold_foreign(&cps, n);
    unit *U = calloc((size_t)n + 1, sizeof *U);
    int nu = 0;

    /* palavras que perderam o trema na reforma: o u soa (sequência, tranquilo) */
    char asc[64];
    int na = 0;
    for (int i = 0; i < n && na < 63; i++) { int a_; uint32_t b = strip_acc(cps[i], &a_); asc[na++] = b < 128 ? (char)b : '?'; }
    asc[na] = 0;
    static const char *const KW[] = { "sequen", "frequen", "eloquen", "delinquen", "cinquen", "quinquen",
        "tranquil", "aguent", "unguent", "linguist", "pinguim", "sagui", "equestr", "sequel", "arguir", "arguic", NULL };
    int kw_at = -1;
    for (int q = 0; KW[q] && kw_at < 0; q++) {
        const char *hit = strstr(asc, KW[q]);
        if (hit) {
            const char *uq = strstr(hit, "qu"); const char *ug = strstr(hit, "gu");
            const char *x = uq && (!ug || uq < ug) ? uq : ug;
            if (x) kw_at = (int)(x - asc);
        }
    }

    /* ---- 2. unidades ---- */
    uint32_t last_base = 0, prev_base = 0, prev2_base = 0;
    for (int i = 0; i < n; i++) {
        int acc;
        uint32_t c = strip_acc(cps[i], &acc);
        if (c != 'h' || i == 0) { prev2_base = prev_base; prev_base = last_base; last_base = c; }
        if (cps[i] == 'y' && i + 1 < n) {             /* Yasmin, Yuri, Maya */
            int a1; uint32_t nx1 = strip_acc(cps[i + 1], &a1);
            if (is_vowel(nx1) && cps[i + 1] != 'y') { U[nu].type = U_C; U[nu].c = 'y'; nu++; continue; }
        }
        if (is_vowel(c)) {
            U[nu].type = U_V; U[nu].c = c; U[nu].acc = acc; U[nu].role = R_NUC; U[nu].pos = i;
            nu++;
            continue;
        }
        int nacc = 0;
        uint32_t next = i + 1 < n ? strip_acc(cps[i + 1], &nacc) : 0;
        /* grafias estrangeiras */
        if (c == 'c' && (next == 'k' || next == 'q')) continue;      /* click, Jacques */
        if (c == 'p' && next == 'h') {                               /* Phillip, Sophia */
            U[nu].type = U_C; U[nu].c = 'f'; nu++; i++;
            continue;
        }
        if (c == 's' && next == 'c' && i + 2 < n && cps[i + 2] == 'h') continue;  /* Schmidt */
        /* sh inglês: show, flash, sushi (não em des-/trans- + h: desidratar não tem h) */
        if (c == 's' && next == 'h' && strncmp(asc, "desh", 4) && strncmp(asc, "transh", 6)) {
            U[nu].type = U_C; U[nu].c = DG_CH; nu++; i++;
            continue;
        }
        if (c == next && c < 128 && strchr("bdfgklmnptvz", (int)c)) continue;    /* Kelly, Müller */
        /* tchau, tcheco, Djalma, Djokovic: uma africada só */
        if (c == 't' && next == 'c' && i + 2 < n && cps[i + 2] == 'h') {
            U[nu].type = U_C; U[nu].c = DG_TCH; nu++; i += 2;
            continue;
        }
        if (c == 'd' && next == 'j') {
            U[nu].type = U_C; U[nu].c = DG_DJ; nu++; i++;
            continue;
        }
        if ((c == 'c' || c == 'l' || c == 'n') && next == 'h') {
            U[nu].type = U_C;
            U[nu].c = c == 'c' ? DG_CH : c == 'l' ? DG_LH : DG_NH;
            nu++;
            i++;
            continue;
        }
        if (c == 'h') continue; /* h mudo */
        if ((c == 'q' || c == 'g') && next == 'u' && i + 2 < n) {
            int a2;
            uint32_t v2 = strip_acc(cps[i + 2], &a2);
            if (is_vowel(v2) && nacc != A_ACUTE) {
                int diaer = (nacc == A_DIAER) || i == kw_at;
                int front = (v2 == 'e' || v2 == 'i');
                U[nu].type = U_C;
                if (c == 'q') U[nu].c = (front && !diaer) ? DG_QK : DG_QKW;
                else          U[nu].c = (front && !diaer) ? DG_GG : DG_GGW;
                nu++;
                i++;
                continue;
            }
        }
        U[nu].type = U_C; U[nu].c = c; U[nu].acc = acc;
        nu++;
    }

    /* ---- 3. ditongos (da direita para a esquerda) ---- */
    for (int k = nu - 1; k >= 1; k--) {
        unit *a = &U[k - 1], *b = &U[k];
        if (a->type != U_V || b->type != U_V) continue;
        if (a->role != R_NUC || b->role != R_NUC) continue;
        if (k + 1 < nu && U[k + 1].type == U_V && U[k + 1].role == R_GLIDE) continue;
        if (b->acc != A_NONE) continue;

        if (a->acc == A_TILDE &&
            ((a->c == 'a' && (b->c == 'o' || b->c == 'e')) || (a->c == 'o' && b->c == 'e'))) {
            b->role = R_GLIDE;
            continue;
        }
        if ((b->c == 'i' || b->c == 'u') && a->c != b->c) {
            /* hiatos: ra-i-nha, ca-ir, ju-iz, ru-im, ra-ul, sa-in-do */
            if (k + 1 < nu && is_cons(&U[k + 1], DG_NH)) continue;
            if (k + 1 < nu && U[k + 1].type == U_C && U[k + 1].c < 128 &&
                strchr("lmnrz", (int)U[k + 1].c) &&
                (k + 2 >= nu || U[k + 2].type == U_C) &&
                !(U[k + 1].c == 'r' && k + 2 < nu && is_cons(&U[k + 2], 'r')))  /* bairro: rr não fecha a sílaba */
                continue;
            b->role = R_GLIDE;
        }
    }

    /* ---- 4. sílabas ---- */
    int *nuc = malloc(((size_t)nu + 1) * sizeof *nuc);
    int ns = 0;
    for (int k = 0; k < nu; k++)
        if (U[k].type == U_V && U[k].role == R_NUC) { U[k].syl = ns; nuc[ns++] = k; }

    if (ns == 0) { free(nuc); free(U); free(cps); return; }

    for (int k = 1; k < nu; k++)
        if (U[k].type == U_V && U[k].role == R_GLIDE) U[k].syl = U[k - 1].syl;
    for (int k = 0; k < nuc[0]; k++) { U[k].role = R_ONSET; U[k].syl = 0; }

    for (int s = 0; s < ns; s++) {
        int p = nuc[s];
        while (p + 1 < nu && U[p + 1].type == U_V && U[p + 1].role == R_GLIDE) p++;
        if (s + 1 == ns) {
            for (int k = p + 1; k < nu; k++) { U[k].role = R_CODA; U[k].syl = s; }
            break;
        }
        int q = nuc[s + 1];
        int m = q - p - 1;
        if (m <= 0) continue;
        int split = q - 1;
        if (m >= 2 && onset_cluster(&U[q - 2], &U[q - 1])) split = q - 2;
        for (int k = p + 1; k < split; k++) { U[k].role = R_CODA; U[k].syl = s; }
        for (int k = split; k < q; k++) { U[k].role = R_ONSET; U[k].syl = s + 1; }
    }

    /* tônica */
    int st = -1;
    for (int k = 0; k < nu; k++)
        if (U[k].type == U_V && (U[k].acc == A_ACUTE || U[k].acc == A_CIRC)) st = U[k].syl;
    if (st < 0)
        for (int k = 0; k < nu; k++)
            if (U[k].type == U_V && U[k].acc == A_TILDE) { st = U[k].syl; break; }
    if (st < 0) {
        uint32_t l1 = last_base, l2 = prev_base, l3 = prev2_base;
        int penult = 0;
        if (l1 == 'a' || l1 == 'e' || l1 == 'o') penult = 1;
        else if (l1 == 's' && (l2 == 'a' || l2 == 'e' || l2 == 'o')) penult = 1;
        else if (l1 == 'm' && (l2 == 'e' || l2 == 'a')) penult = 1;
        else if (l1 == 's' && l2 == 'n' && l3 == 'e') penult = 1;
        st = (penult && ns >= 2) ? ns - 2 : ns - 1;
    }
    /* diminutivo de palavra acentuada: mãezinha, irmãozinho, cafezinho -> zi */
    if (n >= 7 && ns >= 3) {
        int e = n;
        if (cps[e - 1] == 's') e--;
        if (e >= 6 && (cps[e - 1] == 'o' || cps[e - 1] == 'a') && cps[e - 2] == 'h' && cps[e - 3] == 'n' &&
            cps[e - 4] == 'i' && cps[e - 5] == 'z')
            st = ns - 2;
    }

    /* ---- 5. fonemas ---- */
    int last_nasal = 0;
    for (int k = 0; k < nu; k++) {
        unit *u = &U[k];
        unit *nx = k + 1 < nu ? &U[k + 1] : NULL;
        unit *pv = k > 0 ? &U[k - 1] : NULL;
        int stressed = (u->syl == st);

        if (u->type == U_V && u->role == R_NUC) {
            uint32_t v = u->c;
            int nas = (u->acc == A_TILDE);
            int j = k + 1;
            while (j < nu && U[j].type == U_V && U[j].role == R_GLIDE) j++;
            int coda_nas = -1;
            if (j < nu && U[j].type == U_C && U[j].role == R_CODA && (U[j].c == 'm' || U[j].c == 'n')) {
                nas = 1;
                coda_nas = j;
                U[j].absorbed = 1;
            }
            if (!nas && nx && nx->type == U_C && nx->role == R_ONSET) {
                if (nx->c == DG_NH) nas = 1;
                /* cama, tema; número, único, tímido (í/ú agudos também) */
                else if (stressed && (u->acc != A_ACUTE || v == 'i' || v == 'u') && (nx->c == 'm' || nx->c == 'n')) nas = 1;
            }
            int final_syl = (u->syl == ns - 1);
            int posttonic = (u->syl > st);

            /* janela, escola: -ela/-ola tônicos costumam ser abertos */
            int open_heur = 0;
            if (stressed && u->acc == A_NONE && (v == 'e' || v == 'o') && u->syl == ns - 2 &&
                k + 2 < nu && is_cons(&U[k + 1], 'l') && U[k + 2].type == U_V && U[k + 2].c == 'a' &&
                (k + 3 == nu || (k + 4 == nu && is_cons(&U[k + 3], 's'))))
                open_heur = 1;
            /* papel, hotel, sol, farol: -el/-ol tônico final é aberto */
            if (stressed && u->acc == A_NONE && (v == 'e' || v == 'o') && final_syl &&
                k + 2 == nu && is_cons(&U[k + 1], 'l'))
                open_heur = 1;
            /* tabela de vogais (palavra ou terminação) tem a palavra final */
            if (stressed && u->acc == A_NONE && (v == 'e' || v == 'o')) {
                int q = vowel_quality(d, word, cps, n, u->pos);
                if (q >= 0) open_heur = q;
            }

            /* família, série, área, mágoa: átona pós-tônica + vogal final vira semivogal */
            if (!nas && posttonic && u->acc == A_NONE && nx && nx->type == U_V &&
                nx->role == R_NUC && nx->syl == ns - 1) {
                int front = (v == 'i' || v == 'e');
                pv_push(out, front ? "j" : "w", 0);
                last_nasal = 0;
                continue;
            }

            const char *ph = "a";
            /* também, alguém, armazém: m/n em coda nasaliza mesmo com acento agudo */
            if (coda_nas >= 0 && (v == 'e' || v == 'o')) {
                pv_push(out, v == 'e' ? "e~" : "o~", stressed);
                if (v == 'e' && final_syl && j == k + 1) pv_push(out, "j~", 0);
                /* bom, som, marrom: [õʊ̃], como o [ẽɪ̃] de bem */
                if (v == 'o' && final_syl && j == k + 1) pv_push(out, "w~", 0);
                last_nasal = 1;
                continue;
            }
            switch (v) {
            case 'a':
                ph = nas ? "a~" : (posttonic ? "6" : "a");
                break;
            case 'e':
                if (u->acc == A_ACUTE) ph = "E";
                else if (nas) ph = "e~";
                else if (u->acc == A_CIRC) ph = "e";
                else if (!stressed && final_syl) ph = "i";
                else if (!stressed && k == 0 && nx && nx->type == U_C && nx->role == R_CODA &&
                         (nx->c == 's' || nx->c == 'x')) ph = "i";
                /* exame, exemplo, existir: ex- átono inicial soa iz- */
                else if (!stressed && k == 0 && nx && nx->type == U_C && nx->c == 'x') ph = "i";
                else if (open_heur) ph = "E";
                else ph = "e";
                break;
            case 'o':
                if (u->acc == A_ACUTE) ph = "O";
                else if (nas) ph = "o~";
                else if (u->acc == A_CIRC) ph = "o";
                else if (!stressed && final_syl) ph = "u";
                else if (open_heur) ph = "O";
                else ph = "o";
                break;
            case 'i': ph = nas ? "i~" : "i"; break;
            case 'u': ph = nas ? "u~" : "u"; break;
            }
            pv_push(out, ph, stressed);
            /* nós -> nóis, três -> treis, paz -> pais, luz -> luis */
            if (stressed && final_syl && !nas && v != 'i' && k + 2 == nu &&
                U[k + 1].type == U_C && (U[k + 1].c == 's' || U[k + 1].c == 'z'))
                pv_push(out, "j", 0);

            /* -em/-ens -> [ẽj̃], -am -> [ɐ̃w̃] */
            if (nas && final_syl && coda_nas >= 0 && u->acc != A_TILDE && j == k + 1) {
                if (v == 'e') pv_push(out, "j~", 0);
                else if (v == 'a' && U[coda_nas].c == 'm') pv_push(out, "w~", 0);
            }
            last_nasal = nas;
            continue;
        }

        if (u->type == U_V) { /* semivogal */
            int front = (u->c == 'i' || u->c == 'e');
            pv_push(out, front ? (last_nasal ? "j~" : "j") : (last_nasal ? "w~" : "w"), 0);
            continue;
        }

        /* consoantes */
        int coda = (u->role == R_CODA);
        switch (u->c) {
        case DG_CH: pv_push(out, "S", 0); break;
        case DG_TCH: pv_push(out, "tS", 0); break;
        case DG_DJ: pv_push(out, "dZ", 0); break;
        case DG_LH: pv_push(out, "L", 0); break;
        case DG_NH: pv_push(out, "J", 0); break;
        case DG_QK: pv_push(out, "k", 0); break;
        case DG_GG: pv_push(out, "g", 0); break;
        case DG_QKW: pv_push(out, "k", 0); pv_push(out, "w", 0); break;
        case DG_GGW: pv_push(out, "g", 0); pv_push(out, "w", 0); break;
        case 'b': pv_push(out, "b", 0); break;
        case 'd': pv_push(out, "d", 0); break;
        case 'f': pv_push(out, "f", 0); break;
        case 'k': pv_push(out, "k", 0); break;
        case 'p': pv_push(out, "p", 0); break;
        case 't': pv_push(out, "t", 0); break;
        case 'v': pv_push(out, "v", 0); break;
        case 'q': pv_push(out, "k", 0); break;
        case 'j': pv_push(out, "Z", 0); break;
        case 'w': pv_push(out, "w", 0); break;
        case 'y': pv_push(out, "j", 0); break;  /* y antes de vogal: Yasmin, Yuri */
        case 0xE7: pv_push(out, "s", 0); break;
        case 'c':
            pv_push(out, (!coda && front_vowel(U, nu, k + 1)) ? "s" : "k", 0);
            break;
        case 'g':
            pv_push(out, front_vowel(U, nu, k + 1) ? "Z" : "g", 0);
            break;
        case 'l':
            pv_push(out, coda ? "w" : "l", 0);
            break;
        case 'm':
        case 'n':
            if (!coda && !u->absorbed) pv_push(out, u->c == 'm' ? "m" : "n", 0);
            break;
        case 'r':
            if (coda) {
                if (!(nx && is_cons(nx, 'r'))) pv_push(out, CODA_R, 0);
            } else if (k == 0) pv_push(out, "R", 0);
            else if (pv->type == U_C && pv->role == R_CODA) pv_push(out, "R", 0);
            else pv_push(out, "r", 0);
            break;
        case 's':
            if (coda) {
                if (!(nx && (is_cons(nx, 's') || soft_c(U, nu, k + 1)))) pv_push(out, "s", 0);
            } else if (k >= 4 && U[k - 1].c == 'n' && U[k - 2].c == 'a' && U[k - 3].c == 'r' && U[k - 4].c == 't')
                pv_push(out, "z", 0);  /* trans- + vogal: trânsito, transeunte, transação */
            else if (k == 0 || pv->type == U_C) pv_push(out, "s", 0);
            else pv_push(out, "z", 0);
            break;
        case 'x':
            if (k == 0) pv_push(out, "S", 0);
            else if (coda) {
                if (k == nu - 1) { pv_push(out, "k", 0); pv_push(out, "s", 0); }
                else if (!soft_c(U, nu, k + 1)) pv_push(out, "s", 0);
            } else if (x_class(U, nu, k) == 2) pv_push(out, "s", 0);
            else if (x_class(U, nu, k) == 3) pv_push(out, "z", 0);
            else if (pv->type == U_V && pv->role == R_GLIDE) pv_push(out, "S", 0);
            else if (pv->type == U_C && pv->c == 'n') pv_push(out, "S", 0);
            else if (k == 1 && U[0].type == U_V && U[0].c == 'e') pv_push(out, "z", 0);
            else if (x_class(U, nu, k) == 1) { pv_push(out, "k", 0); pv_push(out, "s", 0); }
            else pv_push(out, "S", 0);
            break;
        case 'z':
            pv_push(out, coda ? "s" : "z", 0);
            break;
        default:
            break;
        }
    }

    if (out->n > start) out->v[start].wstart = 1;
    free(nuc);
    free(U);
    free(cps);
}

/* Regras que olham além da palavra: palatalização e vozeamento do s. */
static int voiced_cons(const rose_data *d, const char *s)
{
    int i = ph_find(d, s);
    if (i < 0) return 0;
    const phdef *p = &d->ph[i];
    if (p->cls == PC_VOWEL || p->cls == PC_NVOWEL || p->cls == PC_GLIDE || p->cls == PC_PAUSE) return 0;
    return p->voiced || p->cls == PC_RHOTIC;
}

static int vowelish(const rose_data *d, const char *s)
{
    int i = ph_find(d, s);
    return i >= 0 && (d->ph[i].cls == PC_VOWEL || d->ph[i].cls == PC_NVOWEL);
}

static int ph_cls(const rose_data *d, const char *s)
{
    int i = ph_find(d, s);
    return i >= 0 ? d->ph[i].cls : -1;
}

/*
 * Vogal nasal antes de oclusiva ganha um murmúrio nasal do mesmo ponto
 * de articulação: tempo [tẽmpu], conta [kõntɐ], cinco [sĩŋku].
 * Sem ele, "cinquenta" soa como "ciquenta".
 */
static void nasal_coda(const rose_data *d, phvec *p)
{
    if (ph_find(d, "N") < 0) return;
    phvec o = {0};
    for (int i = 0; i < p->n; i++) {
        pv_push(&o, p->v[i].s, p->v[i].stress);
        o.v[o.n - 1].wstart = p->v[i].wstart;
        o.v[o.n - 1].tag = p->v[i].tag;
        if (ph_cls(d, p->v[i].s) != PC_NVOWEL) continue;
        /* "um", "algum", "jardim", "sim" no fim da palavra: o F1 baixo do u/i fica em cima
           do polo nasal e a nasalidade quase some; um murmúrio velar curto
           ([ũŋ], como na fala) deixa o "um" claro. Antes de vogal, liga direto. */
        /* também em uns, alguns, comuns */
        int sfin = i + 1 < p->n && !p->v[i + 1].wstart && strchr("szS", p->v[i + 1].s[0]) && !p->v[i + 1].s[1] &&
                   (i + 2 >= p->n || p->v[i + 2].wstart);
        if ((!strcmp(p->v[i].s, "u~") || !strcmp(p->v[i].s, "i~")) && (i + 1 >= p->n || p->v[i + 1].wstart || sfin)) {
            int nc = (i + 1 < p->n && !sfin) ? ph_cls(d, p->v[i + 1].s) : -1;
            if (nc != PC_VOWEL && nc != PC_NVOWEL && nc != PC_GLIDE &&
                nc != PC_STOP && nc != PC_AFFRICATE && nc != PC_NASAL) {
                pv_push(&o, "N", 0);
                o.v[o.n - 1].tag = p->v[i].tag & ~TAG_CUE;
                continue;
            }
        }
        if (i + 1 >= p->n) continue;
        const char *nx = p->v[i + 1].s;
        int c = ph_cls(d, nx);
        if (c != PC_STOP && c != PC_AFFRICATE) continue;
        const char *m;
        if (!strcmp(nx, "p") || !strcmp(nx, "b")) m = "m";
        else if (!strcmp(nx, "k") || !strcmp(nx, "g")) m = "N";
        else m = "n";
        pv_push(&o, m, 0);
        o.v[o.n - 1].tag = p->v[i].tag & ~TAG_CUE;
    }
    pv_free(p);
    *p = o;
}

/*
 * Vogal de apoio: o brasileiro não junta oclusiva (ou f/v) com outra
 * consoante, nem termina palavra nela: advogado [adʒivoˈgadu], ritmo
 * [ˈʁitʃimu], pneu [piˈnew], internet [ĩteʁˈnɛtʃi]. O "I" é um i curto.
 * Grupos de ataque normais (pr, bl, fl...) ficam como estão.
 */
static void epenthesis(const rose_data *d, phvec *p)
{
    if (ph_find(d, "I") < 0) return;
    phvec o = {0};
    for (int i = 0; i < p->n; i++) {
        pv_push(&o, p->v[i].s, p->v[i].stress);
        o.v[o.n - 1].wstart = p->v[i].wstart;
        o.v[o.n - 1].tag = p->v[i].tag;
        const char *a = p->v[i].s;
        int ca = ph_cls(d, a);
        int stopish = ca == PC_STOP || !strcmp(a, "f") || !strcmp(a, "v");
        if (!stopish) continue;
        /* só depois de vogal na mesma palavra (não no começo: "pneu" sim, ver abaixo) */
        int word_end = (i + 1 >= p->n) || p->v[i + 1].wstart;
        int need = 0;
        if (word_end) {
            need = ca == PC_STOP && !p->v[i].wstart;
        } else {
            const char *b = p->v[i + 1].s;
            int cb = ph_cls(d, b);
            if (cb == PC_STOP || cb == PC_AFFRICATE || cb == PC_FRICATIVE || cb == PC_NASAL)
                need = 1;
            else if (cb == PC_LIQUID && !strcmp(b, "l") && (!strcmp(a, "t") || !strcmp(a, "d")))
                need = 1;  /* atleta, Atlântico */
        }
        if (need) { pv_push(&o, "I", 0); o.v[o.n - 1].tag = p->v[i].tag & ~TAG_CUE; }
    }
    pv_free(p);
    *p = o;
}

/*
 * Junção de vogais entre palavras (dentro da mesma frase):
 *   casa amarela -> casamarela   (a átono + a: some o primeiro)
 *   de amor      -> djamor       (i átono + vogal: vira semivogal)
 *   todo ano     -> todwano      (u átono + vogal: vira semivogal)
 * Palavras de um fonema só ("a", "o", "e") não somem.
 */
static void sandhi(const rose_data *d, phvec *p)
{
    phvec o = {0};
    int carry = 0;   /* palavra perdeu o primeiro fonema: o próximo começa a palavra */
    for (int i = 0; i < p->n; i++) {
        ph_t a = p->v[i];
        if (carry) { a.wstart = 1; carry = 0; }
        int last = i + 1 < p->n && p->v[i + 1].wstart;
        /* você elabora, aqui imagino: vogal átona igual à tônica que acabou de
           soar se funde nela */
        if (p->v[i].wstart && !a.stress && o.n > 0 && vowelish(d, a.s) && !strcmp(o.v[o.n - 1].s, a.s) && !o.v[o.n - 1].wstart &&
            !(i + 1 < p->n && p->v[i + 1].wstart)) {
            carry = 1;
            continue;
        }
        if (last && !a.stress) {
            const char *b = p->v[i + 1].s;
            int bv = vowelish(d, b);
            char b0 = b[0];
            /* casa alta, uma escola, elabora a amizade: o a átono final some
               antes de vogal (também o artigo "a" antes de a: a amizade) */
            int nv = 0;  /* vogais da palavra atual (da, na, pra ficam inteiras) */
            for (int q = i; q >= 0; q--) {
                nv += vowelish(d, p->v[q].s) && strcmp(p->v[q].s, "j") && strcmp(p->v[q].s, "w");
                if (p->v[q].wstart) break;
            }
            /* palavra seguinte de uma vogal só (e, é, o): "trinta e quatro" fica claro */
            int nx1 = i + 2 >= p->n || p->v[i + 2].wstart;
            if (bv && (!strcmp(a.s, "6") || !strcmp(a.s, "a")) && strcmp(b, "j") && strcmp(b, "w") &&
                !a.wstart && nv >= 2 && (b0 == 'a' || b0 == '6'))  /* só a + a: casa alta; para isso fica */
                continue;
            if (bv && (!strcmp(a.s, "i") || !strcmp(a.s, "I"))) {
                if (b0 == 'i') { if (!a.wstart && !nx1) continue; }   /* esse e aquele: fica */
                else strcpy(a.s, "j");
            } else if (bv && !strcmp(a.s, "u")) {
                if (b0 == 'u') { if (!a.wstart && !nx1) continue; }
                else strcpy(a.s, "w");
            }
        }
        pv_push(&o, a.s, a.stress);
        o.v[o.n - 1].wstart = a.wstart;
        o.v[o.n - 1].tag = a.tag;
    }
    pv_free(p);
    *p = o;
}

/*
 * Hiato com e/o átono dentro da palavra: teatro [tʃiˈatɾu], passear
 * [pasiˈaʁ], voar [vuˈaʁ], moeda [muˈɛdɐ], leão [liˈɐ̃w̃].
 */
static void hiatus(const rose_data *d, phvec *p)
{
    for (int i = 0; i + 1 < p->n; i++) {
        ph_t *a = &p->v[i], *b = &p->v[i + 1];
        if (a->stress || b->wstart || !vowelish(d, b->s)) continue;
        if (!strcmp(a->s, "e")) strcpy(a->s, "i");
        else if (!strcmp(a->s, "o")) strcpy(a->s, "u");
    }
}

/*
 * Palavras de grafia igual cuja vogal tônica muda com a classe:
 * "eu gosto" [ˈgɔstu] x "o gosto" [ˈgostu], "a colher" [koˈʎɛʁ].
 * homografos.txt: palavra  vogal_verbo  vogal_nome. A palavra anterior
 * decide: pronome/advérbio -> verbo; artigo/possessivo/preposição -> nome.
 */
static const char *VERB_CUES[] = { "eu", "não", "me", "te", "se", "lhe", "nos", "já", "ainda",
                                   "nunca", "sempre", "também", "só", "que", "quando", "se", "para", NULL };
static const char *NOUN_CUES[] = { "o", "a", "os", "as", "um", "uma", "uns", "umas", "meu", "minha",
                                   "teu", "tua", "seu", "sua", "nosso", "nossa", "este", "esta", "esse",
                                   "essa", "aquele", "aquela", "do", "da", "no", "na", "pelo", "pela",
                                   "ao", "à", "num", "numa", "bom", "boa", "mau", "novo", "nova", "outro",
                                   "outra", "mesmo", "cada", "qualquer", "sem", "com", "de", "bem", "mais",
                                   "muito", "pouco", "maior", "melhor", "pior", "primeiro", "último", NULL };

static int in_list(const char **l, const char *w)
{
    for (int i = 0; l[i]; i++) if (!strcmp(l[i], w)) return 1;
    return 0;
}

void g2p_word_ctx(const rose_data *d, const char *word, const char *prev, phvec *out)
{
    int start = out->n;
    g2p_word(d, word, out);
    if (!d->nhg || !prev || !*prev) return;
    const char *v = kv_find(d->hg, d->nhg, word);
    if (!v) return;
    int verb = in_list(VERB_CUES, prev), noun = in_list(NOUN_CUES, prev);
    if (verb == noun) return;
    char vq[8] = "", nq[8] = "";
    if (sscanf(v, "%7s %7s", vq, nq) != 2) return;
    const char *q = verb ? vq : nq;
    for (int i = start; i < out->n; i++) {
        ph_t *x = &out->v[i];
        if (x->stress && strchr("eEoO", x->s[0]) && !x->s[1]) {
            strncpy(x->s, q, sizeof x->s - 1);
            break;
        }
    }
}

void g2p_postlex(const rose_data *d, phvec *p)
{
    nasal_coda(d, p);
    hiatus(d, p);
    epenthesis(d, p);
    for (int i = 0; i + 1 < p->n; i++) {
        ph_t *a = &p->v[i], *b = &p->v[i + 1];
        /* tia, tinta, e também prédio/pátio, onde o i átono virou semivogal */
        if (!b->wstart && (!strcmp(b->s, "i") || !strcmp(b->s, "i~") || !strcmp(b->s, "j") || !strcmp(b->s, "I"))) {
            if (!strcmp(a->s, "t")) strcpy(a->s, "tS");
            else if (!strcmp(a->s, "d")) strcpy(a->s, "dZ");
        }
        /* "quer amar": erre de fim de palavra antes de vogal vira tepe */
        if (!strcmp(a->s, "R") && b->wstart && vowelish(d, b->s)) strcpy(a->s, "r");
        if (!strcmp(a->s, "s")) {
            if (voiced_cons(d, b->s)) strcpy(a->s, "z");
            else if (b->wstart && vowelish(d, b->s)) strcpy(a->s, "z");
        }
    }
    sandhi(d, p);
}
