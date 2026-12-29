#ifndef ROSE_INTERNAL_H
#define ROSE_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include "rose.h"

/* ---- strings ---- */
typedef struct { char *s; size_t n, cap; } strbuf;
void sb_init(strbuf *b);
void sb_free(strbuf *b);
void sb_putn(strbuf *b, const char *s, size_t n);
void sb_puts(strbuf *b, const char *s);
void sb_putc(strbuf *b, char c);
void sb_putcp(strbuf *b, uint32_t cp);
void sb_printf(strbuf *b, const char *fmt, ...);
void sb_word(strbuf *b, const char *w); /* acrescenta com espaço separador */

/* ---- utf-8 / unicode ---- */
int      utf8_encode(uint32_t c, char *out);
size_t   utf8_to_cps(const char *s, size_t len, uint32_t **out);
uint32_t uc_lower(uint32_t c);
int      uc_isupper(uint32_t c);
int      uc_isalpha(uint32_t c);
int      uc_isdigit(uint32_t c);
int      uc_isspace(uint32_t c);

/* ---- dados ---- */
enum phclass {
    PC_PAUSE, PC_VOWEL, PC_NVOWEL, PC_GLIDE, PC_STOP, PC_AFFRICATE,
    PC_FRICATIVE, PC_NASAL, PC_LIQUID, PC_TAP, PC_RHOTIC
};

typedef struct {
    char sym[8];
    int  cls;
    int  voiced;
    int  dur;      /* ms, velocidade normal */
    int  dmin;     /* duração mínima (inglês: regras de Klatt), 0 = sem */
    char out[16];  /* nome do fonema na voz (mapa) */
} phdef;

typedef struct { char *k; char *v; } kv;

typedef struct {
    uint32_t cp[8];
    int  len;
    char *text;
    int  level;
    int  brk;
} symdef;

/* emoji.txt (CLDR): sequência sem FE0F/FE0E, ordenada, e o nome falado */
typedef struct {
    uint32_t cp[16];
    int  len;
    char *text;
} emodef;

enum brk {
    BRK_NONE, BRK_QUOTE, BRK_COMMA, BRK_SEMI, BRK_COLON,
    BRK_PERIOD, BRK_QUESTION, BRK_EXCLAM, BRK_PARA
};

/* Alvos do sintetizador de formantes (data/<idioma>/klatt.txt). */
typedef struct {
    int   ok;
    float F[3], B[3];   /* formantes F1-F3 e larguras de banda (Hz) */
    float AV, AH, AF;   /* vozeamento, aspiração, fricção (dB) */
    float A[5];         /* ramo paralelo A2..A6 (dB) */
    float AB;           /* bypass (dB) */
    float FNZ;          /* zero nasal (270 = sem nasalidade) */
    float L2, L3;       /* loci de F2/F3 (0 = sem locus) */
    int   velar;        /* locus depende da vogal vizinha */
    int   transp;       /* formantes "transparentes" (herda da vogal) */
} ktarget;

enum { LANG_PT, LANG_EN };
/* traços do sotaque americano que dá para desligar um a um (página de comparação) */
enum { EN_DEVOICE = 1, EN_GLIDE = 2, EN_RHOTIC = 3, EN_FINALS = 4, EN_INTON = 5,
       EN_TRDR = 7,      /* tr/dr africados (tree, dream) e r sem voz depois de p/k aspirados */
       EN_FINLEN = 9,     /* fim de frase menos alongado (Klatt 1979 é fala de laboratório, lenta) */
       EN_RSOFT_END = 10, /* r de fim de sílaba mais sutil (door, car) */
       EN_RSOFT = 11,     /* r de começo de sílaba e "er" mais sutis (red, her) */
       EN_TUNE = 12,      /* melodia americana: chapéu sem vales, pico no nuclear, L* H-H%, fall-rise */
       /* ideias tiradas do funcionamento do eSpeak (sem código nem dados dele) */
       EN_HEADSTEP = 14,  /* átonas entre acentos um pouco abaixo do acento anterior, em vez do chapéu reto */
       EN_FINLAX = 15,    /* fim de frase alonga mais as vogais curtas (bit, bet, but) que as longas */
       /* modelos treinados em fala americana gravada (Flite/Festival, flite.txt) */
       EN_FLDUR = 17,     /* duração de cada som pela árvore de duração */
       EN_FLF0 = 18,      /* acentos de tom, tons de fronteira e F0 por sílaba pelos modelos */
       EN_WIDE = 19 };    /* faixa de tom mais larga: o diagnóstico preferiu o tom exagerado */
/* testados e descartados: 6 (r final mais forte), 8 (r inicial mais grave),
   13 (r com a cor da vogal), 16 (vogal e nasal curtas antes de surda) */
#define EN_ON(d, k) ((d)->lang == LANG_EN && (((d)->en_feat >> (k)) & 1u))

typedef struct {
    int    lang;             /* LANG_* (pela pasta: en-* = inglês) */
    unsigned en_feat;        /* traços do inglês ligados (EN_*); ROSE_EN_OFF="1,3" desliga, para comparar */
    phdef  ph[96];
    ktarget kt[96];
    int    has_klatt;
    float *src;              /* ciclos de pulso glotal medidos (src_n x src_len), ou NULL */
    int    src_n, src_len;
    int    nph;
    kv    *lex;  int nlex;
    kv    *vq;   int nvq;   /* vogais.txt: E/O tônico aberto ou fechado */
    kv    *hg;   int nhg;   /* homografos.txt: vogal tônica de verbo / de nome */
    kv    *vb;   int nvb;   /* verbos.txt: formas e terminações (-ou) */
    struct cjkent *cjm; int ncjm;  /* cjk.txt: ideograma -> pinyin */
    struct cjkent *cjj; int ncjj;  /* ideograma -> leitura japonesa */
    char  *cjstr;                  /* leituras (texto do arquivo) */
    kv    *abbr; int nabbr;
    kv    *dict; int ndict;  /* inglês: cmudict.txt (ARPAbet), aponta para dictbuf */
    char  *dictbuf;
    kv    *weak; int nweak;  /* inglês: fraco.txt, formas átonas de palavras gramaticais */
    symdef *sym; int nsym;
    emodef *emo; int nemo;
    struct flite *fl;   /* inglês: modelos de prosódia do Flite (flite.txt), ou NULL */
} rose_data;

int         data_load(rose_data *d, const char *dir, char *err, size_t errlen);
void        data_free(rose_data *d);
int         data_load_map(rose_data *d, const char *path);
int         ph_find(const rose_data *d, const char *sym);
const char *kv_find(const kv *t, int n, const char *key);

/* ---- fonemas ---- */
typedef struct {
    char s[8];
    unsigned char stress;  /* vogal tônica */
    unsigned char wstart;  /* primeiro fonema da palavra */
    unsigned char tag;     /* pistas para a entonação (TAG_*) */
    unsigned char gp;      /* inglês: classe gramatical da palavra (flite.txt), 0 = conteúdo */
} ph_t;

/* palavra interrogativa (que, quem, onde...) no começo da frase */
#define TAG_WH      1
/* palavra logo antes de "e"/"ou" (listas: arroz, feijão e salada) */
#define TAG_PRECONJ 2
/* começo de palavra onde uma frase longa pode se dividir (que, quando, e...) */
#define TAG_CUE     4
/* começo de palavra que parece verbo (verbos.txt): fim de sujeito longo antes dele */
#define TAG_VERB    8

typedef struct { ph_t *v; int n, cap; } phvec;
void pv_push(phvec *p, const char *s, int stress);
void pv_free(phvec *p);

/* ---- normalização ---- */
enum { IT_WORD, IT_BREAK };
typedef struct { int type; char *text; int brk; } item;
typedef struct { item *v; int n, cap; } itemvec;

struct cjkent { uint32_t cp; const char *r; };
const char *cjk_reading(const struct cjkent *t, int n, uint32_t cp);
int  translit(const rose_data *d, uint32_t **c, int n);  /* grego/cirílico -> latim; outros alfabetos -> aviso */
void normalize(const rose_data *d, const char *utf8, int punct_level, itemvec *out);
/* emoji mais longo que começa em c[i] (FE0F/FE0E no meio são ignorados):
   devolve quantos caracteres consome (0 = nenhum) e o nome em *name */
int emoji_match(const rose_data *d, const uint32_t *c, int n, int i, const char **name);

/* ---- modelos do Flite (flite_en.c) ---- */
struct flite *flite_load(const char *path);
void flite_free(struct flite *f);
int  flite_gpos(const struct flite *f, const char *word);   /* 0 = palavra de conteúdo */
/* Para uma frase: dur[i] = duração em ms prevista para o fonema i (0 = sem
   previsão: fica a do Rose); pos/hz: até 3 pontos de F0 por fonema, em fração
   0..100 da duração e em unidades do modelo já mapeadas (média mean, desvio sd). */
void flite_phrase(const struct flite *f, const phvec *pv, int brk, int ynq,
                  double mean, double sd, double *dur, int *npt, float (*pos)[3], float (*hz)[3]);
void items_free(itemvec *v);

/* ---- números ---- */
void num_cardinal(uint64_t n, int fem, strbuf *out);
void num_ordinal(unsigned n, int fem, strbuf *out);

/* ---- g2p ---- */
void g2p_word(const rose_data *d, const char *word, phvec *out);
/* como g2p_word, olhando a palavra anterior (homógrafos); prev pode ser NULL */
void g2p_word_ctx(const rose_data *d, const char *word, const char *prev, phvec *out);
void g2p_postlex(const rose_data *d, phvec *p);
/* inglês (g2p_en.c, normalize_en.c, prosody_en.c) */
void g2p_en_word(const rose_data *d, const char *word, phvec *out);
void g2p_en_postlex(const rose_data *d, phvec *p);
void normalize_en(const rose_data *d, const char *utf8, int punct_level, itemvec *out);
void num_en_cardinal(uint64_t n, strbuf *out);
void num_en_ordinal(uint64_t n, strbuf *out);

/* ---- prosódia ---- */
typedef struct {
    double rate;
    double pitch;   /* F0 de base (Hz) */
    double range;   /* 1 = faixa normal de entonação; >1 = mais melódica */
    double tempo;   /* ritmo próprio da voz: multiplica a velocidade (1 = normal) */
    double durk[10]; /* duração por classe (DUR_*), medida na gravação; 1 = padrão */
    double cadence;  /* variação de cadência: 0 = ritmo uniforme, 1 = normal */
} prosody_cfg;
/* classes de duração ("dur NOME fator" no perfil de voz) */
enum { DUR_VTON, DUR_VPRE, DUR_VFIN, DUR_STOP, DUR_FRIC, DUR_NASAL, DUR_LIQ, DUR_RHO, DUR_GLIDE, DUR_FINAL, DUR_N };
extern const char *const dur_names[DUR_N];

/* Segmento pronto para síntese: fonema, duração e pontos de F0. */
typedef struct {
    char  s[8];
    int   ph;          /* índice em rose_data.ph, -1 se desconhecido */
    double dur;        /* ms */
    int   npt;
    float pos[3];      /* % da duração */
    float f0[3];       /* Hz */
    unsigned char stress, wstart;
} seg_t;
typedef struct { seg_t *v; int n, cap; } segvec;
void sv_push(segvec *s, const seg_t *x);
void sv_free(segvec *s);

void prosody_phrase(const rose_data *d, const phvec *p, int brk,
                    const prosody_cfg *cfg, segvec *out);
void prosody_phrase_en(const rose_data *d, const phvec *p, int brk,
                       const prosody_cfg *cfg, segvec *out);
void segs_to_pho(const rose_data *d, const segvec *s, strbuf *out);

/* ---- síntese por formantes ---- */
typedef struct {
    int    fs;
    double volume;
    double rate;       /* velocidade (1 = normal), copiada do prosody_cfg */
    /* perfil de voz */
    double oq;         /* fração aberta do ciclo glotal (fonte antiga) */
    double micro;      /* escala da microentonação (tom depois de consoantes); 1 = normal */
    double rd;         /* qualidade de voz LF (0,3 tensa .. 2,7 soprosa); 0 = fonte antiga */
    double tilt;       /* passa-baixas na fonte (0..0,9) */
    double breath;     /* sopro misturado à voz (dB, 0 = nenhum) */
    double flutter;    /* oscilação lenta do F0 (fração) */
    double rough;      /* escala do jitter/shimmer por ciclo (0 = voz lisa) */
    double vqvar;      /* escala da variação de qualidade: tom alto mais tenso e forte, átonas frouxas */
    double bwscale;    /* escala das larguras de banda */
    double fscale;     /* escala de F1-F3 (trato vocal maior < 1) */
    double gain;       /* ganho da cascata relativo ao padrão */
    double f4, b4, f5, b5;  /* F4/F5 da cascata (no F3 de referência) */
    double f3ref;           /* F3 típico da voz: F4/F5 se movem com F3 - f3ref */
    double p4, p5, p6;      /* frequências fixas do ramo paralelo */
    int    neq;             /* equalização de timbre medida: filtros de pico */
    double eq_f[12], eq_g[12], eq_q[12];
    double src_mix;         /* pulso medido (rose_data.src) misturado ao LF, 0..1 */
    int    src_seq;         /* 1 = percorre os ciclos gravados em sequência */
} klatt_cfg;

void klatt_cfg_default(klatt_cfg *k, prosody_cfg *p);
int  data_load_voice(rose_data *d, const char *dir, const char *name,
                     klatt_cfg *k, prosody_cfg *p);
int klatt_render(const rose_data *d, const segvec *s, const klatt_cfg *cfg,
                 rose_audio_fn fn, void *user);

#endif
