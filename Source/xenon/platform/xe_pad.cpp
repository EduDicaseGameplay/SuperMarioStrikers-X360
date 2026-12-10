// PAD e SI da Nintendo (Dolphin SDK) sobre o XInput (xe_input.cpp). Só o que o jogo usa; PADClampCircle é o do
// próprio SDK (Padclamp.c da decompilação, compilado do stage).
#include <dolphin/os.h>
#include <dolphin/pad.h>
#include <string.h>
#include <stdlib.h>
#include "xe_platform.h"

extern "C" {
int xe_input_read(int port, unsigned short* buttons, signed char* sx, signed char* sy, signed char* cx, signed char* cy,
                  unsigned char* tl, unsigned char* tr);
void xe_input_rumble(int port, int on);
}

namespace
{
PADSamplingCallback s_sampling = NULL;

// Entrada programada para testes sem ninguém no controle, como o SMS_AUTOPRESS do Sunshine 360:
// STR_AUTOPRESS=botão@retraço[+duração][:porta],... em game:\strikers_env.txt (a@600+20,start@900:1).
// Duração padrão: 8 retraços. Botões: a b x y start z l r up down left right; analógico: stick_left stick_right
// stick_up stick_down (inclinação total). O botão é somado ao que o XInput lê e a
// porta passa a contar como conectada. Sem a chave, nada muda.
struct AutoPress
{
    u16 mask;
    s8 sx, sy;
    u8 port;
    u32 at, until;
};
AutoPress s_auto[128];  // roteiros da Copa passam de 64 toques
int s_autoCount = -1;

void autopress_init()
{
    s_autoCount = 0;
    const char* e = getenv("STR_AUTOPRESS");
    if (!e || !*e)
        return;
    static const struct { const char* name; u16 mask; } kNames[] = {
        { "a", PAD_BUTTON_A }, { "b", PAD_BUTTON_B }, { "x", PAD_BUTTON_X }, { "y", PAD_BUTTON_Y },
        { "start", PAD_BUTTON_START }, { "z", PAD_TRIGGER_Z }, { "l", PAD_TRIGGER_L }, { "r", PAD_TRIGGER_R },
        { "up", PAD_BUTTON_UP }, { "down", PAD_BUTTON_DOWN }, { "left", PAD_BUTTON_LEFT }, { "right", PAD_BUTTON_RIGHT },
    };
    char buf[1024];
    strncpy(buf, e, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    for (char* tok = strtok(buf, ","); tok && s_autoCount < 128; tok = strtok(NULL, ","))
    {
        char* at = strchr(tok, '@');
        if (!at)
            continue;
        *at = 0;
        AutoPress a;
        a.mask = 0;
        a.sx = a.sy = 0;
        if (_stricmp(tok, "stick_left") == 0) a.sx = -100;
        if (_stricmp(tok, "stick_right") == 0) a.sx = 100;
        if (_stricmp(tok, "stick_up") == 0) a.sy = 100;
        if (_stricmp(tok, "stick_down") == 0) a.sy = -100;
        for (int i = 0; i < (int)(sizeof(kNames) / sizeof(kNames[0])); i++)
            if (_stricmp(kNames[i].name, tok) == 0)
                a.mask = kNames[i].mask;
        if (!a.mask && !a.sx && !a.sy)
        {
            xe_log("[pad] STR_AUTOPRESS: botao desconhecido '%s'", tok);
            continue;
        }
        a.at = (u32)atoi(at + 1);
        char* plus = strchr(at + 1, '+');
        a.until = a.at + (plus ? (u32)atoi(plus + 1) : 8u);
        char* colon = strchr(at + 1, ':');
        a.port = (u8)(colon ? (atoi(colon + 1) & 3) : 0);
        s_auto[s_autoCount++] = a;
    }
    xe_log("[pad] STR_AUTOPRESS: %d toques programados", s_autoCount);
}
}  // namespace

extern "C" unsigned xe_vi_retraces(void);
extern "C" int xe_lockstep(void);         // xe_vi.cpp (ONLINE, estudo F1)
extern "C" unsigned xe_lock_frame(void);
extern "C" int xe_net_active(void);       // xe_net.cpp (ONLINE, F2)
extern "C" int xe_net_pad(unsigned frame, int port, unsigned short* b, signed char* sx, signed char* sy, signed char* cx,
                          signed char* cy, unsigned char* tl, unsigned char* tr);

extern "C" {

BOOL PADInit() { return TRUE; }
int PADReset(u32 mask) { (void)mask; return TRUE; }

// ONLINE (F2): o último quadro com os botões de todos (VIWaitForRetrace); toda leitura devolve os botões dele.
static unsigned s_netFrame = 0;
void xe_pad_set_net_frame(unsigned frame) { s_netFrame = frame; }

u32 PADRead(PADStatus* status)
{
    XE_API(10, "PADRead");
    if (xe_net_active())
    {
        for (int i = 0; i < 4; i++)
        {
            PADStatus& s = status[i];
            memset(&s, 0, sizeof(s));
            s.err = xe_net_pad(s_netFrame, i, &s.button, &s.stickX, &s.stickY, &s.substickX, &s.substickY,
                               &s.triggerLeft, &s.triggerRight)
                        ? PAD_ERR_NONE
                        : PAD_ERR_NO_CONTROLLER;
        }
        return 0;
    }
    for (int i = 0; i < 4; i++)
    {
        PADStatus& s = status[i];
        memset(&s, 0, sizeof(s));
        // ONLINE (F1): no lockstep o controle de verdade fica de fora; só os toques programados, por quadro do jogo
        if (!xe_lockstep() && xe_input_read(i, &s.button, &s.stickX, &s.stickY, &s.substickX, &s.substickY,
                                            &s.triggerLeft, &s.triggerRight))
            s.err = PAD_ERR_NONE;
        else
            s.err = PAD_ERR_NO_CONTROLLER;
    }
    if (s_autoCount < 0)
        autopress_init();
    if (s_autoCount > 0)
    {
        const u32 now = xe_lockstep() ? xe_lock_frame() : xe_vi_retraces();
        for (int k = 0; k < s_autoCount; k++)
        {
            AutoPress& a = s_auto[k];
            PADStatus& s = status[a.port];
            if (s.err != PAD_ERR_NONE)  // porta programada fica conectada a sessão toda
            {
                memset(&s, 0, sizeof(s));
                s.err = PAD_ERR_NONE;
            }
            if (now >= a.at && now < a.until)
            {
                s.button |= a.mask;
                if (a.sx)
                    s.stickX = a.sx;
                if (a.sy)
                    s.stickY = a.sy;
                if (a.mask == PAD_TRIGGER_L)
                    s.triggerLeft = 0xFF;
                if (a.mask == PAD_TRIGGER_R)
                    s.triggerRight = 0xFF;
            }
        }
    }
    return 0;
}

void PADControlMotor(s32 chan, u32 command)
{
    if (chan >= 0 && chan < 4)
        xe_input_rumble(chan, command == PAD_MOTOR_RUMBLE);
}

PADSamplingCallback PADSetSamplingCallback(PADSamplingCallback callback)
{
    PADSamplingCallback prev = s_sampling;
    s_sampling = callback;
    return prev;
}

void SISetSamplingRate(u32 msec) { (void)msec; }

// O SI do GameCube amostra os controles e chama o callback; aqui, uma vez por retraço (xe_vi.cpp).
void xe_pad_sample_irq(void)
{
    if (s_sampling)
        s_sampling();
}

}  // extern "C"
