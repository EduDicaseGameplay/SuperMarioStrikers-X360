// OS da Nintendo (Dolphin SDK) no Xbox 360, para Super Mario Strikers: só o que o jogo usa (medido no link,
// Documentation/PLATFORM_PLAN.md). O jogo não cria threads: tudo roda na thread do jogo, e o que vem de fora chega
// pela fila de interrupções (xe_sys.cpp), entregue aqui quando as interrupções estão ligadas.
// A arena e o heap são os do SDK (OSArena.c e OSAlloc.c da decompilação, compilados do stage); aqui só a arena é
// apontada para o bloco MEM1.
#include <dolphin/os.h>
#include <string.h>
#include "xe_platform.h"
extern "C" void* _ReturnAddress(void);  // intrínseco do compilador (o XDK não tem intrin.h)
#pragma intrinsic(_ReturnAddress)

extern "C" {

// ------------------------------------------------------------------ relógios da memória baixa do GameCube
// OS_BUS_CLOCK/OS_CORE_CLOCK/OS_TIMER_CLOCK leem estes campos: com valor errado toda conversão de tempo do jogo erra.
u32 __OSBusClock = 162000000u;   // 162 MHz
u32 __OSCoreClock = 486000000u;  // 486 MHz
u32 __OSFpscrEnableBits = 0;
u32 __OSPhysicalMemSize = 0;
volatile int __OSTVMode = 0;     // VI_NTSC

// ------------------------------------------------------------------ MEM1
unsigned xe_mem1_base = 0;
unsigned xe_mem1_size = 0;

static const u32 kMem1Size = 32u << 20;  // 32 MiB: o GameCube tinha 24 MiB para DOL + arena; a arena aqui é toda

void xe_os_init(void)
{
    xe_irq_init();
    void* m = xe_sys_phys_alloc(kMem1Size, 4096);
    if (!m)
        xe_fatal("nao foi possivel reservar MEM1 (%u MiB)", kMem1Size >> 20);
    xe_mem1_base = (u32)m;
    xe_mem1_size = kMem1Size;
    __OSPhysicalMemSize = kMem1Size;
    OSSetArenaLo(m);
    OSSetArenaHi((u8*)m + kMem1Size);
    xe_log("[os] MEM1 %08X..%08X (%u MiB)", xe_mem1_base, xe_mem1_base + kMem1Size, kMem1Size >> 20);
    xe_gx_platform_init();  // a janela de memória do núcleo GX = MEM1 (Source/xenon/gx/str_gx_glue.cpp)
}

// ------------------------------------------------------------------ relatórios
void OSReport(const char* msg, ...)
{
    va_list ap;
    va_start(ap, msg);
    xe_vlog(msg, ap);
    va_end(ap);
}

void OSVReport(const char* msg, va_list list) { xe_vlog(msg, list); }

void OSPanic(const char* file, int line, const char* msg, ...)
{
    char text[512];
    va_list ap;
    va_start(ap, msg);
    _vsnprintf(text, sizeof(text) - 1, msg, ap);
    text[sizeof(text) - 1] = 0;
    va_end(ap);
    xe_fatal("OSPanic %s:%d: %s", file, line, text);
}

// ------------------------------------------------------------------ interrupções
// Os tratadores rodam na thread de interrupções (xe_sys.cpp), em paralelo com o jogo, como uma interrupção que
// corta o código a qualquer instrução no Gekko. "Desligar as interrupções" é segurar a seção crítica dela (estado por
// thread). Ligadas na partida: no GameCube o OSInit do __start as deixa ligadas antes do main().
extern "C" {
int xe_cpu_enabled(void);
int xe_cpu_in_handler(void);
int xe_cpu_disable(void* who);
int xe_cpu_restore(int level, void* who);
void xe_sys_yield(void);
}

// Pontos em que o jogo espera algo de uma interrupção: com as interrupções ligadas, dá a vez à thread delas.
extern "C" void xe_gx_flush_hints(void);  // Source/xenon/gx/str_gx_glue.cpp

void xe_irq_run(void)
{
    xe_gx_flush_hints();  // avisos de memória de outras threads entram na fila do GX pela thread do jogo
    if (xe_cpu_enabled() && xe_irq_pending())
        xe_sys_yield();
}

int xe_irq_state(void) { return xe_cpu_in_handler() ? 2 : xe_cpu_enabled(); }

// _ReturnAddress: o ponto do jogo que desligou as interrupções (diagnóstico do pulso; Tools/addr2sym.py traduz).
BOOL OSDisableInterrupts(void)
{
    XE_API(2, "OSDisableInterrupts");
    return xe_cpu_disable(_ReturnAddress()) ? TRUE : FALSE;
}
BOOL OSEnableInterrupts(void) { return xe_cpu_restore(1, _ReturnAddress()) ? TRUE : FALSE; }
BOOL OSRestoreInterrupts(BOOL level) { return xe_cpu_restore(level ? 1 : 0, _ReturnAddress()) ? TRUE : FALSE; }

void OSYieldThread(void)
{
    XE_API(3, "OSYieldThread");
    // Só há uma thread do jogo: dá a vez às interrupções.
    xe_irq_run();
}

void OSClearStack(u8 val) { (void)val; }

// ------------------------------------------------------------------ tempo
// OSTime conta a 40,5 MHz desde 2000-01-01 (o relógio do GameCube é acertado pelo RTC na partida).
static unsigned long long s_qpc0 = 0;
static unsigned long long s_ticks0 = 0;

static unsigned long long ticks_now(void)
{
    if (!s_qpc0)
    {
        s_qpc0 = xe_sys_qpc();
        s_ticks0 = xe_sys_seconds_since_2000() * (unsigned long long)OS_TIMER_CLOCK;
    }
    const unsigned long long f = xe_sys_qpf();
    const unsigned long long d = xe_sys_qpc() - s_qpc0;
    // sem estourar 64 bits: parte inteira de segundos e o resto
    return s_ticks0 + (d / f) * OS_TIMER_CLOCK + ((d % f) * OS_TIMER_CLOCK) / f;
}

OSTime OSGetTime(void)
{
    XE_API(0, "OSGetTime");
    return (OSTime)ticks_now();
}
OSTick OSGetTick(void)
{
    XE_API(1, "OSGetTick");
    return (OSTick)ticks_now();
}

// Dias desde 2000-01-01 -> data (calendário gregoriano; 2000-01-01 foi sábado).
void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* td)
{
    const s64 clock = (s64)OS_TIMER_CLOCK;
    s64 secs = ticks / clock;
    s64 rem = ticks % clock;
    if (rem < 0)
    {
        rem += clock;
        secs--;
    }
    td->msec = (int)(rem * 1000 / clock);
    td->usec = (int)((rem * 1000000 / clock) % 1000);
    s64 days = secs / 86400;
    int daySec = (int)(secs % 86400);
    if (daySec < 0)
    {
        daySec += 86400;
        days--;
    }
    td->hour = daySec / 3600;
    td->min = (daySec / 60) % 60;
    td->sec = daySec % 60;
    td->wday = (int)((6 + days % 7 + 7) % 7);
    int year = 2000;
    for (;;)
    {
        const int ylen = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 366 : 365;
        if (days < ylen)
            break;
        days -= ylen;
        year++;
    }
    td->year = year;
    td->yday = (int)days;
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
    int mon = 0;
    for (; mon < 12; mon++)
    {
        const int len = mdays[mon] + ((mon == 1 && leap) ? 1 : 0);
        if (days < len)
            break;
        days -= len;
    }
    td->mon = mon;
    td->mday = (int)days + 1;
}

// ------------------------------------------------------------------ console, idioma e modos (SRAM)
static u32 s_progressive = 0;
static u32 s_euRgb60 = 0;
static u32 s_soundMode = OS_SOUND_MODE_STEREO;
static u8 s_language = 0;  // OS_LANG_ENGLISH; o disco USA usa inglês de qualquer forma (main.cpp)

u32 OSGetConsoleType(void) { return OS_CONSOLE_RETAIL1; }
u8 OSGetLanguage(void) { return s_language; }
u32 OSGetProgressiveMode(void) { return s_progressive; }
void OSSetProgressiveMode(u32 on) { s_progressive = on ? 1u : 0u; }
u32 OSGetEuRgb60Mode(void) { return s_euRgb60; }
void OSSetEuRgb60Mode(u32 on) { s_euRgb60 = on ? 1u : 0u; }
u32 OSGetSoundMode(void) { return s_soundMode; }
void OSSetSoundMode(u32 mode) { s_soundMode = mode; }

// ------------------------------------------------------------------ reset e erros
BOOL OSGetResetButtonState(void) { return FALSE; }  // TODO(port): ligar ao botão Guide/combinação quando houver PAD
u32 OSGetResetCode() { return 0; }

void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu)
{
    xe_log("[os] OSResetSystem(reset=%d, code=%08X, menu=%d)", reset, resetCode, forceMenu);
    xe_sys_relaunch(forceMenu ? 1 : 0);
}

static OSErrorHandler s_errorHandlers[32];

OSErrorHandler OSSetErrorHandler(OSError error, OSErrorHandler handler)
{
    if (error >= 32)
        return NULL;
    OSErrorHandler prev = s_errorHandlers[error];
    s_errorHandlers[error] = handler;
    return prev;
}

// ------------------------------------------------------------------ caches
// No Gekko o CPU e a GPU/DMA não compartilham o cache. Aqui a memória é uma só; os avisos servem ao núcleo GX, que
// guarda listas e texturas por endereço (lm_gx_invalidate do LuigisMansion-X360). Sem GX ligado ainda, só o
// DCZeroRange tem efeito.
void (*xe_gx_memory_hint)(void* p, u32 n) = 0;

static void hint(void* p, u32 n)
{
    if (xe_gx_memory_hint && p && n)
        xe_gx_memory_hint(p, n);
}

void DCFlushRange(void* addr, u32 nBytes) { hint(addr, nBytes); }
void DCFlushRangeNoSync(void* addr, u32 nBytes) { hint(addr, nBytes); }
void DCStoreRange(void* addr, u32 nBytes) { hint(addr, nBytes); }
void DCStoreRangeNoSync(void* addr, u32 nBytes) { hint(addr, nBytes); }
void DCInvalidateRange(void* addr, u32 nBytes) { hint(addr, nBytes); }

void DCZeroRange(void* addr, u32 nBytes)
{
    // zera as linhas de 32 bytes que cobrem o intervalo, como o dcbz
    const u32 start = (u32)addr & ~31u;
    const u32 end = ((u32)addr + nBytes + 31u) & ~31u;
    memset((void*)start, 0, end - start);
    hint((void*)start, end - start);
}

void LCEnable(void) {}
void LCDisable(void) {}
void PPCSync(void) {}

}  // extern "C"
