// Log assíncrono do port: game:\strikers.log, primeira linha = versão (como o lm360.log do LuigisMansion-X360).
// Gravar na hora trava o jogo (lição do BRE v27 e do LM360 0.3.5): as linhas vão para um buffer circular e uma
// thread de baixa prioridade, no núcleo 2, grava no arquivo. Se o buffer encher, a linha é descartada e contada.
#include <xtl.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "xe_platform.h"

namespace
{
const unsigned kRing = 1u << 18;  // 256 KiB
char s_ring[kRing];
volatile LONG s_head = 0;  // escrita (jogo)
volatile LONG s_tail = 0;  // leitura (thread do log)
volatile LONG s_dropped = 0;
CRITICAL_SECTION s_put;
HANDLE s_event = NULL;
HANDLE s_thread = NULL;
FILE* s_file = NULL;
bool s_ready = false;

DWORD WINAPI log_thread(LPVOID)
{
    for (;;)
    {
        WaitForSingleObject(s_event, 200);
        LONG head = s_head, tail = s_tail;
        if (head == tail || !s_file)
            continue;
        while (tail != head)
        {
            unsigned a = (unsigned)tail % kRing;
            unsigned n = (unsigned)(head - tail);
            if (a + n > kRing)
                n = kRing - a;
            fwrite(s_ring + a, 1, n, s_file);
            tail += (LONG)n;
        }
        InterlockedExchange(&s_tail, tail);
        LONG dropped = InterlockedExchange(&s_dropped, 0);
        if (dropped)
            fprintf(s_file, "[log] %ld linhas descartadas (buffer cheio)\n", dropped);
        fflush(s_file);
    }
}

void put(const char* text, unsigned n)
{
    if (!s_ready)
        return;
    EnterCriticalSection(&s_put);
    LONG head = s_head;
    if ((unsigned)(head - s_tail) + n > kRing)
        InterlockedIncrement(&s_dropped);
    else
    {
        for (unsigned i = 0; i < n; i++)
            s_ring[(unsigned)(head + (LONG)i) % kRing] = text[i];
        InterlockedExchange(&s_head, head + (LONG)n);
    }
    LeaveCriticalSection(&s_put);
    SetEvent(s_event);
}
}  // namespace

extern "C" void xe_log_init(const char* path)
{
    if (s_ready)
        return;
    InitializeCriticalSection(&s_put);
    s_file = fopen(path, "w");
    s_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    s_ready = true;
    s_thread = CreateThread(NULL, 64 * 1024, log_thread, NULL, CREATE_SUSPENDED, NULL);
    if (s_thread)
    {
        XSetThreadProcessor(s_thread, 4);  // núcleo 2: longe do jogo (núcleo 0) e do render (núcleo 1)
        SetThreadPriority(s_thread, THREAD_PRIORITY_BELOW_NORMAL);
        ResumeThread(s_thread);
    }
    xe_log("Super Mario Strikers X360 %s", STR_VERSION);
}

extern "C" void xe_vlog(const char* fmt, va_list ap)
{
    char line[1024];
    int n = _vsnprintf(line, sizeof(line) - 2, fmt, ap);
    if (n < 0 || n > (int)sizeof(line) - 2)
        n = (int)sizeof(line) - 2;
    if (n == 0 || line[n - 1] != '\n')
        line[n++] = '\n';
    put(line, (unsigned)n);
}

extern "C" void xe_log(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xe_vlog(fmt, ap);
    va_end(ap);
}

// Esvazia o buffer na hora (fim do programa, erro fatal).
extern "C" void xe_log_flush(void)
{
    if (!s_ready || !s_file)
        return;
    EnterCriticalSection(&s_put);
    LONG head = s_head, tail = s_tail;
    while (tail != head)
    {
        fputc(s_ring[(unsigned)tail % kRing], s_file);
        tail++;
    }
    InterlockedExchange(&s_tail, tail);
    fflush(s_file);
    LeaveCriticalSection(&s_put);
}

// Erro fatal do port: registra, esvazia o log e para (no kit de desenvolvimento, para no depurador).
extern "C" void xe_fatal(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char msg[512];
    _vsnprintf(msg, sizeof(msg) - 1, fmt, ap);
    msg[sizeof(msg) - 1] = 0;
    va_end(ap);
    xe_log("[fatal] %s", msg);
    xe_log_flush();
    OutputDebugStringA(msg);
    DebugBreak();
    for (;;)
        Sleep(1000);
}

// Código morto do jogo original chamado de verdade (Tools/link_fixups.py, entradas `stub`).
extern "C" void xe_link_stub_hit(const char* name)
{
    xe_fatal("chamado um simbolo que nao existe no jogo original (stub de link): %s", name);
}
