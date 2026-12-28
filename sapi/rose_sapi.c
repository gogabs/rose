/*
 * rose_sapi: motor de voz SAPI 5 para o Rose (servidor COM em DLL).
 *
 * Implementa ISpTTSEngine e ISpObjectWithToken. Cada voz (Âmbar, Jade, Ônix,
 * Quartzo) é um token de voz que aponta para a mesma classe; o valor
 * "RoseVoice" do token diz qual perfil carregar. Os dados ficam em
 * <pasta da DLL>\data\pt-BR ou <pasta da DLL>\..\data\pt-BR (o inglês, em data\en-US).
 * Os tokens "_en" abrem a mesma voz em inglês (valor "RoseLang"); um trecho
 * marcado com outro idioma no XML do SAPI troca na hora.
 *
 *   regsvr32 rose_sapi.dll                  todos os usuários (administrador)
 *   regsvr32 /u rose_sapi.dll               remove
 *   regsvr32 /n /i:user rose_sapi.dll       só o usuário atual, para testes: a
 *                                           maioria dos programas (NVDA incluído)
 *                                           só lista as vozes de HKLM
 *
 * Registre a DLL de 64 bits e a de 32 bits: cada programa usa a da sua
 * arquitetura (o NVDA de 32 bits, por exemplo, só vê a de 32).
 */
#define COBJMACROS
#define CINTERFACE
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <sapi.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>
#include "rose.h"

/* {0E055B9E-D2C9-4A78-A8CA-DC1D6115181B} */
static const GUID CLSID_RoseEngine =
    { 0x0e055b9e, 0xd2c9, 0x4a78, { 0xa8, 0xca, 0xdc, 0x1d, 0x61, 0x15, 0x18, 0x1b } };
static const wchar_t CLSID_STR[] = L"{0E055B9E-D2C9-4A78-A8CA-DC1D6115181B}";

/* do sapiddk.h, que o mingw não traz */
static const GUID IID_ISpTTSEngine_ =
    { 0xa74d7c8e, 0x4cc5, 0x4f2f, { 0xa6, 0xeb, 0x80, 0x4d, 0xee, 0x18, 0x50, 0x0e } };
static const GUID IID_ISpObjectWithToken_ =
    { 0x5b559f40, 0xe952, 0x11d2, { 0xbb, 0x91, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0xc0 } };
static const GUID SPDFID_WaveFormatEx_ =
    { 0xc31adbae, 0x527f, 0x4ff5, { 0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c } };

enum { SPVES_CONTINUE = 0, SPVES_ABORT = 1, SPVES_SKIP = 2, SPVES_RATE = 4, SPVES_VOLUME = 8 };

typedef struct SPVTEXTFRAG {
    struct SPVTEXTFRAG *pNext;
    SPVSTATE State;
    LPCWSTR pTextStart;
    ULONG ulTextLen;
    ULONG ulTextSrcOffset;
} SPVTEXTFRAG;

typedef struct ISpTTSEngineSite ISpTTSEngineSite;
typedef struct {
    /* IUnknown */
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ISpTTSEngineSite *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(ISpTTSEngineSite *);
    ULONG (STDMETHODCALLTYPE *Release)(ISpTTSEngineSite *);
    /* ISpEventSink */
    HRESULT (STDMETHODCALLTYPE *AddEvents)(ISpTTSEngineSite *, const SPEVENT *, ULONG);
    HRESULT (STDMETHODCALLTYPE *GetEventInterest)(ISpTTSEngineSite *, ULONGLONG *);
    /* ISpTTSEngineSite */
    DWORD (STDMETHODCALLTYPE *GetActions)(ISpTTSEngineSite *);
    HRESULT (STDMETHODCALLTYPE *Write)(ISpTTSEngineSite *, const void *, ULONG, ULONG *);
    HRESULT (STDMETHODCALLTYPE *GetRate)(ISpTTSEngineSite *, LONG *);
    HRESULT (STDMETHODCALLTYPE *GetVolume)(ISpTTSEngineSite *, USHORT *);
    HRESULT (STDMETHODCALLTYPE *GetSkipInfo)(ISpTTSEngineSite *, int *, LONG *);
    HRESULT (STDMETHODCALLTYPE *CompleteSkip)(ISpTTSEngineSite *, LONG);
} ISpTTSEngineSiteVtbl_;
struct ISpTTSEngineSite { const ISpTTSEngineSiteVtbl_ *lpVtbl; };

static HINSTANCE g_inst;
static LONG g_objs, g_locks;

/* ------------------------------------------------------------ motor */

typedef struct Engine Engine;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(void *);
    ULONG (STDMETHODCALLTYPE *Release)(void *);
    HRESULT (STDMETHODCALLTYPE *Speak)(void *, DWORD, REFGUID, const WAVEFORMATEX *,
                                       const SPVTEXTFRAG *, ISpTTSEngineSite *);
    HRESULT (STDMETHODCALLTYPE *GetOutputFormat)(void *, const GUID *, const WAVEFORMATEX *,
                                                 GUID *, WAVEFORMATEX **);
} TTSVtbl;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(void *);
    ULONG (STDMETHODCALLTYPE *Release)(void *);
    HRESULT (STDMETHODCALLTYPE *SetObjectToken)(void *, ISpObjectToken *);
    HRESULT (STDMETHODCALLTYPE *GetObjectToken)(void *, ISpObjectToken **);
} TokVtbl;

struct Engine {
    const TTSVtbl *tts;   /* ISpTTSEngine (e IUnknown) */
    const TokVtbl *tok;   /* ISpObjectWithToken */
    LONG refs;
    ISpObjectToken *token;
    rose *r;
    int base_pitch;
    char lang[4];         /* idioma do token: "pt" ou "en" */
};

#define FROM_TTS(p) ((Engine *)(p))
#define FROM_TOK(p) ((Engine *)((char *)(p) - offsetof(Engine, tok)))

static HRESULT eng_qi(Engine *e, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_ISpTTSEngine_)) *out = &e->tts;
    else if (IsEqualIID(iid, &IID_ISpObjectWithToken_)) *out = &e->tok;
    else { *out = NULL; return E_NOINTERFACE; }
    InterlockedIncrement(&e->refs);
    return S_OK;
}

static ULONG eng_release(Engine *e)
{
    LONG n = InterlockedDecrement(&e->refs);
    if (n == 0) {
        if (e->token) ISpObjectToken_Release(e->token);
        if (e->r) rose_free(e->r);
        HeapFree(GetProcessHeap(), 0, e);
        InterlockedDecrement(&g_objs);
    }
    return (ULONG)n;
}

static HRESULT STDMETHODCALLTYPE tts_qi(void *p, REFIID iid, void **out) { return eng_qi(FROM_TTS(p), iid, out); }
static ULONG STDMETHODCALLTYPE tts_addref(void *p) { return (ULONG)InterlockedIncrement(&FROM_TTS(p)->refs); }
static ULONG STDMETHODCALLTYPE tts_release(void *p) { return eng_release(FROM_TTS(p)); }
static HRESULT STDMETHODCALLTYPE tok_qi(void *p, REFIID iid, void **out) { return eng_qi(FROM_TOK(p), iid, out); }
static ULONG STDMETHODCALLTYPE tok_addref(void *p) { return (ULONG)InterlockedIncrement(&FROM_TOK(p)->refs); }
static ULONG STDMETHODCALLTYPE tok_release(void *p) { return eng_release(FROM_TOK(p)); }

/* pasta de dados: ao lado da DLL ou uma pasta acima (x64\ e x86\ dividem os dados) */
static int find_data(char *out, size_t cap)
{
    wchar_t dir[MAX_PATH], try_[MAX_PATH + 32];
    GetModuleFileNameW(g_inst, dir, MAX_PATH);
    wchar_t *sl = wcsrchr(dir, L'\\');
    if (sl) *sl = 0;
    const wchar_t *sub[] = { L"\\data\\pt-BR", L"\\..\\data\\pt-BR" };
    for (int i = 0; i < 2; i++) {
        _snwprintf(try_, MAX_PATH + 32, L"%ls%ls\\phonemes.txt", dir, sub[i]);
        if (GetFileAttributesW(try_) != INVALID_FILE_ATTRIBUTES) {
            _snwprintf(try_, MAX_PATH + 32, L"%ls%ls", dir, sub[i]);
            /* o núcleo abre arquivos com fopen: caminho na página de código ANSI */
            return WideCharToMultiByte(CP_ACP, 0, try_, -1, out, (int)cap, NULL, NULL) > 0;
        }
    }
    return 0;
}

static HRESULT STDMETHODCALLTYPE tok_set(void *p, ISpObjectToken *t)
{
    Engine *e = FROM_TOK(p);
    if (!t) return E_INVALIDARG;
    if (e->token) ISpObjectToken_Release(e->token);
    e->token = t;
    ISpObjectToken_AddRef(t);
    char dir[MAX_PATH * 2], err[256];
    if (!find_data(dir, sizeof dir)) return E_FAIL;
    if (e->r) rose_free(e->r);
    e->r = rose_new(dir, err, sizeof err);
    if (!e->r) return E_FAIL;
    char voice[32] = "ambar";
    LPWSTR v = NULL;
    if (SUCCEEDED(ISpObjectToken_GetStringValue(t, L"RoseVoice", &v)) && v) {
        WideCharToMultiByte(CP_UTF8, 0, v, -1, voice, sizeof voice, NULL, NULL);
        CoTaskMemFree(v);
    }
    rose_set_voice(e->r, voice);
    strcpy(e->lang, "pt");
    if (SUCCEEDED(ISpObjectToken_GetStringValue(t, L"RoseLang", &v)) && v) {
        if (!_wcsicmp(v, L"en")) strcpy(e->lang, "en");
        CoTaskMemFree(v);
    }
    rose_set_language(e->r, e->lang);
    e->base_pitch = rose_voice_pitch(e->r);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE tok_get(void *p, ISpObjectToken **out)
{
    Engine *e = FROM_TOK(p);
    if (!out) return E_POINTER;
    *out = e->token;
    if (e->token) ISpObjectToken_AddRef(e->token);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE tts_format(void *p, const GUID *tfid, const WAVEFORMATEX *twf,
                                            GUID *ofid, WAVEFORMATEX **owf)
{
    Engine *e = FROM_TTS(p);
    if (!ofid || !owf) return E_POINTER;
    WAVEFORMATEX *w = CoTaskMemAlloc(sizeof *w);
    if (!w) return E_OUTOFMEMORY;
    w->wFormatTag = WAVE_FORMAT_PCM;
    w->nChannels = 1;
    w->nSamplesPerSec = e->r ? (DWORD)rose_sample_rate(e->r) : 22050;
    w->wBitsPerSample = 16;
    w->nBlockAlign = 2;
    w->nAvgBytesPerSec = w->nSamplesPerSec * 2;
    w->cbSize = 0;
    *ofid = SPDFID_WaveFormatEx_;
    *owf = w;
    return S_OK;
}

typedef struct {
    ISpTTSEngineSite *site;
    ULONGLONG bytes;     /* posição no fluxo de áudio, para os eventos */
    int aborted;
    HRESULT hr;
} speak_ctx;

static int on_audio(void *user, const short *pcm, size_t n)
{
    speak_ctx *c = user;
    DWORD act = c->site->lpVtbl->GetActions(c->site);
    if (act & SPVES_ABORT) { c->aborted = 1; return 1; }
    if (act & SPVES_SKIP) {
        int type; LONG items;
        c->site->lpVtbl->GetSkipInfo(c->site, &type, &items);
        c->site->lpVtbl->CompleteSkip(c->site, 0);
    }
    ULONG wr = 0;
    HRESULT hr = c->site->lpVtbl->Write(c->site, pcm, (ULONG)(n * 2), &wr);
    if (FAILED(hr)) { c->hr = hr; c->aborted = 1; return 1; }
    c->bytes += n * 2;
    return 0;
}

static void silence(speak_ctx *c, ULONG ms, int rate)
{
    static const short z[1024];
    size_t n = (size_t)rate * ms / 1000;
    while (n && !c->aborted) {
        size_t k = n > 1024 ? 1024 : n;
        on_audio(c, z, k);
        n -= k;
    }
}

static void add_event(speak_ctx *c, int id, int ptype, WPARAM wp, LPARAM lp)
{
    SPEVENT ev;
    memset(&ev, 0, sizeof ev);
    ev.eEventId = id;
    ev.elParamType = ptype;
    ev.ullAudioStreamOffset = c->bytes;
    ev.wParam = wp;
    ev.lParam = lp;
    c->site->lpVtbl->AddEvents(c->site, &ev, 1);
}

static char *to_utf8(const wchar_t *w, int n, int spell)
{
    int need = WideCharToMultiByte(CP_UTF8, 0, w, n, NULL, 0, NULL, NULL);
    char *s = HeapAlloc(GetProcessHeap(), 0, (size_t)need * 2 + 2);
    int len = WideCharToMultiByte(CP_UTF8, 0, w, n, s, need, NULL, NULL);
    s[len] = 0;
    if (spell) {  /* um caractere por vez, separados por espaço */
        char *o = HeapAlloc(GetProcessHeap(), 0, (size_t)len * 2 + 2), *q = o;
        for (unsigned char *p = (unsigned char *)s; *p;) {
            int l = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : 4;
            if (*p != ' ') { for (int k = 0; k < l && p[k]; k++) *q++ = (char)p[k]; *q++ = ' '; }
            for (int k = 0; k < l && *p; k++) p++;
        }
        *q = 0;
        HeapFree(GetProcessHeap(), 0, s);
        return o;
    }
    return s;
}

static HRESULT STDMETHODCALLTYPE tts_speak(void *p, DWORD flags, REFGUID fmt, const WAVEFORMATEX *wf,
                                           const SPVTEXTFRAG *frag, ISpTTSEngineSite *site)
{
    Engine *e = FROM_TTS(p);
    if (!e->r || !site) return E_UNEXPECTED;
    speak_ctx c = { site, 0, 0, S_OK };
    int sr = rose_sample_rate(e->r);
    LONG srate = 0;
    USHORT svol = 100;
    site->lpVtbl->GetRate(site, &srate);
    site->lpVtbl->GetVolume(site, &svol);

    for (; frag && !c.aborted; frag = frag->pNext) {
        DWORD act = site->lpVtbl->GetActions(site);
        if (act & SPVES_ABORT) break;
        if (act & SPVES_RATE) site->lpVtbl->GetRate(site, &srate);
        if (act & SPVES_VOLUME) site->lpVtbl->GetVolume(site, &svol);
        const SPVSTATE *st = &frag->State;
        switch (st->eAction) {
        case SPVA_Bookmark: {
            wchar_t *b = HeapAlloc(GetProcessHeap(), 0, (frag->ulTextLen + 1) * sizeof(wchar_t));
            memcpy(b, frag->pTextStart, frag->ulTextLen * sizeof(wchar_t));
            b[frag->ulTextLen] = 0;
            add_event(&c, SPEI_TTS_BOOKMARK, SPET_LPARAM_IS_STRING, (WPARAM)_wtol(b), (LPARAM)b);
            HeapFree(GetProcessHeap(), 0, b);
            break;
        }
        case SPVA_Silence:
            silence(&c, st->SilenceMSecs, sr);
            break;
        case SPVA_Speak:
        case SPVA_SpellOut:
        case SPVA_Pronounce: {
            if (!frag->ulTextLen) break;
            /* velocidade: -10 = 50%, 0 = 100%, +10 = 600% (como no NVDA) */
            LONG ra = srate + st->RateAdj;
            if (ra < -10) ra = -10;
            if (ra > 10) ra = 10;
            rose_set_rate(e->r, ra >= 0 ? (int)(100 * pow(6.0, ra / 10.0) + 0.5) : (int)(100 + 5 * ra));
            LONG pa = st->PitchAdj.MiddleAdj;
            if (pa < -10) pa = -10;
            if (pa > 10) pa = 10;
            rose_set_pitch_scale(e->r, (int)(100 * pow(2.0, pa / 20.0) + 0.5));
            LONG rg = st->PitchAdj.RangeAdj;
            rose_set_inflection(e->r, rg < -10 ? 0 : rg > 10 ? 200 : (int)(100 + 10 * rg));
            rose_set_volume(e->r, (int)(st->Volume * svol / 100));
            /* idioma do trecho (<lang langid="409"> no SSML/XML do SAPI) */
            {
                WORD pl = st->LangID & 0x3FF;
                const char *lg = pl == 0x09 ? "en" : pl == 0x16 ? "pt" : e->lang;
                if (rose_set_language(e->r, lg) < 0) rose_set_language(e->r, e->lang);
            }
            add_event(&c, SPEI_SENTENCE_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, frag->ulTextLen, frag->ulTextSrcOffset);
            add_event(&c, SPEI_WORD_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, frag->ulTextLen, frag->ulTextSrcOffset);
            char *s = to_utf8(frag->pTextStart, (int)frag->ulTextLen, st->eAction == SPVA_SpellOut);
            rose_synth(e->r, s, on_audio, &c);
            HeapFree(GetProcessHeap(), 0, s);
            break;
        }
        default:
            break;
        }
    }
    return c.hr;
}

static const TTSVtbl tts_vtbl = { tts_qi, tts_addref, tts_release, tts_speak, tts_format };
static const TokVtbl tok_vtbl = { tok_qi, tok_addref, tok_release, tok_set, tok_get };

/* ------------------------------------------------------------ fábrica */

static HRESULT STDMETHODCALLTYPE cf_qi(IClassFactory *f, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory)) { *out = f; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE cf_addref(IClassFactory *f) { return 2; }
static ULONG STDMETHODCALLTYPE cf_release(IClassFactory *f) { return 1; }
static HRESULT STDMETHODCALLTYPE cf_create(IClassFactory *f, IUnknown *outer, REFIID iid, void **out)
{
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    Engine *e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    e->tts = &tts_vtbl;
    e->tok = &tok_vtbl;
    e->refs = 1;
    InterlockedIncrement(&g_objs);
    HRESULT hr = eng_qi(e, iid, out);
    eng_release(e);
    return hr;
}
static HRESULT STDMETHODCALLTYPE cf_lock(IClassFactory *f, BOOL lock)
{
    if (lock) InterlockedIncrement(&g_locks); else InterlockedDecrement(&g_locks);
    return S_OK;
}
static IClassFactoryVtbl cf_vtbl = { cf_qi, cf_addref, cf_release, cf_create, cf_lock };
static IClassFactory g_factory = { &cf_vtbl };

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    if (!IsEqualCLSID(clsid, &CLSID_RoseEngine)) { *out = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
    return cf_qi(&g_factory, iid, out);
}

STDAPI DllCanUnloadNow(void) { return g_objs == 0 && g_locks == 0 ? S_OK : S_FALSE; }

/* ------------------------------------------------------------ registro */

static const struct { const wchar_t *id, *voice, *name, *gender, *lang, *lcid; } VOICES[] = {
    { L"ambar",      L"ambar",   L"Rose Âmbar",              L"Male",   L"pt", L"416" },
    { L"jade",       L"jade",    L"Rose Jade",               L"Female", L"pt", L"416" },
    { L"onix",       L"onix",    L"Rose Ônix",               L"Male",   L"pt", L"416" },
    { L"quartzo",    L"quartzo", L"Rose Quartzo",            L"Male",   L"pt", L"416" },
    { L"ambar_en",   L"ambar",   L"Rose Âmbar (inglês)",     L"Male",   L"en", L"409" },
    { L"jade_en",    L"jade",    L"Rose Jade (inglês)",      L"Female", L"en", L"409" },
    { L"onix_en",    L"onix",    L"Rose Ônix (inglês)",      L"Male",   L"en", L"409" },
    { L"quartzo_en", L"quartzo", L"Rose Quartzo (inglês)",   L"Male",   L"en", L"409" },
};
#define NVOICES ((int)(sizeof VOICES / sizeof *VOICES))
#define TOKENS L"Software\\Microsoft\\Speech\\Voices\\Tokens\\"

static LONG set_str(HKEY root, const wchar_t *path, const wchar_t *name, const wchar_t *val)
{
    HKEY k;
    LONG r = RegCreateKeyExW(root, path, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL);
    if (r) return r;
    r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r;
}

static HRESULT do_register(HKEY root)
{
    wchar_t dll[MAX_PATH], path[512];
    GetModuleFileNameW(g_inst, dll, MAX_PATH);
    LONG r = 0;
    _snwprintf(path, 512, L"Software\\Classes\\CLSID\\%ls", CLSID_STR);
    r |= set_str(root, path, NULL, L"Rose SAPI 5");
    _snwprintf(path, 512, L"Software\\Classes\\CLSID\\%ls\\InprocServer32", CLSID_STR);
    r |= set_str(root, path, NULL, dll);
    r |= set_str(root, path, L"ThreadingModel", L"Both");
    for (int i = 0; i < NVOICES; i++) {
        _snwprintf(path, 512, TOKENS L"Rose_%ls", VOICES[i].id);
        r |= set_str(root, path, NULL, VOICES[i].name);
        r |= set_str(root, path, VOICES[i].lcid, VOICES[i].name);
        r |= set_str(root, path, L"CLSID", CLSID_STR);
        r |= set_str(root, path, L"RoseVoice", VOICES[i].voice);
        r |= set_str(root, path, L"RoseLang", VOICES[i].lang);
        _snwprintf(path, 512, TOKENS L"Rose_%ls\\Attributes", VOICES[i].id);
        r |= set_str(root, path, L"Name", VOICES[i].name);
        r |= set_str(root, path, L"Gender", VOICES[i].gender);
        r |= set_str(root, path, L"Age", L"Adult");
        r |= set_str(root, path, L"Language", VOICES[i].lcid);
        r |= set_str(root, path, L"Vendor", L"Rose");
    }
    return r ? E_ACCESSDENIED : S_OK;  /* sem permissão no registro */
}

static HRESULT do_unregister(HKEY root)
{
    wchar_t path[512];
    _snwprintf(path, 512, L"Software\\Classes\\CLSID\\%ls", CLSID_STR);
    RegDeleteTreeW(root, path);
    for (int i = 0; i < NVOICES; i++) {
        _snwprintf(path, 512, TOKENS L"Rose_%ls", VOICES[i].id);
        RegDeleteTreeW(root, path);
    }
    return S_OK;
}

STDAPI DllRegisterServer(void) { return do_register(HKEY_LOCAL_MACHINE); }
STDAPI DllUnregisterServer(void) { return do_unregister(HKEY_LOCAL_MACHINE); }

/* regsvr32 /n /i:user: registro só para o usuário atual, sem administrador */
STDAPI DllInstall(BOOL install, LPCWSTR cmd)
{
    HKEY root = (cmd && !_wcsicmp(cmd, L"user")) ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    return install ? do_register(root) : do_unregister(root);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    if (reason == DLL_PROCESS_ATTACH) { g_inst = inst; DisableThreadLibraryCalls(inst); }
    return TRUE;
}
