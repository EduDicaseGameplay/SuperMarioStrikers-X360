// Cola entre o Super Mario Strikers e o núcleo GX do port do Super Mario Sunshine 360 (Source/thirdparty/sms_gx,
// cópia do LuigisMansion-X360). O jogo chama a API GX nativa (gx_api.cpp do núcleo) com ponteiros nativos; os
// endereços que o núcleo guarda são "físicos" relativos à janela de memória, que aponta para o bloco MEM1
// (xe_os.cpp), como o patch 04-mem1-anywhere do Sunshine 360. Compilado por Xbox360\build_gx.ps1 com o prelude do
// núcleo. Os ganchos de plataforma abaixo são os que o núcleo espera do port do Sunshine (respondidos aqui como o
// lm_gx_platform.cpp do LuigisMansion-X360 os respondeu).
#include <xtl.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sms_gx/gx_pc.h>

namespace gx
{
void GXPC_SetMemBase(void* base, uint32_t size);
void memoryWritten(const void* p, size_t n);
}

extern "C" {
void xe_log(const char* fmt, ...);
extern unsigned xe_mem1_base;
extern unsigned xe_mem1_size;
extern void (*xe_gx_memory_hint)(void* p, unsigned long n);

// ------------------------------------------------------------------ pipe (GXVert.h do Strikers, patch 46)
void xe_gx_pipe8(unsigned char v) { GXPC_Put8(v); }
void xe_gx_pipe16(unsigned short v) { GXPC_Put16(v); }
void xe_gx_pipe32(unsigned long v) { GXPC_Put32((uint32_t)v); }
void xe_gx_pipef32(float v) { GXPC_PutF32(v); }
}

// O objeto `xe_wg_pipe` (tipo XeWGPipe do GXVert.h do Strikers) é definido em Source/xenon/platform/xe_gx_pipe.cpp,
// compilado com os cabeçalhos do jogo.

extern "C" {

// ------------------------------------------------------------------ avisos de memória (DC*, DVD, cartão)
// Todo intervalo vai ao núcleo: as caches de listas e de texturas confiam nesses carimbos por vários quadros (LM-16
// do LuigisMansion-X360: descartar intervalos pequenos deixou listas e vértices velhos na tela). Os pequenos só
// carimbam o relógio de escrita, sem uma entrada na fila cada (custo medido no LM360 0.2.1).
// A fila do núcleo tem um produtor só, a thread do jogo (ARCHITECTURE.md do Sunshine 360). Avisos de outras threads
// (fim de leitura do disco e do cartão, na thread de interrupções) só carimbam as páginas na hora (memoryWritten é
// atômico) e guardam o intervalo; a thread do jogo os põe na fila em xe_gx_flush_hints. Sem isso a thread de
// interrupções travou dentro do GXPC_InvalidateRange (boot08 no Xenia, 2026-11-27).
extern DWORD s_gameThreadId;  // xe_sys.cpp
static CRITICAL_SECTION s_hintLock;
static bool s_hintInit = false;
struct Hint
{
    void* p;
    unsigned long n;
};
static Hint s_hints[256];
static int s_hintCount = 0;
static bool s_hintOverflow = false;

static void memory_hint(void* p, unsigned long n)
{
    if (!p || !n)
        return;
    if (GetCurrentThreadId() == s_gameThreadId)
    {
        if (n < 256)
            gx::memoryWritten(p, n);
        else
            GXPC_InvalidateRange(p, (uint32_t)n);
        return;
    }
    gx::memoryWritten(p, n);
    if (n < 256)
        return;
    EnterCriticalSection(&s_hintLock);
    if (s_hintCount < 256)
    {
        s_hints[s_hintCount].p = p;
        s_hints[s_hintCount].n = n;
        s_hintCount++;
    }
    else
        s_hintOverflow = true;  // as páginas já estão carimbadas; só a queda de cópias EFB sobre elas atrasa
    LeaveCriticalSection(&s_hintLock);
}

// Na thread do jogo: põe na fila do núcleo os avisos que chegaram de outras threads.
void xeGxFlushCacheWrites(void);  // sms_gx xe_gx_hlsl.cpp (STR360): cache de shaders gravado fora da thread de render
extern DWORD s_gameThreadId;     // xe_sys.cpp
char* getenv(const char* name);  // xe_env.cpp

void xe_gx_flush_hints(void)
{
    if (GetCurrentThreadId() == s_gameThreadId)
        xeGxFlushCacheWrites();
    if (!s_hintCount)
        return;
    Hint local[256];
    int n;
    EnterCriticalSection(&s_hintLock);
    n = s_hintCount;
    memcpy(local, s_hints, n * sizeof(Hint));
    s_hintCount = 0;
    if (s_hintOverflow)
    {
        s_hintOverflow = false;
        xe_log("[gx] mais de 256 avisos de memoria entre duas entregas: alguns so carimbados");
    }
    LeaveCriticalSection(&s_hintLock);
    for (int i = 0; i < n; i++)
        GXPC_InvalidateRange(local[i].p, (uint32_t)local[i].n);
}

// Chamado pela plataforma depois de reservar o MEM1, antes do GXInit do jogo.
void xe_gx_platform_init(void)
{
    gx::GXPC_SetMemBase((void*)xe_mem1_base, xe_mem1_size);
    if (!s_hintInit)
    {
        InitializeCriticalSection(&s_hintLock);
        s_hintInit = true;
    }
    xe_gx_memory_hint = memory_hint;
    xe_log("[gx] janela de memoria do nucleo: %08X (+%u MiB)", xe_mem1_base, xe_mem1_size >> 20);
    // 16:9 (padrão): o EFB e a tela ficam 4/3 mais largos que os 4:3 do GameCube (1280x720 cheio), como o widescreen
    // do Sunshine 360; o jogo alarga a câmera pelo mesmo fator (patch 54, GetAspectRatio e tabelas widescreen). A arte
    // 2D dos menus fica centrada na proporção certa. STR_WIDESCREEN=0 volta ao 4:3 (só para comparação em teste).
    const char* ws = getenv("STR_WIDESCREEN");
    const float wide = (ws && ws[0] == '0') ? 1.0f : (16.0f / 9.0f) / (4.0f / 3.0f);
    GXPC_SetWidescreen(wide);
    xe_log("[gx] tela %s (largura %.3f x 4:3)", wide > 1.0f ? "16:9" : "4:3", wide);
}

// ------------------------------------------------------------------ ganchos que o núcleo espera do port do Sunshine
int clock_gettime(int, struct timespec* ts)
{
    static LARGE_INTEGER f = {0};
    LARGE_INTEGER n;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&n);
    ts->tv_sec = (time_t)(n.QuadPart / f.QuadPart);
    ts->tv_nsec = (long)((n.QuadPart % f.QuadPart) * 1000000000LL / f.QuadPart);
    return 0;
}

FILE* xe_logfile(void)
{
    static FILE* f = 0;
    if (!f)
    {
        f = fopen("game:\\strikers_gx.log", "w");
    }
    return f;
}

// As esperas do lado do jogo no núcleo consultam o OS e o DSP do Sunshine. Aqui o OS é o da plataforma do Strikers e
// a thread de render nunca pode rodá-lo (armadilha registrada no ARCHITECTURE.md do Sunshine 360): não fazem nada.
int port_audio_dsp_reply_ready(void) { return 0; }
void port_irq_check(void) {}
double port_idle_seconds(void) { return 0.0; }
void xe_bench_frame(double, double, double, double, double, double, unsigned, unsigned) {}
volatile LONG g_xeCondSignals = 0, g_xeCondWaits = 0;
float sms_msl_sinf(float x) { return sinf(x); }
float sms_msl_cosf(float x) { return cosf(x); }
}

extern "C" unsigned xe_gx_frames(void) { return GXPC_FrameCount(); }

// O pulso (xe_sys.cpp) esvazia o log do GX a cada 2 s. Sem buffer, o conteúdo saía nulo no Xenia, que fecha o
// processo à força (boot09/boot10: 443 bytes zerados); o nosso log, com fflush periódico, chega inteiro.
extern "C" void xe_gx_log_flush(void)
{
    FILE* f = xe_logfile();
    if (f)
        fflush(f);
}

double g_dspSeconds = 0.0;
void WINAPI xe_vblank(D3DVBLANKDATA*) {}
