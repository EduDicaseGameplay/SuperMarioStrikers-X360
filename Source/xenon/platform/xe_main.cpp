// Partida da plataforma. O `int main()` do jogo (src/Game/main.cpp) é o que o CRT do XDK chama; o que o GameCube
// fazia antes dele (o OSInit do __start: arena, relógios) roda aqui, antes dos construtores estáticos do jogo, que já
// alocam memória. `init_seg(lib)` põe este objeto antes dos inicializadores comuns.
#pragma warning(disable : 4073)
#pragma init_seg(lib)
#include "xe_platform.h"

extern "C" void xe_mem_init(void);  // xe_mem.cpp: STR_MEM_TRACK, antes da primeira alocação do jogo

namespace
{
struct PlatformBoot
{
    PlatformBoot()
    {
        xe_log_init("game:\\strikers.log");
        xe_msl_init();
        xe_os_init();
        xe_mem_init();
        xe_sys_heartbeat_start();
        xe_log("[boot] plataforma pronta; entrando no main() do jogo");
    }
    ~PlatformBoot()
    {
        xe_log("[boot] fim");
        xe_log_flush();
    }
};
PlatformBoot s_boot;
}  // namespace
