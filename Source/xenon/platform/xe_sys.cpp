// Lado XDK da plataforma: memória, relógio, fila de "interrupções" e reinício. Só cabeçalhos do XDK aqui; o lado do
// SDK da Nintendo (xe_os.cpp, xe_dvd.cpp, xe_vi.cpp) usa estas funções C, para os dois mundos de tipos não se misturarem
// (mesma separação do xe_fiber.cpp do Sunshine 360).
#include <xtl.h>
#include <stdio.h>
#include <string.h>
#include "xe_platform.h"

extern "C" {

// ------------------------------------------------------------------ memória
void* xe_sys_phys_alloc(unsigned size, unsigned align)
{
    // Memória física contínua: a janela do núcleo GX é um bloco só (como o patch 04-mem1-anywhere do Sunshine 360).
    void* p = XPhysicalAlloc(size, MAXULONG_PTR, align, PAGE_READWRITE);
    if (p)
        memset(p, 0, size);
    return p;
}

void* xe_sys_virtual_at(unsigned addr, unsigned size)
{
    // Reserva e confirma num endereço fixo, ou onde o sistema escolher (addr 0: do topo para baixo, a região alta).
    void* p = VirtualAlloc(addr ? (void*)addr : NULL, size, MEM_RESERVE | MEM_COMMIT | (addr ? 0 : MEM_TOP_DOWN),
                           PAGE_READWRITE);
    if (p && addr && (unsigned)p != addr)
    {
        VirtualFree(p, 0, MEM_RELEASE);
        return NULL;
    }
    if (p)
        memset(p, 0, size);
    return p;
}

// ------------------------------------------------------------------ relógio
unsigned long long xe_sys_qpc(void)
{
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return (unsigned long long)n.QuadPart;
}

unsigned long long xe_sys_qpf(void)
{
    static LARGE_INTEGER f = {0};
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    return (unsigned long long)f.QuadPart;
}

// Segundos desde 2000-01-01 00:00 no fuso do console (a época do relógio do GameCube).
unsigned long long xe_sys_seconds_since_2000(void)
{
    SYSTEMTIME st;
    FILETIME ft, ft2000;
    GetLocalTime(&st);
    SystemTimeToFileTime(&st, &ft);
    SYSTEMTIME s2000 = {0};
    s2000.wYear = 2000;
    s2000.wMonth = 1;
    s2000.wDay = 1;
    SystemTimeToFileTime(&s2000, &ft2000);
    ULARGE_INTEGER a, b;
    a.LowPart = ft.dwLowDateTime;
    a.HighPart = ft.dwHighDateTime;
    b.LowPart = ft2000.dwLowDateTime;
    b.HighPart = ft2000.dwHighDateTime;
    return a.QuadPart > b.QuadPart ? (a.QuadPart - b.QuadPart) / 10000000ull : 0;
}

void xe_sys_sleep_ms(unsigned ms) { Sleep(ms); }
void xe_sys_yield(void) { Sleep(0); }

// ------------------------------------------------------------------ fila de interrupções
// Eventos de outras threads do host (fim de leitura do disco, retraço, DMA de áudio) são entregues na thread do jogo,
// com as "interrupções" ligadas, como o Gekko faria (desenho do irq_post do LuigisMansion-X360).
struct IrqItem
{
    void (*fn)(void*);
    void* arg;
};
static IrqItem s_irq[512];
static volatile LONG s_irqCount = 0;
static CRITICAL_SECTION s_irqLock;
static bool s_irqInit = false;
static HANDLE s_irqWake = NULL;      // acorda a thread de interrupções (abaixo)
static void irq_thread_start(void);  // abaixo, com a thread

void xe_irq_init(void)
{
    if (!s_irqInit)
    {
        InitializeCriticalSection(&s_irqLock);
        s_irqInit = true;
        irq_thread_start();
    }
}

extern "C" int xe_irq_state(void);  // xe_os.cpp: 1 ligadas, 0 desligadas, 2 dentro de um tratador

// Diagnóstico: a fila passou da metade sem ser atendida. Registra uma vez quem está nela e o estado das
// interrupções (boot02 no Xenia: a fila encheu mesmo com o retraço agregado).
static void irq_report_locked(void)
{
    static bool reported = false;
    if (reported)
        return;
    reported = true;
    xe_log("[irq] fila com %ld itens sem entrega; interrupcoes=%d", s_irqCount, xe_irq_state());
    for (LONG i = 0; i < s_irqCount;)
    {
        LONG j = i;
        while (j < s_irqCount && s_irq[j].fn == s_irq[i].fn)
            j++;
        xe_log("[irq]   %ld x fn %08X", j - i, (unsigned)s_irq[i].fn);
        i = j;
    }
}

void xe_irq_post(void (*fn)(void*), void* arg)
{
    EnterCriticalSection(&s_irqLock);
    if (s_irqCount == 256)
        irq_report_locked();
    if (s_irqCount < (LONG)(sizeof(s_irq) / sizeof(s_irq[0])))
    {
        s_irq[s_irqCount].fn = fn;
        s_irq[s_irqCount].arg = arg;
        InterlockedIncrement(&s_irqCount);
        LeaveCriticalSection(&s_irqLock);
        SetEvent(s_irqWake);
        return;
    }
    LeaveCriticalSection(&s_irqLock);
    xe_fatal("fila de interrupcoes cheia (512)");
}

int xe_irq_pending(void) { return s_irqCount != 0; }

// Tira o próximo item (ordem de chegada). Devolve 0 se a fila está vazia.
int xe_irq_pop(void (**fn)(void*), void** arg)
{
    if (!s_irqCount)
        return 0;
    EnterCriticalSection(&s_irqLock);
    int ok = 0;
    if (s_irqCount)
    {
        *fn = s_irq[0].fn;
        *arg = s_irq[0].arg;
        memmove(&s_irq[0], &s_irq[1], (s_irqCount - 1) * sizeof(IrqItem));
        InterlockedDecrement(&s_irqCount);
        ok = 1;
    }
    LeaveCriticalSection(&s_irqLock);
    return ok;
}

// ------------------------------------------------------------------ interrupções assíncronas
// No GameCube uma interrupção corta o código do jogo em qualquer instrução; laços de espera do jogo (`while (!flag)`)
// dependem disso. Aqui os tratadores rodam numa thread própria (núcleo 2), como o port de PC conclui as leituras de
// disco na thread do leitor. "Interrupções desligadas" é uma seção crítica: enquanto o jogo a segura
// (OSDisableInterrupts), nenhum tratador roda; o tratador a segura enquanto roda. O estado é por thread (TLS), então
// um tratador que desliga e religa as interrupções não mexe no estado da thread do jogo.
// Primeiro teste que mostrou a necessidade: boot05 no Xenia (2026-11-27), o jogo parado com uma interrupção na fila.
static CRITICAL_SECTION s_cpu;
static __declspec(thread) int t_disabled = 0;  // 0: interrupções ligadas nesta thread
static __declspec(thread) int t_inHandler = 0;
static void (*s_irqPeriodic)(void) = 0;        // a bomba de áudio (xe_audio.cpp), a cada volta da thread

// Diagnóstico (pulso): quem segura a trava, de onde no jogo ela foi tomada, e o tratador que está rodando.
static volatile DWORD s_cpuOwner = 0;
static void* volatile s_cpuTaker = 0;
static void* volatile s_irqCurrent = 0;
static DWORD s_irqThreadId = 0;
DWORD s_gameThreadId = 0;

int xe_cpu_enabled(void) { return t_disabled ? 0 : 1; }
int xe_cpu_in_handler(void) { return t_inHandler; }
void* xe_cpu_taker(void) { return s_cpuTaker; }  // de onde a thread que segura a trava a tomou (xe_vi.cpp)
int xe_on_game_thread(void) { return GetCurrentThreadId() == s_gameThreadId; }  // ONLINE: xe_dvd.cpp

int xe_cpu_disable(void* who)
{
    const int prev = !t_disabled;
    if (prev)
    {
        EnterCriticalSection(&s_cpu);
        t_disabled = 1;
        s_cpuOwner = GetCurrentThreadId();
        s_cpuTaker = who;
    }
    return prev;
}

int xe_cpu_restore(int level, void* who)
{
    const int prev = !t_disabled;
    if (level && t_disabled)
    {
        t_disabled = 0;
        s_cpuOwner = 0;
        s_cpuTaker = 0;
        LeaveCriticalSection(&s_cpu);
    }
    else if (!level && !t_disabled)
    {
        EnterCriticalSection(&s_cpu);
        t_disabled = 1;
        s_cpuOwner = GetCurrentThreadId();
        s_cpuTaker = who;
    }
    return prev;
}

void xe_irq_set_periodic(void (*fn)(void)) { s_irqPeriodic = fn; }

void xe_trace_set_stack(unsigned lo, unsigned hi);
int xe_trace_last(unsigned* out, int n);
unsigned xe_trace_count(void);
char* getenv(const char* name);
int xe_trace_claim(const char* name, unsigned stackBytes);
void xeGxQueueState(char* buf, int n);  // sms_gx xe_gx_queue.cpp (STR360)
void xe_dvd_dump_recent(void);          // xe_dvd.cpp
void xe_dvd_dump_open(void);            // xe_dvd_host.cpp: arquivos do jogo abertos agora (STR-28)
int xe_dvd_open_count(int* peak);
// STR_TRACE_THREAD=irq (strikers_env.txt): o rastro do build -Trace segue esta thread em vez da do jogo (callbacks de
// áudio, DVD e cartão rodam aqui).
static bool s_traceIrq = false;

// STR_IRQ_STRESS=1 (só teste): a thread de interrupções gira sem esperar e, a cada volta, entra e sai de uma seção
// crítica do MusyX (hwDisableIrq/hwEnableIrq), como faz quando mixa áudio. Força no Xenia a corrida que o console teve
// por acaso: com o contador global do MusyX a thread do jogo ficava com as interrupções desligadas (STR-27).
void hwDisableIrq(void);
void hwEnableIrq(void);

static DWORD WINAPI irq_thread(LPVOID)
{
    t_disabled = 1;  // um tratador roda com as interrupções desligadas, como no Gekko
    t_inHandler = 1;
    if (xe_trace_claim("irq", 256 * 1024))  // pilha de 256 KiB (CreateThread abaixo)
        s_traceIrq = true;
    const char* st = getenv("STR_IRQ_STRESS");
    const bool stress = st && st[0] == '1';
    if (stress)
        xe_log("[irq] STR_IRQ_STRESS: thread de interrupcoes em modo de estresse (teste)");
    for (;;)
    {
        WaitForSingleObject(s_irqWake, stress ? 0 : 2);  // 2 ms: a bomba de áudio também precisa de voltas regulares
        EnterCriticalSection(&s_cpu);
        if (stress)
        {
            hwDisableIrq();
            for (volatile int k = 0; k < 3000; k++)
            {
            }
            hwEnableIrq();
        }
        s_cpuOwner = GetCurrentThreadId();
        s_cpuTaker = 0;
        void (*fn)(void*);
        void* arg;
        while (xe_irq_pop(&fn, &arg))
        {
            s_irqCurrent = (void*)fn;
            fn(arg);
        }
        if (s_irqPeriodic)
        {
            s_irqCurrent = (void*)s_irqPeriodic;
            s_irqPeriodic();
        }
        s_irqCurrent = 0;
        s_cpuOwner = 0;
        LeaveCriticalSection(&s_cpu);
        if (stress)
            Sleep(0);  // deixa a thread do jogo pegar a trava entre as voltas
    }
}

static void irq_thread_start(void)
{
    InitializeCriticalSection(&s_cpu);
    s_irqWake = CreateEvent(NULL, FALSE, FALSE, NULL);
    s_gameThreadId = GetCurrentThreadId();  // xe_irq_init roda na partida, na thread do jogo
    HANDLE t = CreateThread(NULL, 256 * 1024, irq_thread, NULL, CREATE_SUSPENDED, &s_irqThreadId);
    XSetThreadProcessor(t, 4);
    SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL);
    ResumeThread(t);
}

// ------------------------------------------------------------------ pastas (cartão de memória)
void xe_sys_mkdir(const char* path) { CreateDirectoryA(path, NULL); }

int xe_sys_delete(const char* path) { return DeleteFileA(path) ? 1 : 0; }

// Chama fn(nome) para cada arquivo que casa com o padrão (ex.: "game:\\saves\\card_a\\*.gci").
void xe_sys_list(const char* pattern, void (*fn)(const char* name, void* ctx), void* ctx)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            fn(fd.cFileName, ctx);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

// ------------------------------------------------------------------ retraço (VI)
// Provisório até o GX: relógio de 59,94 Hz (NTSC) numa thread do núcleo 2, pelo QueryPerformanceCounter. Com o
// dispositivo D3D criado, o retraço passa a vir do vblank do console (D3DDevice_SetVerticalBlankCallback), como no
// Sunshine 360 e no SoR (ritmo por vblank: o relógio a 59,92 Hz repetia quadros contra a TV a 60 Hz).
static void (*s_onRetrace)(void*) = 0;
static HANDLE s_vblankEvent = NULL;
// Retraços ainda não entregues. A thread só posta uma interrupção quando não há outra pendente; o tratador recebe
// quantos retraços passaram (o VI é um sinal de nível: com o jogo parado, os retraços não se acumulam na fila).
static volatile LONG s_retracePending = 0;

int xe_sys_vblank_take(void) { return (int)InterlockedExchange(&s_retracePending, 0); }

static DWORD WINAPI vblank_thread(LPVOID)
{
    const unsigned long long f = xe_sys_qpf();
    const unsigned long long period = f * 1001ull / 60000ull;  // 1/59,94 s
    unsigned long long next = xe_sys_qpc() + period;
    for (;;)
    {
        unsigned long long now = xe_sys_qpc();
        if (now + f / 500 < next)  // mais de 2 ms: dorme
        {
            Sleep(1);
            continue;
        }
        while (xe_sys_qpc() < next)
            YieldProcessor();
        next += period;
        if (xe_sys_qpc() > next + period)  // atraso grande (depurador): não acumula retraços
            next = xe_sys_qpc() + period;
        if (s_onRetrace && InterlockedIncrement(&s_retracePending) == 1)
            xe_irq_post(s_onRetrace, 0);
        SetEvent(s_vblankEvent);
    }
}

void xe_sys_vblank_start(void (*onRetrace)(void*))
{
    s_onRetrace = onRetrace;
    s_vblankEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 32 * 1024, vblank_thread, NULL, CREATE_SUSPENDED, NULL);
    XSetThreadProcessor(t, 4);
    SetThreadPriority(t, THREAD_PRIORITY_HIGHEST);
    ResumeThread(t);
}

void xe_sys_vblank_wait(unsigned timeoutMs) { WaitForSingleObject(s_vblankEvent, timeoutMs); }

// ------------------------------------------------------------------ contadores de chamada (diagnóstico)
// O XDK não tem GetThreadContext: para saber onde o jogo gira, as funções da plataforma que um laço de espera usaria
// contam as chamadas (xe_api_hit, xe_platform.h); o pulso mostra as que foram chamadas nos últimos 2 s.
static const char* s_apiNames[64];
static volatile LONG s_apiCount[64];

void xe_api_hit(int id, const char* name)
{
    s_apiNames[id & 63] = name;
    InterlockedIncrement(&s_apiCount[id & 63]);
}

static void xe_api_report(void)
{
    char line[512];
    int n = 0;
    for (int i = 0; i < 64; i++)
    {
        LONG c = InterlockedExchange(&s_apiCount[i], 0);
        if (c && n < (int)sizeof(line) - 48)
            n += _snprintf(line + n, sizeof(line) - n, " %s=%ld", s_apiNames[i], c);
    }
    line[n] = 0;
    xe_log("[pulso] chamadas da plataforma em 2 s:%s", n ? line : " nenhuma");
}

// ------------------------------------------------------------------ pulso de diagnóstico
// A cada 2 s, os contadores que dizem onde o jogo está, sem depender de OSReport do jogo: retraços, leituras de
// disco, quadros do GX, tiques de áudio e o estado das interrupções (o "stall watchdog" do LuigisMansion-X360).
unsigned xe_vi_retraces(void);
unsigned xe_dvd_reads(void);
unsigned xe_gx_frames(void);
void xe_gx_log_flush(void);
unsigned xe_audio_ticks(void);
int xe_irq_state(void);


// Pilha da thread do jogo (1 MiB, /STACK do link): o topo é guardado na partida; a profundidade usada é o endereço
// mais baixo com algum dado. Perto de 1 MiB = estouro (a thread morre sem conseguir rodar o filtro de exceção).
static unsigned s_gameStackTop = 0;
static HANDLE s_gameThread = NULL;

static unsigned game_stack_used(void)
{
    if (!s_gameStackTop)
        return 0;
    const unsigned low = (s_gameStackTop - 0x100000u + 0x2000u) & ~0xFFFu;  // pula a página de guarda
    for (unsigned a = low; a < s_gameStackTop; a += 256)
    {
        MEMORY_BASIC_INFORMATION mi;
        // STR-30: com VirtualQuery falhando, `mi` ficava sem valor e a conta dava lixo (console: "1058944 KiB"); o
        // despejo da pilha leu dali e matou a thread do pulso. Sem resposta, a profundidade fica desconhecida (0).
        if (VirtualQuery((void*)a, &mi, sizeof(mi)) == 0)
            return 0;
        if (mi.State != MEM_COMMIT)
        {
            const unsigned next = ((unsigned)mi.BaseAddress + (unsigned)mi.RegionSize - 256u) & ~255u;
            if (next < a || next >= s_gameStackTop)
                return 0;
            a = next;  // pula região não confirmada
            continue;
        }
        const unsigned* w = (const unsigned*)a;
        for (int i = 0; i < 64; i++)
            if (w[i])
                return s_gameStackTop - a;
    }
    return 0;
}

static DWORD WINAPI heartbeat_thread(LPVOID)
{
    unsigned lastGx = 0, still = 0;
    for (unsigned t = 2;; t += 2)
    {
        Sleep(2000);
        xe_api_report();  // o log do GX agora vai pelo xe_log assíncrono (sms_gx gx_fifo.cpp, STR360): nada a esvaziar
        const bool alive = s_gameThread && WaitForSingleObject(s_gameThread, 0) == WAIT_TIMEOUT;
        const unsigned used = game_stack_used();
        xe_log("[pulso] thread do jogo %s, pilha usada %u KiB de 1024", alive ? "viva" : "TERMINADA", used >> 10);
        static bool dumped = false;
        if (used > 900u * 1024u && used <= 0x100000u && !dumped)
        {
            // Estouro: os endereços de código no fundo da pilha mostram a função que se repete (Tools/addr2sym.py).
            dumped = true;
            const unsigned bottom = s_gameStackTop - used;
            char line[600];
            int n = 0, found = 0;
            for (unsigned a = bottom; a < bottom + 0x4000 && found < 48; a += 4)
            {
                unsigned v = 0;
                __try
                {
                    v = *(const unsigned*)a;
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    break;
                }
                if (v >= 0x82000000u && v < 0x83000000u)
                {
                    n += _snprintf(line + n, sizeof(line) - n, " %08X", v);
                    found++;
                    if (n > 520)
                    {
                        xe_log("[pilha]%s", line);
                        n = 0;
                    }
                }
            }
            if (n)
                xe_log("[pilha]%s", line);
        }
        const unsigned gxf = xe_gx_frames();
        const DWORD owner = s_cpuOwner;
        int filePeak = 0;
        const int files = xe_dvd_open_count(&filePeak);
        xe_log("[pulso] %us: retracos %u, leituras %u, quadros GX %u, audio %u tiques, fila %ld, arquivos abertos %d "
               "(pico %d de 32); trava: %s, tomada em %08X, tratador %08X", t, xe_vi_retraces(), xe_dvd_reads(), gxf,
               xe_audio_ticks(), s_irqCount, files, filePeak,
               owner == 0 ? "livre" : owner == s_gameThreadId ? "jogo" : owner == s_irqThreadId ? "interrupcoes" : "outra",
               (unsigned)s_cpuTaker, (unsigned)s_irqCurrent);
        still = (gxf == lastGx) ? still + 1 : 0;
        lastGx = gxf;
        if (still == 2 || (still > 2 && still % 10 == 0))
        {
            char q[320];
            xeGxQueueState(q, sizeof(q));
            xe_log("[pulso] %s", q);
            if (still == 2)
            {
                xe_dvd_dump_recent();  // os últimos arquivos pedidos ao disco (xe_dvd.cpp)
                xe_dvd_dump_open();    // e os que estão abertos agora (xe_dvd_host.cpp)
            }
        }
        // Quadros parados há 4 s com o build de rastro (-Trace): as últimas funções em que a thread do jogo entrou
        // (xe_trace.cpp), da mais nova para a mais velha. Uma vez por parada, e de novo a cada 20 s.
        if ((still == 2 || (still > 2 && still % 10 == 0)) && xe_trace_count())
        {
            unsigned last[160];
            const int k = xe_trace_last(last, 160);
            xe_log("[rastro] %u entradas no total; ultimas %d:", xe_trace_count(), k);
            char line[600];
            int n = 0;
            for (int i = 0; i < k; i++)
            {
                n += _snprintf(line + n, sizeof(line) - n, " %08X", last[i]);
                if (n > 500 || i == k - 1)
                {
                    xe_log("[rastro]%s", line);
                    n = 0;
                }
            }
        }
    }
    return 0;  // não chega aqui (o compilador não vê o laço infinito através do __try)
}

// Exceção não tratada em qualquer thread: grava no log código, endereço, IAR (instrução), LR (quem chamou) e r1, e
// esvazia o log, para nunca mais o jogo morrer em silêncio (boot15: a thread do jogo morreu numa escrita em .rdata e
// o resto seguiu rodando). Tools/addr2sym.py traduz os endereços pelo mapa do link.
static LONG WINAPI unhandled_filter(EXCEPTION_POINTERS* ep)
{
    const EXCEPTION_RECORD* r = ep->ExceptionRecord;
    const CONTEXT* c = ep->ContextRecord;
    xe_log("[excecao] codigo %08X em %08X (thread %s) IAR %08X LR %08X r1 %08X%s", (unsigned)r->ExceptionCode,
           (unsigned)r->ExceptionAddress, GetCurrentThreadId() == s_gameThreadId ? "do jogo" : "da plataforma",
           (unsigned)c->Iar, (unsigned)c->Lr, (unsigned)c->Gpr1,
           r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2 ? "" : "");
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        xe_log("[excecao] %s no endereco %08X", r->ExceptionInformation[0] ? "escrita" : "leitura",
               (unsigned)r->ExceptionInformation[1]);
    xe_log_flush();
    return EXCEPTION_CONTINUE_SEARCH;
}

void xe_sys_heartbeat_start(void)
{
    SetUnhandledExceptionFilter(unhandled_filter);
    volatile unsigned here = 0;
    s_gameStackTop = ((unsigned)&here + 0xFFFFu) & ~0xFFFFu;  // perto do topo: a partida roda no começo da pilha
    const char* tt = getenv("STR_TRACE_THREAD");
    if (!s_traceIrq && (!tt || strcmp(tt, "game") == 0))  // padrão: a thread do jogo
        xe_trace_set_stack(s_gameStackTop - 0x100000u, s_gameStackTop);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_gameThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    HANDLE t = CreateThread(NULL, 32 * 1024, heartbeat_thread, NULL, CREATE_SUSPENDED, NULL);
    XSetThreadProcessor(t, 4);
    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
    ResumeThread(t);
}

// ------------------------------------------------------------------ reinício
void xe_sys_relaunch(int toDashboard)
{
    xe_log("[os] reinicio pedido pelo jogo (%s)", toDashboard ? "painel" : "jogo");
    xe_log_flush();
    if (toDashboard)
        XLaunchNewImage(XLAUNCH_KEYWORD_DEFAULT_APP, 0);
    else
        XLaunchNewImage("game:\\default.xex", 0);
}

}  // extern "C"
