// VI da Nintendo (Dolphin SDK): retraço, callbacks e espera. Só o que o jogo usa.
// O retraço vem de xe_sys_vblank_* (por ora um relógio de 59,94 Hz numa thread do host; com o GX ligado, o vblank do
// D3D, como o xe_vblank do Sunshine 360). A cada retraço uma "interrupção" na thread do jogo conta o quadro e chama os
// callbacks pré e pós, na ordem do SDK.
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include "xe_platform.h"

extern "C" {
void xe_sys_vblank_start(void (*onRetrace)(void*));
void xe_sys_vblank_wait(unsigned timeoutMs);
int xe_sys_vblank_take(void);
void xe_pad_sample_irq(void);
void xe_mem_tick(void);  // xe_mem.cpp: "[mem]" a cada ~10 s, na thread do jogo
char* getenv(const char* name);
unsigned xe_game_state_hash(unsigned out[4]);  // main.cpp (patch 63): sorteio, bola e um hash dos dois

// ONLINE (estudo F1): STR_LOCKSTEP=1 deixa o jogo dependente só do número do quadro, e não do relógio: semente fixa
// (main.cpp), tempo virtual de 1/30 s por quadro (nlTicker.cpp) e toques programados por quadro (xe_pad.cpp). O quadro do
// jogo é contado aqui (uma espera de retraço por quadro). A cada 30 quadros, "[lock]" com o hash do estado: duas rodadas
// iguais têm que bater linha a linha.
static unsigned s_gameFrames = 0;
static int s_lockstep = -1;
int xe_net_active(void);                                   // xe_net.cpp (ONLINE, F2)
void xe_net_frame(unsigned frame);
void xe_pad_set_net_frame(unsigned frame);                 // xe_pad.cpp
void xe_dvd_lock_frame(unsigned frame);                    // xe_dvd.cpp
int xe_lockstep(void)
{
    if (s_lockstep < 0)
    {
        const char* e = getenv("STR_LOCKSTEP");
        s_lockstep = (e && e[0] == '1') ? 1 : 0;
    }
    return s_lockstep || xe_net_active();  // o online é lockstep (e deixa de ser se o jogador desistir na espera)
}
unsigned xe_lock_frame(void) { return s_gameFrames; }

// STR_LOCK_TRACE=de-ate (quadros): cada sorteio com a semente padrão do jogo, com quem chamou e a thread. Duas rodadas
// comparadas linha a linha mostram o sorteio que cai em quadro diferente (Tools/addr2sym.py traduz o chamador).
int sscanf(const char* s, const char* fmt, ...);
void xe_lock_rng_note(const void* seed, unsigned caller)
{
    (void)seed;  // só a semente padrão chega aqui (nlMath.cpp)
    static int on = -1;
    static unsigned from = 0, to = 0;
    if (on < 0)
    {
        const char* e = getenv("STR_LOCK_TRACE");
        on = 0;
        if (e && sscanf(e, "%u-%u", &from, &to) == 2)
            on = 1;
    }
    if (!on || s_gameFrames < from || s_gameFrames > to)
        return;
    volatile unsigned here = 0;  // a pilha diz a thread: a do jogo fica perto do topo de 1 MiB
    xe_log("[rng] quadro %u chamador %08X pilha %08X", s_gameFrames, caller, (unsigned)&here);
}
}

namespace
{
volatile u32 s_retraces = 0;
VIRetraceCallback s_pre = NULL;
VIRetraceCallback s_post = NULL;
void* s_nextFb = NULL;
void* s_curFb = NULL;
BOOL s_black = TRUE;
bool s_ready = false;

// Na thread de interrupções (xe_sys.cpp), com as interrupções desligadas, como o tratador de VI do SDK.
void retrace_irq(void*)
{
    // Quantos retraços passaram desde a última entrega (normalmente 1; mais se o jogo ficou parado).
    const int n = xe_sys_vblank_take();
    s_retraces += (u32)(n > 0 ? n : 1);
    if (!xe_net_active())     // no online a leitura é no começo de cada quadro do jogo (xe_lock_frame_begin)
        xe_pad_sample_irq();  // o SI amostra os controles no ritmo do vídeo
    if (s_pre)
        s_pre(s_retraces);
    s_curFb = s_nextFb;  // o quadro pedido em VISetNextFrameBuffer + VIFlush vale a partir deste retraço
    if (s_post)
        s_post(s_retraces);
}
}  // namespace

extern "C" {

unsigned xe_vi_retraces(void) { return s_retraces; }  // pulso de diagnóstico (xe_sys.cpp)

void VIInit(void)
{
    if (s_ready)
        return;
    s_ready = true;
    xe_sys_vblank_start(retrace_irq);
    xe_log("[vi] iniciado (NTSC 59,94 Hz)");
}

void VIConfigure(const GXRenderModeObj* rm) { (void)rm; }
void VIFlush(void) {}
void VISetNextFrameBuffer(void* fb) { s_nextFb = fb; }
void VISetBlack(BOOL black) { s_black = black; }

// Sem cabo componente detectado: o jogo não oferece o modo progressivo do GameCube (no 360 a saída é do console).
u32 VIGetDTVStatus(void) { return 0; }
u32 VIGetTvFormat(void) { return VI_NTSC; }

u32 VIGetRetraceCount(void)
{
    XE_API(4, "VIGetRetraceCount");
    xe_irq_run();
    return s_retraces;
}

VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb)
{
    VIRetraceCallback prev = s_pre;
    s_pre = cb;
    return prev;
}

VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb)
{
    VIRetraceCallback prev = s_post;
    s_post = cb;
    return prev;
}

// Espera o próximo retraço, atendendo as interrupções enquanto espera (o laço principal do jogo para aqui).
//
// Detector (STR-27): o jogo chega aqui com as interrupções ligadas; chegar desligado quer dizer que alguém as desligou
// e não religou. Isso deixava as interrupções só nesta espera e, num laço que esperava uma interrupção, o console
// congelava (0.0.9: tomada em VIWaitForRetrace+0x64 desde 174 s, parada total aos 248 s). O log diz quem desligou
// (Tools/addr2sym.py). Rede de segurança: 30 quadros seguidos assim não são seção crítica de verdade; a espera
// devolve o jogo com as interrupções ligadas e registra.
extern void* xe_cpu_taker(void);
static unsigned s_offFrames = 0;
static unsigned s_offReports = 0;
static const unsigned kOffFramesRepair = 30;

void VIWaitForRetrace(void)
{
    XE_API(5, "VIWaitForRetrace");
    xe_mem_tick();
    void* const taker = xe_cpu_taker();  // vale se esta thread chegou com as interrupções desligadas
    const u32 start = s_retraces;
    BOOL level = OSEnableInterrupts();
    if (!level)
    {
        if (s_offFrames == 0 && s_offReports < 20)
        {
            s_offReports++;
            xe_log("[irq] VIWaitForRetrace com as interrupcoes desligadas (desligadas em %08X)", (unsigned)taker);
        }
        s_offFrames++;
    }
    else
    {
        s_offFrames = 0;
    }
    // ONLINE: o ritmo e a troca de botões ficam no começo do quadro do jogo (xe_lock_frame_begin). O jogo chama esta
    // espera 0, 1 ou 2 vezes por quadro conforme o relógio (glxSwap.cpp hitz_Pre); aqui ela não espera.
    const u32 target = start + 1;
    while (!xe_net_active() && (int)(s_retraces - target) < 0)
    {
        xe_irq_run();
        if ((int)(s_retraces - target) >= 0)
            break;
        xe_sys_vblank_wait(20);
    }
    if (xe_net_active())
        xe_irq_run();
    if (!level && s_offFrames >= kOffFramesRepair)
    {
        if (s_offFrames == kOffFramesRepair)
            xe_log("[irq] interrupcoes desligadas em %u quadros seguidos (desligadas em %08X): religadas", s_offFrames,
                   (unsigned)taker);
        return;  // fica com as interrupções ligadas
    }
    OSRestoreInterrupts(level);
}

// Começo de cada quadro do jogo (nlTaskManager::RunAllTasks, patch 66): o número do quadro do lockstep. Antes ele era
// contado em VIWaitForRetrace, mas o jogo chama a espera 1 ou 2 vezes por quadro conforme o relógio: um console contava
// 2 onde o outro contava 1, o tempo do jogo (nlGetTicker) andava diferente e as partidas divergiam (teste pela internet,
// 2026-12-08: iguais até o quadro 960). No online, aqui também ficam o ritmo de 30 quadros por segundo e a troca dos
// botões, e a leitura do controle (2 por quadro, como os 2 retraços de um quadro a 30 por segundo).
void xe_lock_frame_begin(void)
{
    if (!xe_lockstep())
        return;
    s_gameFrames++;
    {
        const BOOL lv = OSEnableInterrupts();  // as conclusões do disco chegam pela thread de interrupções
        xe_dvd_lock_frame(s_gameFrames);       // leituras que aparecem prontas neste quadro (xe_dvd.cpp)
        OSRestoreInterrupts(lv);
    }
    if (s_gameFrames % 30 == 0)
    {
        unsigned s[4];
        const unsigned h = xe_game_state_hash(s);
        xe_log("[lock] quadro %u hash %08X semente %08X bola %08X %08X", s_gameFrames, h, s[0], s[1], s[2]);
    }
    if (!xe_net_active())
        return;
    const BOOL level = OSEnableInterrupts();  // os retraços chegam pela thread de interrupções
    // ritmo fixo: um quadro a cada 2 retraços, contados do alvo anterior (um quadro mais longo é compensado no seguinte);
    // atrasado mais de 4 retraços, recomeça a contar de agora
    static u32 s_target = 0;
    if (s_target == 0 || (int)(s_retraces - s_target) > 4)
        s_target = s_retraces;
    while ((int)(s_retraces - s_target) < 0)
    {
        xe_irq_run();
        if ((int)(s_retraces - s_target) >= 0)
            break;
        xe_sys_vblank_wait(20);
    }
    s_target += 2;
    xe_net_frame(s_gameFrames);  // os botões de todos para este quadro
    xe_pad_set_net_frame(s_gameFrames);
    const BOOL off = OSDisableInterrupts();
    xe_pad_sample_irq();
    xe_pad_sample_irq();
    OSRestoreInterrupts(off);
    OSRestoreInterrupts(level);
}

}  // extern "C"
