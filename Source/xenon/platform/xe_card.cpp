// Cartão de memória da Nintendo (Dolphin SDK): o slot A é uma pasta de arquivos .gci do Dolphin ao lado do XEX
// (game:\saves\card_a); o slot B está vazio. Desenho do hle_card.cpp do LuigisMansion-X360 (resultados, conclusão
// assíncrona por interrupção, números de arquivo, deslocamentos de ícone/banner como o __CARDUpdateIconOffsets do
// SDK), aqui com as estruturas nativas do card.h. Um save do Dolphin ou do port de PC pode ser copiado para a pasta.
// GCI: um DEntry de 0x40 bytes e os blocos de 8 KiB do arquivo. DEntry: gameName[4] @0, company[2] @4, 0xFF @6,
// bannerFormat @7, fileName[32] @8, time @28, iconAddr @2C, iconFormat u16 @30, iconSpeed u16 @32, permission @34,
// copyTimes @35, startBlock u16 @36, length (blocos) u16 @38, 0xFFFF @3A, commentAddr @3C. Tudo big-endian, que é
// também a ordem do Xenon: os campos são lidos com memcpy.
#include <dolphin/os.h>
#include <dolphin/dvd.h>
#include <dolphin/card.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "xe_platform.h"

extern "C" int xe_net_active(void);  // xe_net.cpp (ONLINE)

extern "C" {
void xe_sys_mkdir(const char* path);
int xe_sys_delete(const char* path);
void xe_sys_list(const char* pattern, void (*fn)(const char* name, void* ctx), void* ctx);
extern void (*xe_gx_memory_hint)(void* p, u32 n);
}

namespace
{
const u32 kSector = 0x2000;
const u32 kUserBlocks = (16u * 1024 * 1024 / 8) / kSector - 5;  // cartão de 251 blocos (16 Mbit)
const int kMaxFiles = 127;
const char* kDir = "game:\\saves\\card_a";

struct File
{
    bool used;
    u8 d[0x40];
    u8* data;
    char path[64];
};
File s_files[kMaxFiles];
bool s_mounted = false, s_loaded = false;

u32 g32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }
u16 g16(const u8* p) { u16 v; memcpy(&v, p, 2); return v; }
void s32_(u8* p, u32 v) { memcpy(p, &v, 4); }
void s16_(u8* p, u16 v) { memcpy(p, &v, 2); }
u32 blocks_of(const File& f) { return g16(f.d + 0x38); }

u32 card_time(void) { return (u32)xe_sys_seconds_since_2000(); }

void make_path(const u8* d, char* out, int size)
{
    char name[33];
    memcpy(name, d + 8, 32);
    name[32] = 0;
    int n = (int)strlen(name);
    if (n > 30)
        n = 30;  // FATX: 42 caracteres no máximo para "01-G4QE-" + nome + ".gci"
    for (int i = 0; i < n; i++)
        if (name[i] < 32 || strchr("\\/:*?\"<>|+,;=[]", name[i]))
            name[i] = '_';
    name[n] = 0;
    _snprintf(out, size - 1, "%s\\%.2s-%.4s-%s.gci", kDir, (const char*)d + 4, (const char*)d, name);
    out[size - 1] = 0;
}

bool save(File& f)
{
    if (!f.path[0])
        make_path(f.d, f.path, sizeof(f.path));
    FILE* h = fopen(f.path, "wb");
    if (!h)
    {
        xe_log("[card] nao gravou %s", f.path);
        return false;
    }
    const u32 n = blocks_of(f) * kSector;
    const bool ok = fwrite(f.d, 1, 0x40, h) == 0x40 && fwrite(f.data, 1, n, h) == n;
    fclose(h);
    if (!ok)
        xe_log("[card] gravacao incompleta %s", f.path);
    return ok;
}

struct LoadCtx
{
    int n;
};

void load_one(const char* fileName, void* p)
{
    LoadCtx* c = (LoadCtx*)p;
    if (c->n >= kMaxFiles)
        return;
    File& f = s_files[c->n];
    _snprintf(f.path, sizeof(f.path) - 1, "%s\\%s", kDir, fileName);
    f.path[sizeof(f.path) - 1] = 0;
    FILE* fp = fopen(f.path, "rb");
    if (!fp)
        return;
    bool ok = fread(f.d, 1, 0x40, fp) == 0x40;
    const u32 blocks = ok ? blocks_of(f) : 0;
    ok = ok && blocks > 0 && blocks <= kUserBlocks;
    if (ok)
    {
        f.data = (u8*)malloc(blocks * kSector);
        ok = f.data && fread(f.data, 1, blocks * kSector, fp) == blocks * kSector;
    }
    fclose(fp);
    if (!ok)
    {
        free(f.data);
        memset(&f, 0, sizeof(f));
        xe_log("[card] ignorado %s (nao e um save GCI)", fileName);
        return;
    }
    f.used = true;
    xe_log("[card] slot A arquivo %d: %.32s (%u blocos) de %s", c->n, (const char*)f.d + 8, blocks, fileName);
    c->n++;
}

void load_dir(void)
{
    if (s_loaded)
        return;
    s_loaded = true;
    xe_sys_mkdir("game:\\saves");
    xe_sys_mkdir(kDir);
    char pattern[64];
    _snprintf(pattern, sizeof(pattern) - 1, "%s\\*.gci", kDir);
    pattern[sizeof(pattern) - 1] = 0;
    LoadCtx c = {0};
    xe_sys_list(pattern, load_one, &c);
    xe_log("[card] slot A: %s, %d arquivo(s)", kDir, c.n);
}

u32 used_blocks(void)
{
    u32 b = 0;
    for (int i = 0; i < kMaxFiles; i++)
        if (s_files[i].used)
            b += blocks_of(s_files[i]);
    return b;
}

// Só os arquivos deste jogo (o __CARDAccess do SDK compara o código do disco).
int find(const char* name)
{
    const DVDDiskID* id = DVDGetCurrentDiskID();
    for (int i = 0; i < kMaxFiles; i++)
        if (s_files[i].used && !strncmp((const char*)s_files[i].d + 8, name, 32) && !memcmp(s_files[i].d, id->gameName, 4))
            return i;
    return -1;
}

// No online (xe_net.cpp) não há cartão: cada console tem o seu, e o jogo de todos tem de começar do mesmo estado.
bool online_no_card(void)
{
    static int s_logged = 0;
    if (!xe_net_active())
        return false;
    if (!s_logged++)
        xe_log("[card] online: sem cartao (todos os consoles comecam do mesmo estado)");
    return true;
}

s32 chan_ok(s32 chan)
{
    if (online_no_card())
        return CARD_RESULT_NOCARD;
    if (chan == 0)
        return s_mounted ? CARD_RESULT_READY : CARD_RESULT_NOCARD;
    return chan == 1 ? CARD_RESULT_NOCARD : CARD_RESULT_FATAL_ERROR;
}

bool valid(s32 chan, s32 fileNo) { return chan == 0 && fileNo >= 0 && fileNo < kMaxFiles && s_files[fileNo].used; }

// O __CARDUpdateIconOffsets do SDK.
void stat_from(CARDStat* st, const File& f)
{
    const u8* d = f.d;
    memcpy(st->fileName, d + 8, 32);
    st->length = blocks_of(f) * kSector;
    st->time = g32(d + 0x28);
    memcpy(st->gameName, d, 4);
    memcpy(st->company, d + 4, 2);
    u32 banner = d[7], iconFmt = g16(d + 0x30), speed = g16(d + 0x32), offset = g32(d + 0x2C);
    if (offset == 0xFFFFFFFFu)
    {
        banner = 0;
        iconFmt = 0;
        speed = 0;
        offset = 0;
    }
    st->bannerFormat = (u8)banner;
    st->iconAddr = g32(d + 0x2C);
    st->iconFormat = (u16)iconFmt;
    st->iconSpeed = (u16)speed;
    st->commentAddr = g32(d + 0x3C);
    switch (banner & 3)
    {
    case 1:
        st->offsetBanner = offset;
        offset += 96 * 32;
        st->offsetBannerTlut = offset;
        offset += 2 * 256;
        break;
    case 2:
        st->offsetBanner = offset;
        offset += 2 * 96 * 32;
        st->offsetBannerTlut = 0xFFFFFFFFu;
        break;
    default:
        st->offsetBanner = 0xFFFFFFFFu;
        st->offsetBannerTlut = 0xFFFFFFFFu;
        break;
    }
    bool tlut = false;
    for (int i = 0; i < 8; i++)
    {
        switch ((iconFmt >> (2 * i)) & 3)
        {
        case 1:
            st->offsetIcon[i] = offset;
            offset += 32 * 32;
            tlut = true;
            break;
        case 2:
            st->offsetIcon[i] = offset;
            offset += 2 * 32 * 32;
            break;
        default:
            st->offsetIcon[i] = 0xFFFFFFFFu;
            break;
        }
    }
    if (tlut)
    {
        st->offsetIconTlut = offset;
        offset += 2 * 256;
    }
    else
        st->offsetIconTlut = 0xFFFFFFFFu;
    st->offsetData = offset;
}

// Conclusão assíncrona: callback(chan, result) por interrupção, como a interrupção EXI do cartão.
struct Pending
{
    CARDCallback cb;
    s32 chan, result;
};
Pending s_pending[32];
u32 s_pendingNext = 0;
s32 s_xferred = 0;

void complete_irq(void* p)
{
    const Pending pend = *(Pending*)p;
    pend.cb(pend.chan, pend.result);
}

// Como o SDK: um pedido recusado antes de começar devolve o erro na hora, sem callback; um pedido aceito devolve
// READY e o resultado chega depois pelo callback. A gravação aqui é síncrona, então erros de E/S também saem na hora.
s32 complete(CARDCallback cb, s32 chan, s32 result)
{
    if (result < 0)
        return result;
    if (cb)
    {
        Pending* p = &s_pending[s_pendingNext++ & 31];
        p->cb = cb;
        p->chan = chan;
        p->result = result;
        xe_irq_post(complete_irq, p);
    }
    return CARD_RESULT_READY;
}
}  // namespace

extern "C" {

void CARDInit(void) { load_dir(); }

s32 CARDProbeEx(s32 chan, s32* memSize, s32* sectorSize)
{
    XE_API(11, "CARDProbeEx");
    if (chan != 0 || online_no_card())
        return CARD_RESULT_NOCARD;
    if (memSize)
        *memSize = 16;  // Mbit
    if (sectorSize)
        *sectorSize = (s32)kSector;
    return CARD_RESULT_READY;
}

s32 CARDMountAsync(s32 chan, void* workArea, CARDCallback detachCallback, CARDCallback attachCallback)
{
    XE_API(13, "CARDMountAsync");
    (void)workArea;
    (void)detachCallback;
    if (online_no_card())
        return complete(attachCallback, chan, CARD_RESULT_NOCARD);
    if (chan != 0)
        return complete(attachCallback, chan, chan == 1 ? CARD_RESULT_NOCARD : CARD_RESULT_FATAL_ERROR);
    load_dir();
    s_mounted = true;
    return complete(attachCallback, chan, CARD_RESULT_READY);
}

s32 CARDUnmount(s32 chan)
{
    if (chan == 0)
        s_mounted = false;
    return CARD_RESULT_READY;
}

s32 CARDCheckAsync(s32 chan, CARDCallback callback) { XE_API(12, "CARDCheckAsync"); return complete(callback, chan, chan_ok(chan)); }

s32 CARDGetSerialNo(s32 chan, u64* serialNo)
{
    s32 r = chan_ok(chan);
    if (r == CARD_RESULT_READY && serialNo)
        *serialNo = 0x5354524B58333630ull;  // fixo: o cartão é sempre o mesmo ("STRKX360")
    return r;
}

s32 CARDFreeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return r;
    int freeFiles = 0;
    for (int i = 0; i < kMaxFiles; i++)
        if (!s_files[i].used)
            freeFiles++;
    if (byteNotUsed)
        *byteNotUsed = (s32)((kUserBlocks - used_blocks()) * kSector);
    if (filesNotUsed)
        *filesNotUsed = freeFiles;
    return CARD_RESULT_READY;
}

s32 CARDOpen(s32 chan, const char* fileName, CARDFileInfo* fileInfo)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return r;
    int i = find(fileName);
    if (i < 0)
        return CARD_RESULT_NOFILE;
    fileInfo->chan = chan;
    fileInfo->fileNo = i;
    fileInfo->offset = 0;
    fileInfo->length = (s32)(blocks_of(s_files[i]) * kSector);
    fileInfo->iBlock = g16(s_files[i].d + 0x36);
    return CARD_RESULT_READY;
}

s32 CARDClose(CARDFileInfo* fileInfo)
{
    fileInfo->chan = -1;
    return CARD_RESULT_READY;
}

s32 CARDCreateAsync(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo, CARDCallback callback)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, chan, r);
    if (!fileName[0])
        return complete(callback, chan, CARD_RESULT_NOFILE);
    if (strlen(fileName) > 32)
        return complete(callback, chan, CARD_RESULT_NAMETOOLONG);
    if (find(fileName) >= 0)
        return complete(callback, chan, CARD_RESULT_EXIST);
    if (!size || size % kSector)
        return complete(callback, chan, CARD_RESULT_FATAL_ERROR);
    int slot = -1;
    for (int i = 0; i < kMaxFiles && slot < 0; i++)
        if (!s_files[i].used)
            slot = i;
    if (slot < 0)
        return complete(callback, chan, CARD_RESULT_NOENT);
    const u32 blocks = size / kSector;
    if (used_blocks() + blocks > kUserBlocks)
        return complete(callback, chan, CARD_RESULT_INSSPACE);
    File& f = s_files[slot];
    memset(&f, 0, sizeof(f));
    memset(f.d, 0xFF, 0x40);
    const DVDDiskID* id = DVDGetCurrentDiskID();
    memcpy(f.d, id->gameName, 4);
    memcpy(f.d + 4, id->company, 2);
    f.d[7] = 0;
    memset(f.d + 8, 0, 32);
    strncpy((char*)f.d + 8, fileName, 32);
    s32_(f.d + 0x28, card_time());
    s32_(f.d + 0x2C, 0xFFFFFFFFu);
    s16_(f.d + 0x30, 0);
    s16_(f.d + 0x32, 0);
    f.d[0x34] = CARD_ATTR_PUBLIC;
    f.d[0x35] = 0;
    s16_(f.d + 0x36, (u16)(5 + used_blocks()));
    s16_(f.d + 0x38, (u16)blocks);
    s32_(f.d + 0x3C, 0xFFFFFFFFu);
    f.data = (u8*)calloc(blocks, kSector);
    if (!f.data)
        return complete(callback, chan, CARD_RESULT_IOERROR);
    f.used = true;
    if (!save(f))
    {
        free(f.data);
        memset(&f, 0, sizeof(f));
        return complete(callback, chan, CARD_RESULT_IOERROR);
    }
    fileInfo->chan = chan;
    fileInfo->fileNo = slot;
    fileInfo->offset = 0;
    fileInfo->length = (s32)size;
    fileInfo->iBlock = g16(f.d + 0x36);
    xe_log("[card] criado %.32s: %u blocos (%s)", (const char*)f.d + 8, blocks, f.path);
    return complete(callback, chan, CARD_RESULT_READY);
}

s32 CARDDeleteAsync(s32 chan, const char* fileName, CARDCallback callback)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, chan, r);
    int i = find(fileName);
    if (i < 0)
        return complete(callback, chan, CARD_RESULT_NOFILE);
    if (s_files[i].path[0])
        xe_sys_delete(s_files[i].path);
    xe_log("[card] apagado %.32s", (const char*)s_files[i].d + 8);
    free(s_files[i].data);
    memset(&s_files[i], 0, sizeof(File));
    return complete(callback, chan, CARD_RESULT_READY);
}

s32 CARDFormatAsync(s32 chan, CARDCallback callback)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, chan, r);
    for (int i = 0; i < kMaxFiles; i++)
    {
        if (!s_files[i].used)
            continue;
        if (s_files[i].path[0])
            xe_sys_delete(s_files[i].path);
        free(s_files[i].data);
        memset(&s_files[i], 0, sizeof(File));
    }
    xe_log("[card] slot A formatado");
    return complete(callback, chan, CARD_RESULT_READY);
}

s32 CARDReadAsync(CARDFileInfo* fi, void* buf, s32 length, s32 offset, CARDCallback callback)
{
    s32 r = chan_ok(fi->chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, fi->chan, r);
    if (!valid(fi->chan, fi->fileNo))
        return complete(callback, fi->chan, CARD_RESULT_NOFILE);
    if (offset % 512 || length % 512)
        return complete(callback, fi->chan, CARD_RESULT_FATAL_ERROR);
    const File& f = s_files[fi->fileNo];
    if ((u32)(offset + length) > blocks_of(f) * kSector)
        return complete(callback, fi->chan, CARD_RESULT_LIMIT);
    memcpy(buf, f.data + offset, length);
    if (xe_gx_memory_hint)
        xe_gx_memory_hint(buf, (u32)length);
    fi->offset = offset + length;
    s_xferred = length;
    return complete(callback, fi->chan, CARD_RESULT_READY);
}

s32 CARDWriteAsync(CARDFileInfo* fi, void* buf, s32 length, s32 offset, CARDCallback callback)
{
    s32 r = chan_ok(fi->chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, fi->chan, r);
    if (!valid(fi->chan, fi->fileNo))
        return complete(callback, fi->chan, CARD_RESULT_NOFILE);
    if (offset % (s32)kSector || length % (s32)kSector)
        return complete(callback, fi->chan, CARD_RESULT_FATAL_ERROR);
    File& f = s_files[fi->fileNo];
    if ((u32)(offset + length) > blocks_of(f) * kSector)
        return complete(callback, fi->chan, CARD_RESULT_LIMIT);
    memcpy(f.data + offset, buf, length);
    s32_(f.d + 0x28, card_time());
    if (!save(f))
        return complete(callback, fi->chan, CARD_RESULT_IOERROR);
    fi->offset = offset + length;
    s_xferred = length;
    return complete(callback, fi->chan, CARD_RESULT_READY);
}

s32 CARDGetXferredBytes(s32 chan)
{
    (void)chan;
    return s_xferred;
}

s32 CARDGetStatus(s32 chan, s32 fileNo, CARDStat* stat)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return r;
    if (!valid(chan, fileNo))
        return CARD_RESULT_NOFILE;
    stat_from(stat, s_files[fileNo]);
    return CARD_RESULT_READY;
}

s32 CARDSetStatusAsync(s32 chan, s32 fileNo, CARDStat* stat, CARDCallback callback)
{
    s32 r = chan_ok(chan);
    if (r != CARD_RESULT_READY)
        return complete(callback, chan, r);
    if (!valid(chan, fileNo))
        return complete(callback, chan, CARD_RESULT_NOFILE);
    if ((stat->iconAddr != 0xFFFFFFFFu && stat->iconAddr >= 512u * 8 * 1024) ||
        (stat->commentAddr != 0xFFFFFFFFu && stat->commentAddr % kSector > kSector - 64))
        return complete(callback, chan, CARD_RESULT_FATAL_ERROR);
    File& f = s_files[fileNo];
    f.d[7] = stat->bannerFormat;
    s32_(f.d + 0x2C, stat->iconAddr);
    s16_(f.d + 0x30, stat->iconFormat);
    s16_(f.d + 0x32, stat->iconSpeed);
    s32_(f.d + 0x3C, stat->commentAddr);
    s32_(f.d + 0x28, card_time());
    stat_from(stat, f);
    return complete(callback, chan, save(f) ? CARD_RESULT_READY : CARD_RESULT_IOERROR);
}

}  // extern "C"
