// Lado XDK do DVD: uma thread de leitura (núcleo 2) com fila de pedidos e cache de handles. Ao terminar um pedido,
// entrega o resultado na thread do jogo pela fila de interrupções (xe_irq_post), como o fim de DMA do disco no
// GameCube. Leituras que terminam "na hora" já quebraram a troca de heap de outro jogo (LuigisMansion-X360): aqui
// o fim sempre chega depois, pela fila.
#include <xtl.h>
#include <string.h>
#include "xe_platform.h"

namespace
{
struct Req
{
    char path[160];
    void* dst;
    unsigned offset;
    unsigned length;
    void (*done)(void* ctx, int result);
    void* ctx;
};

const int kQueue = 64;
Req s_q[kQueue];
int s_qHead = 0, s_qCount = 0;
CRITICAL_SECTION s_lock;
HANDLE s_wake = NULL;
volatile LONG s_inFlight = 0;
volatile LONG s_reads = 0;  // leituras feitas (pulso de diagnóstico)

struct Open
{
    char path[160];
    HANDLE h;
    unsigned lastUse;
};
Open s_open[16];
unsigned s_useClock = 0;

HANDLE handle_for(const char* path)
{
    int lru = 0;
    for (int i = 0; i < 16; i++)
    {
        if (s_open[i].h && !strcmp(s_open[i].path, path))
        {
            s_open[i].lastUse = ++s_useClock;
            return s_open[i].h;
        }
        if (s_open[i].lastUse < s_open[lru].lastUse)
            lru = i;
    }
    if (s_open[lru].h)
        CloseHandle(s_open[lru].h);
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        s_open[lru].h = NULL;
        return NULL;
    }
    strncpy(s_open[lru].path, path, sizeof(s_open[lru].path) - 1);
    s_open[lru].h = h;
    s_open[lru].lastUse = ++s_useClock;
    return h;
}

struct Done
{
    void (*done)(void* ctx, int result);
    void* ctx;
    int result;
};
Done s_doneSlots[kQueue];
int s_doneNext = 0;

// Na thread do jogo. O pedido só sai da contagem aqui, depois de entregue: assim nunca há mais de kQueue pedidos
// entre o pedido e a entrega, e o anel de conclusões (kQueue posições) não é reaproveitado antes da hora.
void deliver(void* p)
{
    Done* d = (Done*)p;
    void (*fn)(void*, int) = d->done;
    void* ctx = d->ctx;
    int result = d->result;
    InterlockedDecrement(&s_inFlight);
    fn(ctx, result);
}

DWORD WINAPI dvd_thread(LPVOID)
{
    for (;;)
    {
        WaitForSingleObject(s_wake, INFINITE);
        for (;;)
        {
            Req r;
            EnterCriticalSection(&s_lock);
            if (!s_qCount)
            {
                LeaveCriticalSection(&s_lock);
                break;
            }
            r = s_q[s_qHead];
            s_qHead = (s_qHead + 1) % kQueue;
            s_qCount--;
            LeaveCriticalSection(&s_lock);

            int result = (int)r.length;
            HANDLE h = handle_for(r.path);
            if (!h)
            {
                xe_log("[dvd] nao abriu %s", r.path);
                result = -1;
            }
            else
            {
                LARGE_INTEGER pos;
                pos.QuadPart = r.offset;
                DWORD got = 0;
                if (!SetFilePointerEx(h, pos, NULL, FILE_BEGIN) || !ReadFile(h, r.dst, r.length, &got, NULL))
                {
                    xe_log("[dvd] erro de leitura %s @%u +%u", r.path, r.offset, r.length);
                    result = -1;
                }
                else if (got < r.length)
                {
                    // O GameCube lê setores inteiros: depois do fim do arquivo vêm bytes do disco. Aqui, zeros.
                    memset((char*)r.dst + got, 0, r.length - got);
                }
            }
            InterlockedIncrement(&s_reads);
            Done* d = &s_doneSlots[s_doneNext];
            s_doneNext = (s_doneNext + 1) % kQueue;
            d->done = r.done;
            d->ctx = r.ctx;
            d->result = result;
            xe_irq_post(deliver, d);
        }
    }
}
}  // namespace

CRITICAL_SECTION s_trLock;  // arquivos abertos (fim do arquivo)

extern "C" void xe_dvd_host_init(void)
{
    InitializeCriticalSection(&s_lock);
    InitializeCriticalSection(&s_trLock);
    s_wake = CreateEvent(NULL, FALSE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 64 * 1024, dvd_thread, NULL, CREATE_SUSPENDED, NULL);
    XSetThreadProcessor(t, 4);
    ResumeThread(t);
}

extern "C" int xe_dvd_host_read(const char* path, void* dst, unsigned offset, unsigned length,
                                void (*done)(void* ctx, int result), void* ctx)
{
    EnterCriticalSection(&s_lock);
    if (s_qCount >= kQueue || s_inFlight >= kQueue)
    {
        LeaveCriticalSection(&s_lock);
        return 0;
    }
    Req& r = s_q[(s_qHead + s_qCount) % kQueue];
    strncpy(r.path, path, sizeof(r.path) - 1);
    r.path[sizeof(r.path) - 1] = 0;
    r.dst = dst;
    r.offset = offset;
    r.length = length;
    r.done = done;
    r.ctx = ctx;
    s_qCount++;
    InterlockedIncrement(&s_inFlight);
    LeaveCriticalSection(&s_lock);
    SetEvent(s_wake);
    return 1;
}

extern "C" int xe_dvd_host_busy(void) { return s_inFlight != 0; }
extern "C" unsigned xe_dvd_reads(void) { return (unsigned)s_reads; }

// Leitura síncrona de um arquivo inteiro do sistema (sys\boot.bin, sys\fst.bin), na partida.
extern "C" void* xe_dvd_host_load(const char* path, unsigned* size)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    DWORD n = GetFileSize(h, NULL), got = 0;
    void* p = malloc(n ? n : 1);
    if (!ReadFile(h, p, n, &got, NULL) || got != n)
    {
        free(p);
        p = NULL;
    }
    CloseHandle(h);
    if (size)
        *size = n;
    return p;
}

// ------------------------------------------------------------------ arquivos abertos (pulso, STR-28)
// DVDFastOpen sem DVDClose (xe_dvd.cpp). O jogo tem 32 DolphinFile; cheio, um arquivo novo não abre (no original o
// jogo girava para sempre: era o congelamento do fim da partida, streams de áudio que nunca fechavam). O pulso mostra
// a conta e o pico; a cada novo pico a partir de 28 e com os quadros parados, a lista do que está aberto.
namespace
{
const int kTrack = 64;
const void* s_trFi[kTrack];
const char* s_trName[kTrack];
int s_trCount = 0, s_trPeak = 0, s_trWarnAt = 28;
}

extern "C" void xe_dvd_dump_open(void)
{
    const char* names[kTrack];
    int n = 0;
    EnterCriticalSection(&s_trLock);
    for (int i = 0; i < kTrack; i++)
        if (s_trFi[i])
            names[n++] = s_trName[i] ? s_trName[i] : "?";
    LeaveCriticalSection(&s_trLock);
    xe_log("[dvd] %d arquivos do jogo abertos agora:", n);
    for (int i = 0; i < n; i++)
        xe_log("[dvd]   aberto: %s", names[i]);
}

extern "C" void xe_dvd_note_open(const void* fi, const char* name)
{
    EnterCriticalSection(&s_trLock);
    int slot = -1, freeSlot = -1;
    for (int i = 0; i < kTrack && slot < 0; i++)
    {
        if (s_trFi[i] == fi)
            slot = i;  // o mesmo DVDFileInfo aberto de novo sem fechar: só troca o nome
        else if (freeSlot < 0 && !s_trFi[i])
            freeSlot = i;
    }
    if (slot < 0 && freeSlot >= 0)
    {
        slot = freeSlot;
        s_trFi[slot] = fi;
        if (++s_trCount > s_trPeak)
            s_trPeak = s_trCount;
    }
    if (slot >= 0)
        s_trName[slot] = name;
    const int count = s_trCount;
    const bool warn = count >= s_trWarnAt;
    if (warn)
        s_trWarnAt = count + 1;
    LeaveCriticalSection(&s_trLock);
    if (warn)
    {
        xe_log("[dvd] AVISO: %d arquivos do jogo abertos (o jogo tem 32); o ultimo: %s", count, name ? name : "?");
        xe_dvd_dump_open();
    }
}

extern "C" void xe_dvd_note_close(const void* fi)
{
    EnterCriticalSection(&s_trLock);
    for (int i = 0; i < kTrack; i++)
        if (s_trFi[i] == fi)
        {
            s_trFi[i] = NULL;
            s_trName[i] = NULL;
            s_trCount--;
            break;
        }
    LeaveCriticalSection(&s_trLock);
}

extern "C" int xe_dvd_open_count(int* peak)
{
    EnterCriticalSection(&s_trLock);
    const int n = s_trCount;
    if (peak)
        *peak = s_trPeak;
    LeaveCriticalSection(&s_trLock);
    return n;
}
