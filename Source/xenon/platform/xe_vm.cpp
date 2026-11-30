// Memória virtual da Nintendo (biblioteca VM do SDK, que no GameCube paginava um espaço virtual contra a ARAM).
// O jogo pede VMAlloc(0x7E000000, 0x900000) e no GameCube usava esse endereço direto (nlMemory.cpp). No 360 não há
// paginação: vira memória comum, reservada onde o sistema escolher, e o jogo usa o endereço devolvido por
// xe_vm_base() (patch 55). O endereço fixo passava no Xenia mas não é garantido no console, onde a faixa
// 0x7xxxxxxx também serve a pilhas de thread; recusado, o jogo parava no boot com tela preta (STR-11).
// Regra que continua valendo: nlFree manda para a memória virtual todo ponteiro com o bit alto limpo; a reserva
// tem que ficar abaixo de 0x80000000 (o MEM1 físico fica acima).
#include <dolphin/os.h>
#include <dolphin/vm/VM.h>
#include "xe_platform.h"

extern "C" {

static unsigned s_vmBase = 0;

void VMInit(uintptr_t baseAddr, size_t initialCommitSize, uintptr_t limitAddr)
{
    xe_log("[vm] VMInit(base %08X, commit %08X, limite %08X): sem paginacao no 360", (unsigned)baseAddr,
           (unsigned)initialCommitSize, (unsigned)limitAddr);
}

void VMAlloc(uintptr_t address, size_t size)
{
    void* p = xe_sys_virtual_at((unsigned)address, (unsigned)size);  // o endereço do GameCube, se estiver livre
    if (!p)
    {
        xe_log("[vm] %08X recusado pelo sistema; reservando do topo para baixo", (unsigned)address);
        p = xe_sys_virtual_at(0, (unsigned)size);
    }
    if (!p)
        xe_fatal("VMAlloc: sem memoria virtual para %08X bytes", (unsigned)size);
    if ((unsigned)p + (unsigned)size > 0x80000000u)
        xe_fatal("VMAlloc: reserva em %08X passa de 0x80000000 (nlFree a confundiria com o MEM1)", (unsigned)p);
    s_vmBase = (unsigned)p;
    xe_log("[vm] pedido %08X; reservado %08X..%08X", (unsigned)address, s_vmBase, s_vmBase + (unsigned)size);
}

// Endereço real da memória virtual do jogo (nlMemory.cpp, patch 55).
unsigned xe_vm_base(void) { return s_vmBase; }

void VMSetLogStatsCallback(VMLogStatsCallback cb) { (void)cb; }

}  // extern "C"
