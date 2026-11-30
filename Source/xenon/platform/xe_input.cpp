// Lado XDK do controle: XInput -> estado do GameCube (botões, analógicos, gatilhos), com vibração.
// Mapeamento por posição, o mesmo padrão do port de PC (input.cpp, controle de Xbox): A->A, B->B, X->X, Y->Y,
// RB->Z, LT/RT->L/R analógicos, Start->Start, direcional, analógico esquerdo->stick, direito->C-stick.
// Lição do KI-X360: XInputGetState numa porta vazia é lento; porta vazia só é consultada a cada 2 s.
#include <xtl.h>
#include <math.h>
#include "xe_platform.h"

namespace
{
const float kDeadzone = 0.24f;  // fração do curso, como o padrão do port de PC (pad_deadzone = 0.24)
const BYTE kTriggerClick = 200; // gatilho analógico acima disto = clique digital L/R do GameCube
DWORD s_lastEmptyPoll[4] = {0, 0, 0, 0};
bool s_connected[4] = {false, false, false, false};

// Zona morta radial com reescala: o curso útil volta a ir de 0 a 1 (LuigisMansion-X360 0.3.2).
void stick(SHORT x, SHORT y, signed char* ox, signed char* oy)
{
    float fx = x / 32767.0f, fy = y / 32767.0f;
    float m = sqrtf(fx * fx + fy * fy);
    if (m < kDeadzone)
    {
        *ox = *oy = 0;
        return;
    }
    float s = (m > 1.0f ? 1.0f : m);
    s = (s - kDeadzone) / (1.0f - kDeadzone) / m;
    fx *= s;
    fy *= s;
    int ix = (int)(fx * 127.0f), iy = (int)(fy * 127.0f);
    *ox = (signed char)(ix > 127 ? 127 : ix < -127 ? -127 : ix);
    *oy = (signed char)(iy > 127 ? 127 : iy < -127 ? -127 : iy);
}
}  // namespace

extern "C" {

// Preenche os campos do PADStatus (mesma ordem do pad.h). Devolve 0 se o controle não está ligado.
int xe_input_read(int port, unsigned short* buttons, signed char* sx, signed char* sy, signed char* cx, signed char* cy,
                  unsigned char* tl, unsigned char* tr)
{
    if (!s_connected[port])
    {
        DWORD now = GetTickCount();
        if (now - s_lastEmptyPoll[port] < 2000 && s_lastEmptyPoll[port] != 0)
            return 0;
        s_lastEmptyPoll[port] = now;
    }
    XINPUT_STATE st;
    if (XInputGetState(port, &st) != ERROR_SUCCESS)
    {
        if (s_connected[port])
            xe_log("[pad] controle %d desligado", port + 1);
        s_connected[port] = false;
        return 0;
    }
    if (!s_connected[port])
        xe_log("[pad] controle %d ligado", port + 1);
    s_connected[port] = true;
    const XINPUT_GAMEPAD& g = st.Gamepad;
    unsigned short b = 0;
    if (g.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) b |= 0x0001;
    if (g.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) b |= 0x0002;
    if (g.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) b |= 0x0004;
    if (g.wButtons & XINPUT_GAMEPAD_DPAD_UP) b |= 0x0008;
    if (g.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) b |= 0x0010;  // Z
    if (g.bRightTrigger > kTriggerClick) b |= 0x0020;            // R
    if (g.bLeftTrigger > kTriggerClick) b |= 0x0040;             // L
    if (g.wButtons & XINPUT_GAMEPAD_A) b |= 0x0100;
    if (g.wButtons & XINPUT_GAMEPAD_B) b |= 0x0200;
    if (g.wButtons & XINPUT_GAMEPAD_X) b |= 0x0400;
    if (g.wButtons & XINPUT_GAMEPAD_Y) b |= 0x0800;
    if (g.wButtons & XINPUT_GAMEPAD_START) b |= 0x1000;
    *buttons = b;
    stick(g.sThumbLX, g.sThumbLY, sx, sy);
    stick(g.sThumbRX, g.sThumbRY, cx, cy);
    *tl = g.bLeftTrigger;
    *tr = g.bRightTrigger;
    return 1;
}

void xe_input_rumble(int port, int on)
{
    if (!s_connected[port])
        return;
    XINPUT_VIBRATION v;
    v.wLeftMotorSpeed = on ? 0x9000 : 0;
    v.wRightMotorSpeed = on ? 0x9000 : 0;
    XInputSetState(port, &v);
}

}  // extern "C"
