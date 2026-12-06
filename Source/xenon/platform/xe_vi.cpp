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
    while (s_retraces == start)
    {
        xe_irq_run();
        if (s_retraces != start)
            break;
        xe_sys_vblank_wait(20);
    }
    if (!level && s_offFrames >= kOffFramesRepair)
    {
        if (s_offFrames == kOffFramesRepair)
            xe_log("[irq] interrupcoes desligadas em %u quadros seguidos (desligadas em %08X): religadas", s_offFrames,
                   (unsigned)taker);
        return;  // fica com as interrupções ligadas
    }
    OSRestoreInterrupts(level);
}

}  // extern "C"
