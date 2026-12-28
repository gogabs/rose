/*
 * Prosódia simples: duração por fonema e contorno de F0 por frase.
 * Gera segmentos (fonema, duração, pontos de F0), usados tanto pela
 * síntese de formantes quanto pela saída .pho do MBROLA:
 *   fonema duração_ms [posição_% f0_hz]...
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void sv_push(segvec *s, const seg_t *x)
{
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 128;
        s->v = realloc(s->v, (size_t)s->cap * sizeof *s->v);
    }
    s->v[s->n++] = *x;
}

void sv_free(segvec *s) { free(s->v); s->v = NULL; s->n = s->cap = 0; }

static const phdef *P(const rose_data *d, const char *s)
{
    int i = ph_find(d, s);
    return i >= 0 ? &d->ph[i] : NULL;
}

static int pause_ms(int brk)
{
    switch (brk) {
    case BRK_QUOTE:    return 90;
    case BRK_COMMA:    return 170;
    case BRK_SEMI:     return 260;
    case BRK_COLON:    return 260;
    case BRK_PERIOD:   return 360;
    case BRK_QUESTION: return 360;
    case BRK_EXCLAM:   return 360;
    case BRK_PARA:     return 550;
    default:           return 200;
    }
}

static void pt(seg_t *g, float pos, double f0)
{
    if (g->npt < 3) { g->pos[g->npt] = pos; g->f0[g->npt] = (float)f0; g->npt++; }
}

static int isvow_cls(const phdef *p)
{
    return p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL || p->cls == PC_GLIDE);
}

static int is_vow(const rose_data *d, const char *s)
{
    const phdef *p = P(d, s);
    return p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL);
}

/*
 * Grupos de entonação: o sujeito longo termina antes do primeiro verbo; frase\n * longa sem pontuação também se divide antes de palavras
 * como "que", "quando", "e", "para" (TAG_CUE), com pelo menos 7 sílabas
 * antes e 5 depois. Cada grupo recomeça a declinação um pouco mais baixo, e o
 * grupo que não é o último termina numa subida leve, como quem continua.
 * Devolve o número de grupos; grp[i] é o grupo de cada fonema.
 */
static int make_groups(const rose_data *d, const phvec *pv, int *grp)
{
    int n = pv->n, total = 0;
    for (int i = 0; i < n; i++) total += is_vow(d, pv->v[i].s);
    /* fim de sujeito longo: antes do primeiro verbo, com 5+ sílabas antes e
       3+ depois ("A casa da minha avó | fica perto do rio") */
    int verb_at = -1;
    {
        int sy = 0;
        for (int i = 0; i < n; i++) {
            if (pv->v[i].wstart && (pv->v[i].tag & TAG_VERB)) {
                if (sy >= 5 && total - sy >= 3) verb_at = i;
                break;
            }
            sy += is_vow(d, pv->v[i].s);
        }
    }
    int g = 0, since = 0, seen = 0;
    for (int i = 0; i < n; i++) {
        if (i == verb_at && g == 0) {
            g++;
            since = 0;
        } else if (pv->v[i].wstart && (pv->v[i].tag & TAG_CUE) && since >= 7 && total - seen >= 5) {
            g++;
            since = 0;
        }
        grp[i] = g;
        if (is_vow(d, pv->v[i].s)) { since++; seen++; }
    }
    return g + 1;
}

void prosody_phrase(const rose_data *d, const phvec *pv, int brk,
                    const prosody_cfg *cfg, segvec *out)
{
    if (d->lang == LANG_EN) { prosody_phrase_en(d, pv, brk, cfg, out); return; }
    int n = pv->n;
    double rate = (cfg->rate > 0.1 ? cfg->rate : 1.0) * (cfg->tempo > 0.3 ? cfg->tempo : 1.0);
    double B = cfg->pitch;
    /* faixa de entonação: afasta ou aproxima cada fator de 1 */
    double rg = cfg->range > 0 ? cfg->range : 1.0;
#define RG(m) (1.0 + ((m) - 1.0) * rg)
    /* cadência: quanto variar o ritmo; menos em fala rápida, onde a
       regularidade ajuda a entender. A escala 1.6 foi a preferida no teste
       A/B/C/D (cadencia 1 no perfil = esse nível) */
    double cv = 1.6 * cfg->cadence * (cfg->rate > 1 ? 1 / sqrt(cfg->rate) : 1.0);
    int nsyl = 0;
    for (int i = 0; i < n; i++) nsyl += is_vow(d, pv->v[i].s);

    if (n > 0) {
        double *dur = malloc((size_t)n * sizeof *dur);
        int *grp = malloc((size_t)n * sizeof *grp);
        int ng = make_groups(d, pv, grp);
        /* tônica final de cada grupo (a do último grupo é a nuclear) */
        int *gst = malloc((size_t)ng * sizeof *gst);
        for (int g = 0; g < ng; g++) gst[g] = -1;
        int last_st = -1, wh = 0;
        for (int i = 0; i < n; i++) {
            const phdef *p = P(d, pv->v[i].s);
            if (p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL) && pv->v[i].stress) {
                last_st = i;
                gst[grp[i]] = i;
            }
            if (pv->v[i].tag & TAG_WH) wh = 1;
        }
        /* pergunta com palavra interrogativa (onde fica?, o que houve?) cai no
           fim, como afirmação; a subida é das perguntas de sim ou não */
        int whq = wh && brk == BRK_QUESTION;
        /* por palavra: sílabas e se tem tônica (palavra sem tônica = clítico:
           de, o, que, com, se) */
        int *wsyl = calloc((size_t)n, sizeof *wsyl), *wstr = calloc((size_t)n, sizeof *wstr);
        for (int i = 0; i < n;) {
            int j = i + 1, sy = 0, sr = 0;
            while (j < n && !pv->v[j].wstart) j++;
            for (int q = i; q < j; q++) {
                if (is_vow(d, pv->v[q].s)) sy++;
                if (pv->v[q].stress) sr = 1;
            }
            for (int q = i; q < j; q++) { wsyl[q] = sy; wstr[q] = sr; }
            i = j;
        }
        int prev_st = -1;  /* vogal antes da tônica final */
        for (int i = last_st - 1; i >= 0; i--) if (is_vow(d, pv->v[i].s)) { prev_st = i; break; }
        int vseen = 0;

        for (int i = 0; i < n; i++) {
            const phdef *p = P(d, pv->v[i].s);
            int isv = p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL);
            double x = p ? p->dur : 70;
            int word_end = (i + 1 == n) || pv->v[i + 1].wstart;
            /* semivogal depois de consoante (qua, gua, lia): mais tempo para o lábio/língua */
            if (p && p->cls == PC_GLIDE && i > 0 && !pv->v[i].wstart) {
                const phdef *pp = P(d, pv->v[i - 1].s);
                if (pp && pp->cls != PC_VOWEL && pp->cls != PC_NVOWEL && pp->cls != PC_GLIDE) x *= 1.5;
            }
            /* erre raspado em fim de sílaba (porta, mar): mais curto que no início (rato) */
            if (!strcmp(pv->v[i].s, "R") && !pv->v[i].wstart) {
                const phdef *nx = (i + 1 < n) ? P(d, pv->v[i + 1].s) : NULL;
                if (!nx || pv->v[i + 1].wstart || (nx->cls != PC_VOWEL && nx->cls != PC_NVOWEL)) x *= 0.7;
            }
            /* sibilante em fim de sílaba (os, estão, mesmo): bem mais curta */
            if (p && p->cls == PC_FRICATIVE && strchr("szSZ", pv->v[i].s[0]) && !pv->v[i].s[1]) {
                const phdef *nx = (i + 1 < n) ? P(d, pv->v[i + 1].s) : NULL;
                if (!nx || pv->v[i + 1].wstart || (nx->cls != PC_VOWEL && nx->cls != PC_NVOWEL && nx->cls != PC_GLIDE))
                    x *= 0.65;
            }
            /* -te/-de átono no fim da palavra (quente, verde): africada mais curta */
            if (p && p->cls == PC_AFFRICATE && i + 1 < n && !pv->v[i + 1].stress &&
                (i + 2 >= n || pv->v[i + 2].wstart))
                x *= 0.8;
            /* vogal nasal seguida do murmúrio nasal inserido: divide o tempo */
            if (p && p->cls == PC_NVOWEL && i + 1 < n && !pv->v[i + 1].wstart) {
                const phdef *nx = P(d, pv->v[i + 1].s);
                if (nx && nx->cls == PC_NASAL) x *= 0.85;
            }
            /* tepe depois de consoante (branco, prato, livro): mais longo, senão some;
               o trecho vocálico em volta do contato faz o papel da vogalzinha que
               o brasileiro põe ali (b[ə]ranco) */
            int ctap = p && p->cls == PC_TAP && i > 0 && !pv->v[i].wstart && !isvow_cls(P(d, pv->v[i - 1].s));
            if (ctap) x *= 1.7;
            /* l depois de consoante (publicação, bloco, claro): também some em fala rápida */
            int cl = p && !strcmp(pv->v[i].s, "l") && i > 0 && !pv->v[i].wstart && !isvow_cls(P(d, pv->v[i - 1].s));
            if (cl) x *= 1.25;
            int pre = 0;
            if (isv && !pv->v[i].stress)
                for (int j = i + 1; j < n && !pv->v[j].wstart; j++) if (pv->v[j].stress) { pre = 1; break; }
            if (isv && pv->v[i].stress) x *= 1.35;
            else if (isv && !word_end) {
                /* pretônica: um pouco mais curta (ritmo da fala corrida) */
                if (pre) x *= 0.88;
            }
            else if (isv && word_end && (!strcmp(pv->v[i].s, "i") || !strcmp(pv->v[i].s, "u"))) x *= 0.8;
            /* duração por classe medida na gravação da voz (tools/fit_dur.py) */
            if (p) {
                int cat = -1;
                if (isv) cat = pv->v[i].stress ? DUR_VTON : pre ? DUR_VPRE : DUR_VFIN;
                else switch (p->cls) {
                    case PC_STOP: cat = DUR_STOP; break;
                    case PC_FRICATIVE: case PC_AFFRICATE: cat = DUR_FRIC; break;
                    case PC_NASAL: cat = DUR_NASAL; break;
                    case PC_LIQUID: case PC_TAP: cat = DUR_LIQ; break;
                    case PC_RHOTIC: cat = DUR_RHO; break;
                    case PC_GLIDE: cat = DUR_GLIDE; break;
                }
                if (cat >= 0) x *= cfg->durk[cat];
            }
            /* cadência: o ritmo não é uniforme. Clíticos passam rápido, palavra
               longa comprime as átonas, o meio de frase longa acelera e cada
               sílaba varia um pouco (sempre igual para o mesmo texto) */
            if (cv > 0 && p) {
                if (!wstr[i]) x *= 1 - (isv ? 0.12 : 0.06) * cv;
                if (isv && !pv->v[i].stress && wsyl[i] >= 3) x *= 1 - 0.03 * cv * (wsyl[i] - 2 > 3 ? 3 : wsyl[i] - 2);
                if (nsyl >= 8 && (last_st < 0 || i < last_st)) {
                    /* perfil medido na gravação (tools/fit_dur.py): começo um pouco
                       mais lento, acelera até a última palavra e aí desacelera */
                    static const double PX[] = { 0, 0.3, 0.55, 0.8, 1.0 }, PY[] = { 0.03, 0.08, 0, -0.06, -0.08 };
                    double fr = (vseen + 0.5) / nsyl, a = PY[4];
                    for (int k = 0; k < 4; k++)
                        if (fr <= PX[k + 1]) { a = PY[k] + (PY[k + 1] - PY[k]) * (fr - PX[k]) / (PX[k + 1] - PX[k]); break; }
                    x *= 1 + cv * a;
                }
                if (nsyl > 12) x *= 1 - 0.04 * cv * (nsyl - 12 > 12 ? 1.0 : (nsyl - 12) / 12.0);
                uint32_t h = (uint32_t)(i + 1) * 2654435761u ^ (uint32_t)nsyl * 40503u ^ (uint32_t)(unsigned char)pv->v[i].s[0] * 97u;
                h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
                double rnd = (h % 2001) / 1000.0 - 1.0;  /* -1..1 */
                x *= 1 + (isv ? 0.05 : 0.03) * cv * rnd;
                /* a sílaba antes da tônica final já começa a desacelerar */
                if (i == prev_st && brk > BRK_QUOTE) x *= 1 + 0.06 * cv;
            }
            if (isv) vseen++;
            /* você elabora, aqui imagino: átona inicial igual à vogal que acabou de soar */
            if (isv && pv->v[i].wstart && !pv->v[i].stress && i > 0 && !strcmp(pv->v[i - 1].s, pv->v[i].s) &&
                !(i + 1 < n && pv->v[i + 1].wstart)) x *= 0.45;
            /* para isso, uma escola: átona final antes de vogal vira passagem curta */
            if (isv && word_end && !pv->v[i].stress && i + 1 < n && isvow_cls(P(d, pv->v[i + 1].s))) x *= 0.55;
            if (last_st >= 0 && i >= last_st && brk > BRK_QUOTE) {
                /* alongamento de fim de frase: crescente até a última sílaba
                   (rallentando), mais forte no ponto final que na vírgula */
                double fl = 1.25;
                if (cv > 0) {
                    double str = brk >= BRK_PERIOD ? 1.0 : 0.6;
                    double u = n - 1 > last_st ? (double)(i - last_st) / (n - 1 - last_st) : 1.0;
                    double fn = isv ? 1 + str * (0.25 + 0.35 * u) : 1 + str * (0.12 + 0.20 * u);
                    fl += (cv > 1 ? 1 : cv) * (fn - fl);
                }
                x *= fl * cfg->durk[DUR_FINAL];
            }
            /* fim de grupo que não é o último: alonga um pouco a tônica */
            if (isv && grp[i] < ng - 1 && i == gst[grp[i]]) x *= 1.12;
            /* fala rápida: chiados (s, ch, R raspado, tch) encolhem mais que o
               resto, senão se destacam quando as vogais batem no mínimo */
            int noisy = p && (p->cls == PC_FRICATIVE || p->cls == PC_AFFRICATE || p->cls == PC_RHOTIC);
            x /= (noisy && rate > 1) ? pow(rate, 1.35) : rate;
            double mn = isv ? 28 : (p && p->cls == PC_TAP) ? 15 : 20;
            if (rate > 1) {
                double sq = sqrt(rate);
                mn = isv ? 28 / sq : noisy ? 20 / rate : mn / sq;
                if (isv && mn < 18) mn = 18;
                if (mn < 10) mn = 10;
            }
            if ((ctap || cl) && mn < 30 / pow(rate > 1 ? rate : 1, 0.25)) mn = 30 / pow(rate > 1 ? rate : 1, 0.25);
            if (x < mn) x = mn;
            dur[i] = x;
        }

        /* início e duração de cada grupo, para a declinação recomeçar nele */
        double *g0 = calloc((size_t)ng, sizeof *g0), *gT = calloc((size_t)ng, sizeof *gT);
        {
            double t = 0;
            for (int i = 0; i < n; i++) {
                if (i == 0 || grp[i] != grp[i - 1]) g0[grp[i]] = t;
                gT[grp[i]] += dur[i];
                t += dur[i];
            }
        }

        double exc = (brk == BRK_EXCLAM) ? 1.1 : 1.0;
        /* pergunta de sim/não: a frase inteira fica mais alta e quase sem
           declinação, até a subida final (Você vem amanhã?) */
        int ynq = brk == BRK_QUESTION && !whq;
        if (ynq) exc = 1.07;
        double t = 0;
        int first_wh_st = 1;
        for (int i = 0; i < n; i++) {
            const phdef *p = P(d, pv->v[i].s);
            int isv = p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL);
            seg_t g;
            memset(&g, 0, sizeof g);
            strncpy(g.s, pv->v[i].s, sizeof g.s - 1);
            g.ph = ph_find(d, pv->v[i].s);
            g.dur = dur[i];
            g.stress = pv->v[i].stress;
            g.wstart = pv->v[i].wstart;
            if (isv) {
                int G = grp[i];
                double frac = gT[G] > 0 ? (t - g0[G] + dur[i] / 2) / gT[G] : 0.5;
                /* cada grupo começa um pouco abaixo do anterior */
                double top = 1.08 - 0.035 * G;
                double span = (ng > 1 ? 0.14 : 0.18) * (ynq ? 0.35 : 1.0);
                double decl = B * RG(exc * (top - span * frac));
                double f = decl;
                if (pv->v[i].stress) f *= RG(1.12);
                /* palavra interrogativa: começa alto (ONde fica a estação?) */
                if (whq && (pv->v[i].tag & TAG_WH) && first_wh_st) {
                    f *= RG(1.18);
                    first_wh_st = 0;
                }

                if (i == last_st) {
                    switch (whq ? BRK_PERIOD : brk) {
                    case BRK_QUESTION: pt(&g, 10, B * RG(1.0));  pt(&g, 90, B * RG(1.38)); break;
                    case BRK_EXCLAM:   pt(&g, 10, B * RG(1.35)); pt(&g, 90, B * RG(0.9));  break;
                    case BRK_COMMA:    pt(&g, 10, decl);         pt(&g, 90, B * RG(1.08)); break;
                    case BRK_QUOTE:    pt(&g, 10, f);            pt(&g, 90, f * RG(1.03)); break;
                    /* afirmação: começa no nível da declinação e cai, sem pico antes */
                    default:
                        pt(&g, 10, whq ? decl * RG(1.04) : decl);
                        pt(&g, 90, B * RG(whq ? 0.84 : 0.80));
                        break;
                    }
                } else if (last_st >= 0 && i > last_st) {
                    double gg;
                    switch (whq ? BRK_PERIOD : brk) {
                    case BRK_QUESTION: gg = 1.15; break;
                    case BRK_EXCLAM:   gg = 0.8;  break;
                    case BRK_COMMA:    gg = 1.06; break;
                    case BRK_QUOTE:    gg = 1.0;  break;
                    default:           gg = whq ? 0.80 : 0.76; break;
                    }
                    pt(&g, 50, B * RG(gg));
                } else if (G < ng - 1 && i == gst[G]) {
                    /* fim de grupo no meio da frase: sobe de leve, continua */
                    pt(&g, 15, f);
                    pt(&g, 90, f * RG(1.07));
                } else if (pv->v[i].stress && (pv->v[i].tag & TAG_PRECONJ)) {
                    /* item de lista antes de "e"/"ou": subida curta (arroz, feijão e...) */
                    pt(&g, 15, f);
                    pt(&g, 90, f * RG(1.08));
                } else {
                    pt(&g, 50, f);
                }
            }
            sv_push(out, &g);
            t += dur[i];
        }
        free(g0); free(gT); free(gst); free(grp); free(wsyl); free(wstr);
        free(dur);
    }

    double pmf = pause_ms(brk) / rate;
    /* frase longa pede pausa (respiração) mais longa; curta, mais curta */
    if (cv > 0) pmf *= 1 + 0.3 * cv * ((nsyl > 20 ? 1.0 : nsyl / 20.0) - 0.5);
    int pm = (int)pmf;
    if (pm < 20) pm = 20;
    seg_t g;
    memset(&g, 0, sizeof g);
    strcpy(g.s, "_");
    g.ph = ph_find(d, "_");
    g.dur = pm;
    sv_push(out, &g);
}
void segs_to_pho(const rose_data *d, const segvec *s, strbuf *out)
{
    for (int i = 0; i < s->n; i++) {
        const seg_t *g = &s->v[i];
        const char *name = g->ph >= 0 ? d->ph[g->ph].out : g->s;
        sb_printf(out, "%s %d", name, (int)(g->dur + 0.5));
        for (int k = 0; k < g->npt; k++) sb_printf(out, " %d %d", (int)g->pos[k], (int)g->f0[k]);
        sb_putc(out, '\n');
    }
}
