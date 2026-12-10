// DVD da Nintendo (Dolphin SDK) sobre o disco extraído (game:\sys, game:\files). Só o que o jogo usa.
// Número de entrada = índice no FST do próprio disco (game:\sys\fst.bin), como no GameCube; nomes com mais de 42
// caracteres (limite do FATX) usam o nome curto de Tools/gc_iso.py (fatx_name).
#include <dolphin/os.h>
#include <dolphin/dvd.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <excpt.h>
#include "xe_platform.h"

extern "C" {
void xe_dvd_host_init(void);
int xe_dvd_host_read(const char* path, void* dst, unsigned offset, unsigned length,
                     void (*done)(void* ctx, int result), void* ctx);
int xe_dvd_host_busy(void);
void* xe_dvd_host_load(const char* path, unsigned* size);
void xe_dvd_note_open(const void* fi, const char* name);  // xe_dvd_host.cpp: arquivos abertos (pulso, STR-28)
void xe_dvd_note_close(const void* fi);
extern void (*xe_gx_memory_hint)(void* p, u32 n);
}

namespace
{
const char* kRoot = "game:\\files\\";

struct Entry
{
    bool dir;
    u32 size;
    const char* name;  // dentro da tabela de nomes do FST
    u32 parent;        // índice do diretório pai (diretórios) ou do diretório que contém (arquivos)
    char* hostPath;    // caminho no console (arquivos)
    char* gcPath;      // caminho no disco, minúsculo, sem '/' inicial (para DVDConvertPathToEntrynum)
};

Entry* s_entries = NULL;
u32 s_count = 0;
DVDDiskID s_diskId;
bool s_ready = false;

u32 rd32(const u8* p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

u32 crc32(const char* s)
{
    u32 c = 0xFFFFFFFFu;
    for (; *s; s++)
    {
        c ^= (u8)*s;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// Mesmo nome curto que Tools/gc_iso.py grava na extração (fatx_name).
void fatx_name(const char* name, char* out, size_t cap)
{
    size_t n = strlen(name);
    if (n <= 42)
    {
        strncpy(out, name, cap - 1);
        out[cap - 1] = 0;
        return;
    }
    char head[34];
    memcpy(head, name, 33);
    head[33] = 0;
    _snprintf(out, cap - 1, "%s~%08X", head, crc32(name));
    out[cap - 1] = 0;
}

void build_paths(u32 i, char* host, size_t hostCap, char* gc, size_t gcCap)
{
    // sobe pelos pais até a raiz (0)
    u32 chain[32];
    int depth = 0;
    for (u32 e = i; e != 0 && depth < 32; e = s_entries[e].parent)
        chain[depth++] = e;
    size_t h = 0, g = 0;
    h += _snprintf(host + h, hostCap - h, "%s", kRoot);
    for (int d = depth - 1; d >= 0; d--)
    {
        char shortName[64];
        fatx_name(s_entries[chain[d]].name, shortName, sizeof(shortName));
        h += _snprintf(host + h, hostCap - h, d ? "%s\\" : "%s", shortName);
        g += _snprintf(gc + g, gcCap - g, d ? "%s/" : "%s", s_entries[chain[d]].name);
    }
    for (char* p = gc; *p; p++)
        *p = (char)tolower((unsigned char)*p);
}

void load_fst(void)
{
    unsigned bootSize = 0, fstSize = 0;
    u8* boot = (u8*)xe_dvd_host_load("game:\\sys\\boot.bin", &bootSize);
    if (!boot || bootSize < sizeof(DVDDiskID))
        xe_fatal("faltou game:\\sys\\boot.bin (extraia o disco com Tools/gc_iso.py)");
    memcpy(&s_diskId, boot, sizeof(DVDDiskID));
    free(boot);
    u8* fst = (u8*)xe_dvd_host_load("game:\\sys\\fst.bin", &fstSize);
    if (!fst || fstSize < 12)
        xe_fatal("faltou game:\\sys\\fst.bin");
    s_count = rd32(fst + 8);
    const char* names = (const char*)fst + 12 * s_count;
    s_entries = (Entry*)calloc(s_count, sizeof(Entry));
    // diretório de cada entrada: percorre com a pilha de "fim de diretório"
    u32 stackEnd[32], stackDir[32];
    int sp = 0;
    stackEnd[0] = s_count;
    stackDir[0] = 0;
    s_entries[0].dir = true;
    for (u32 i = 1; i < s_count; i++)
    {
        while (sp > 0 && i >= stackEnd[sp])
            sp--;
        const u8* e = fst + 12 * i;
        Entry& en = s_entries[i];
        en.dir = e[0] != 0;
        en.name = names + (rd32(e) & 0x00FFFFFFu);
        en.parent = stackDir[sp];
        if (en.dir)
        {
            if (sp < 31)
            {
                sp++;
                stackEnd[sp] = rd32(e + 8);
                stackDir[sp] = i;
            }
        }
        else
            en.size = rd32(e + 8);
    }
    for (u32 i = 1; i < s_count; i++)
    {
        char host[256], gc[256];
        build_paths(i, host, sizeof(host), gc, sizeof(gc));
        s_entries[i].gcPath = _strdup(gc);
        if (!s_entries[i].dir)
            s_entries[i].hostPath = _strdup(host);
    }
    // a tabela de nomes (fst) fica viva: os nomes apontam para ela
    xe_log("[dvd] disco %.4s%.2s versao %u, %u entradas no FST", s_diskId.gameName, s_diskId.company,
           s_diskId.gameVersion, s_count);
}

struct Pending
{
    DVDFileInfo* fi;
};

void read_done(void* ctx, int result)
{
    DVDFileInfo* fi = (DVDFileInfo*)ctx;
    DVDCommandBlock* cb = &fi->cb;
    if (result < 0)
    {
        cb->state = DVD_STATE_FATAL_ERROR;
        cb->transferredSize = 0;
    }
    else
    {
        cb->state = DVD_STATE_END;
        cb->transferredSize = cb->length;
        if (xe_gx_memory_hint)
            xe_gx_memory_hint(cb->addr, cb->length);
    }
    if (fi->callback)
        fi->callback(result < 0 ? DVD_RESULT_FATAL_ERROR : (s32)cb->length, fi);
}
}  // namespace

extern "C" {

void DVDInit(void)
{
    if (s_ready)
        return;
    xe_dvd_host_init();
    load_fst();
    s_ready = true;
}

DVDDiskID* DVDGetCurrentDiskID(void)
{
    DVDInit();
    return &s_diskId;
}

// Últimos caminhos pedidos (diagnóstico): o pulso os despeja quando os quadros param (xe_sys.cpp, STR-28).
static char s_recent[8][64];
static unsigned s_recentNext = 0;

void xe_dvd_dump_recent(void)
{
    for (unsigned k = 0; k < 8; k++)
    {
        const unsigned i = (s_recentNext + k) & 7;
        if (s_recent[i][0])
            xe_log("[dvd] pedido recente: %s", s_recent[i]);
    }
}

s32 DVDConvertPathToEntrynum(const char* pathPtr)
{
    XE_API(9, "DVDConvertPathToEntrynum");
    DVDInit();
    char want[256];
    size_t n = 0;
    // O caminho vem do jogo; um ponteiro inválido travava a thread em silêncio (Xenia) ou derrubava o console. Com
    // SEH, vira "arquivo não encontrado" e uma linha no log.
    __try
    {
        const char* p = pathPtr;
        while (*p == '/')
            p++;
        for (; *p && n < sizeof(want) - 1; p++)
            want[n++] = (*p == '\\') ? '/' : (char)tolower((unsigned char)*p);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        xe_log("[dvd] caminho invalido em %08X (lido %u caracteres): arquivo nao encontrado", (unsigned)pathPtr,
               (unsigned)n);
        return -1;
    }
    want[n] = 0;
    {
        char* slot = s_recent[s_recentNext++ & 7];
        strncpy(slot, want, 63);
        slot[63] = 0;
    }
    for (u32 i = 1; i < s_count; i++)
        if (s_entries[i].gcPath && !strcmp(s_entries[i].gcPath, want))
            return (s32)i;
    return -1;
}

BOOL DVDFastOpen(s32 entrynum, DVDFileInfo* fileInfo)
{
    DVDInit();
    if (entrynum <= 0 || (u32)entrynum >= s_count || s_entries[entrynum].dir)
        return FALSE;
    memset(fileInfo, 0, sizeof(*fileInfo));
    fileInfo->startAddr = (u32)entrynum;  // no port, a "posição no disco" é o número da entrada
    fileInfo->length = s_entries[entrynum].size;
    fileInfo->cb.state = DVD_STATE_END;
    xe_dvd_note_open(fileInfo, s_entries[entrynum].gcPath);
    return TRUE;
}

BOOL DVDClose(DVDFileInfo* fileInfo)
{
    xe_dvd_note_close(fileInfo);
    return TRUE;
}

static void lock_note_read(const DVDCommandBlock* cb);  // abaixo (ONLINE)

BOOL DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset, DVDCallback callback, s32 prio)
{
    (void)prio;
    XE_API(8, "DVDReadAsyncPrio");
    const u32 e = fileInfo->startAddr;
    if (e == 0 || e >= s_count || !s_entries[e].hostPath)
        return FALSE;
    DVDCommandBlock* cb = &fileInfo->cb;
    cb->state = DVD_STATE_BUSY;
    cb->addr = addr;
    cb->offset = (u32)offset;
    cb->length = (u32)length;
    cb->transferredSize = 0;
    fileInfo->callback = callback;
    lock_note_read(cb);
    if (!xe_dvd_host_read(s_entries[e].hostPath, addr, (u32)offset, (u32)length, read_done, fileInfo))
    {
        xe_log("[dvd] fila cheia; leitura de %s adiada", s_entries[e].gcPath);
        cb->state = DVD_STATE_WAITING;
        // espera vaga entregando as conclusões, como o disco do GameCube atenderia a fila
        while (!xe_dvd_host_read(s_entries[e].hostPath, addr, (u32)offset, (u32)length, read_done, fileInfo))
        {
            xe_irq_run();
            xe_sys_sleep_ms(1);
        }
        cb->state = DVD_STATE_BUSY;
    }
    return TRUE;
}

// ONLINE (lockstep): cada console lê do seu disco no seu ritmo, então "pronto" não pode depender do relógio. O jogo
// lê sem callback e pergunta o estado (nlFileGC, uma vez por quadro, ou em laço numa carga síncrona). Regra igual em
// todos os consoles:
//  - uma leitura pedida no quadro F aparece pronta a partir do quadro F + kLockFrames; se até lá ela não terminou, o
//    começo daquele quadro espera por ela (xe_dvd_lock_frame);
//  - a mesma leitura perguntada de novo no mesmo quadro é um laço de espera: aí a pergunta espera o fim ali mesmo.
// Histórico: a 1a versão (2026-12-09) esperava sempre na pergunta; sincronizou, mas travava o jogo 100 a 250 ms nas
// leituras grandes durante a partida, e o som em fluxo (torcida, narração) chiava.
int xe_lockstep(void);
unsigned xe_lock_frame(void);
int xe_on_game_thread(void);
int xe_cpu_enabled(void);
void xe_sys_yield(void);
static const unsigned kLockFrames = 2;
struct LockRead
{
    const DVDCommandBlock* cb;
    unsigned frame;      // quadro do pedido
    unsigned pollFrame;  // quadro da última pergunta
};
static LockRead s_lockReads[64];

static LockRead* lock_find(const DVDCommandBlock* cb)
{
    for (int i = 0; i < 64; i++)
        if (s_lockReads[i].cb == cb)
            return &s_lockReads[i];
    return 0;
}

static void lock_note_read(const DVDCommandBlock* cb)
{
    if (!xe_lockstep() || !xe_on_game_thread())  // o quadro só é certo na thread do jogo
        return;
    LockRead* r = lock_find(cb);
    for (int i = 0; !r && i < 64; i++)
        if (!s_lockReads[i].cb)
            r = &s_lockReads[i];
    if (!r)
        return;  // tabela cheia: essa leitura fica com a regra antiga (espera na pergunta)
    r->cb = cb;
    r->frame = xe_lock_frame();
    r->pollFrame = 0xFFFFFFFFu;
}

static bool busy(const DVDCommandBlock* cb) { return cb->state == DVD_STATE_BUSY || cb->state == DVD_STATE_WAITING; }

static void wait_done(const DVDCommandBlock* cb)
{
    if (!xe_cpu_enabled())  // com as interrupções desligadas a conclusão não chegaria
    {
        static int logged = 0;
        if (!logged++)
            xe_log("[dvd] lockstep: espera com as interrupcoes desligadas; sem espera");
        return;
    }
    while (busy(cb))
    {
        xe_irq_run();
        xe_sys_yield();
    }
}

// Começo do quadro F (xe_vi.cpp, xe_lock_frame_begin): toda leitura que tem de aparecer pronta neste quadro termina aqui.
void xe_dvd_lock_frame(unsigned frame)
{
    for (int i = 0; i < 64; i++)
    {
        LockRead& r = s_lockReads[i];
        if (r.cb && frame >= r.frame + kLockFrames)
        {
            wait_done(r.cb);
            r.cb = 0;  // já visível: a resposta é a de verdade (pronto)
        }
    }
}

s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block)
{
    XE_API(6, "DVDGetCommandBlockStatus");
    xe_irq_run();  // laços de espera do jogo: o fim da leitura chega aqui
    if (xe_lockstep() && xe_on_game_thread())
    {
        LockRead* r = lock_find(block);
        if (r)
        {
            const unsigned f = xe_lock_frame();
            if (r->pollFrame == f || f >= r->frame + kLockFrames)
            {
                wait_done(block);  // laço de espera no mesmo quadro (ou já na hora): o fim, aqui
                r->cb = 0;
                return block->state;
            }
            r->pollFrame = f;
            return DVD_STATE_BUSY;  // ainda não, mesmo que já tenha terminado
        }
        if (busy(block))
            wait_done(block);  // sem registro (tabela cheia): espera na pergunta
    }
    return block->state;
}

s32 DVDGetDriveStatus(void)
{
    XE_API(7, "DVDGetDriveStatus");
    xe_irq_run();
    if (xe_lockstep() && xe_on_game_thread())
    {
        for (int i = 0; i < 64; i++)
            if (s_lockReads[i].cb)
                return DVD_STATE_BUSY;  // alguma leitura ainda não visível: ocupado, igual em todos
        return DVD_STATE_END;
    }
    return xe_dvd_host_busy() ? DVD_STATE_BUSY : DVD_STATE_END;
}

}  // extern "C"
