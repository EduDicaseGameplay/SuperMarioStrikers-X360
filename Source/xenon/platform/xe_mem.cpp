// Memória do jogo (STR-30: falta de memória na 2ª partida da Copa, console 0.0.12).
// - xe_mem_tick (VIWaitForRetrace, thread do jogo): a cada ~10 s, "[mem]" com o livre e o maior bloco dos dois heaps do
//   jogo (StandardAllocator e VirtualAllocator, nlMemory.cpp), lidos na própria thread do jogo (o alocador não tem trava).
// - xe_mem_oom (MemoryAllocator::Allocate, patch 61): falta de memória com o pedido, o heap, o livre, o maior bloco e quem
//   pediu, antes da parada do jogo (nlBreak), uma vez.
// - STR_MEM_TRACK=1: cada alocação viva com tamanho e chamador (g_xeAllocCaller, gravado por operator new, nlMalloc e
//   nlVirtualAlloc); a cada 60 s e na falta de memória, os chamadores que mais seguram memória (Tools/addr2sym.py).
#include <xtl.h>
#include <string.h>
#include <stdlib.h>
#include "xe_platform.h"

extern "C" {
void xe_game_mem_stats(unsigned out[4]);  // nlMemory.cpp (patch 55): padrão livre/maior, virtual livre/maior
char* getenv(const char* name);
int g_xeMemTrack = 0;
unsigned g_xeAllocCaller = 0;

// STR-30: > 0 enquanto o núcleo GX trabalha nesta thread (XeHostHeapScope, sms_gx gx_internal.h). O operator new do
// jogo (nlMemory.cpp) usa então o heap do sistema, e o nlFree devolve cada bloco ao heap de onde veio, pelo endereço.
__declspec(thread) int g_xeHostHeap = 0;
void* xe_host_malloc(unsigned size) { return malloc(size ? size : 1); }
void xe_host_free(void* p) { free(p); }
}

namespace
{
struct Live
{
    unsigned p, size, caller, heap;
};
const unsigned kBits = 18, kCap = 1u << kBits, kMask = kCap - 1;
Live* s_live = NULL;
unsigned s_count = 0, s_bytes[2] = {0, 0}, s_full = 0;
unsigned s_ticks = 0;
bool s_oomLogged = false;

inline unsigned home(unsigned p) { return ((p >> 3) * 2654435761u) >> (32 - kBits); }

void dump_holders(const char* why, int lines)
{
    if (!s_live)
        return;
    struct Agg
    {
        unsigned caller, heap, bytes, count;
    };
    static Agg agg[8192];
    memset(agg, 0, sizeof(agg));
    for (unsigned i = 0; i < kCap; i++)
    {
        const Live& e = s_live[i];
        if (!e.p)
            continue;
        unsigned h = ((e.caller * 2654435761u) ^ (e.heap * 977u)) & 8191u, n = 0;
        while (agg[h].count && (agg[h].caller != e.caller || agg[h].heap != e.heap) && n < 8192)
        {
            h = (h + 1) & 8191u;
            n++;
        }
        if (n >= 8192)
            continue;
        agg[h].caller = e.caller;
        agg[h].heap = e.heap;
        agg[h].bytes += e.size;
        agg[h].count++;
    }
    xe_log("[mem] %s: %u blocos vivos, padrao %u KB, virtual %u KB%s", why, s_count, s_bytes[0] >> 10, s_bytes[1] >> 10,
           s_full ? " (tabela cheia: parcial)" : "");
    for (int k = 0; k < lines; k++)
    {
        int best = -1;
        for (int i = 0; i < 8192; i++)
            if (agg[i].count && (best < 0 || agg[i].bytes > agg[best].bytes))
                best = i;
        if (best < 0)
            break;
        xe_log("[mem]   segura %7u KB em %5u blocos: chamador %08X (%s)", agg[best].bytes >> 10, agg[best].count,
               agg[best].caller, agg[best].heap ? "virtual" : "padrao");
        agg[best].count = 0;
    }
}
}  // namespace

extern "C" {

void xe_mem_init(void)
{
    const char* e = getenv("STR_MEM_TRACK");
    if (!e || e[0] != '1')
        return;
    s_live = (Live*)VirtualAlloc(NULL, kCap * sizeof(Live), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (s_live)
    {
        memset(s_live, 0, kCap * sizeof(Live));
        g_xeMemTrack = 1;
        xe_log("[mem] STR_MEM_TRACK: registro das alocacoes vivas ligado (%u entradas)", kCap);
    }
}

void xe_mem_note_alloc(int heap, void* ptr, unsigned long size)
{
    if (!s_live || !ptr)
        return;
    const unsigned p = (unsigned)ptr;
    unsigned i = home(p), n = 0;
    while (s_live[i].p && s_live[i].p != p && n < kCap)
    {
        i = (i + 1) & kMask;
        n++;
    }
    if (n >= kCap || s_count >= kCap - 1024)
    {
        s_full++;
        return;
    }
    if (s_live[i].p == p)
        s_bytes[s_live[i].heap] -= s_live[i].size;
    else
        s_count++;
    s_live[i].p = p;
    s_live[i].size = (unsigned)size;
    s_live[i].caller = g_xeAllocCaller;
    s_live[i].heap = heap ? 1 : 0;
    s_bytes[s_live[i].heap] += (unsigned)size;
}

void xe_mem_note_free(int heap, void* ptr)
{
    (void)heap;
    if (!s_live || !ptr)
        return;
    const unsigned p = (unsigned)ptr;
    unsigned i = home(p), n = 0;
    while (s_live[i].p != p)
    {
        if (!s_live[i].p || ++n >= kCap)
            return;
        i = (i + 1) & kMask;
    }
    s_bytes[s_live[i].heap] -= s_live[i].size;
    s_count--;
    s_live[i].p = 0;
    // remoção com deslocamento para trás (sondagem linear sem lápides)
    unsigned j = i;
    for (;;)
    {
        j = (j + 1) & kMask;
        if (!s_live[j].p)
            break;
        const unsigned k = home(s_live[j].p);
        const bool between = (i <= j) ? (i < k && k <= j) : (i < k || k <= j);
        if (!between)
        {
            s_live[i] = s_live[j];
            s_live[j].p = 0;
            i = j;
        }
    }
}

void xe_mem_oom(int heap, unsigned long size, unsigned alignment, int fromEnd, unsigned freeBytes, unsigned largest)
{
    if (s_oomLogged)
        return;
    s_oomLogged = true;
    xe_log("[mem] FALTA DE MEMORIA no heap %s: pedido %u bytes (alinhamento %u%s), livre %u KB, maior bloco %u KB, "
           "chamador %08X",
           heap ? "virtual" : "padrao", (unsigned)size, alignment, fromEnd ? ", do fim" : "", freeBytes >> 10,
           largest >> 10, g_xeAllocCaller);
    dump_holders("na falta de memoria", 30);
    xe_log_flush();
}

void xe_mem_tick(void)
{
    if (++s_ticks % 600 != 0)
        return;
    unsigned s[4];
    xe_game_mem_stats(s);
    xe_log("[mem] padrao: livre %u KB, maior bloco %u KB; virtual: livre %u KB, maior bloco %u KB", s[0] >> 10,
           s[1] >> 10, s[2] >> 10, s[3] >> 10);
    if (s_live && s_ticks % 3600 == 0)
        dump_holders("a cada 60 s", 12);
}

}  // extern "C"
