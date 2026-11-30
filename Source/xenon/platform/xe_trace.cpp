// Rastro de entradas de função da thread do jogo, para achar laços sem saída (o XDK não tem GetThreadContext).
// Com `Xbox360\build_game.ps1 -Trace` o cl compila o jogo com /Gh, que chama __penter no fim do prólogo de cada função.
// O __penter abaixo grava o endereço de retorno (dentro da função que entrou) num anel de 256 posições, só quando a
// pilha é a da thread do jogo; o pulso (xe_sys.cpp) despeja o anel quando os quadros param. Tools/addr2sym.py traduz.
// Sem -Trace nada chama o __penter e este arquivo não custa nada.
//
// O __penter precisa preservar r3-r10 (argumentos já carregados) e f1-f13: o cl do XDK não tem assembly embutido,
// então a rotina é código de máquina PowerPC escrito à mão, numa seção executável. Usa só r0, r11, r12 e cr0, que
// estão livres no fim do prólogo (o LR do chamador já foi salvo na pilha). Sem relocações no código: o endereço do
// anel fica numa palavra de dados logo depois da rotina, lida em relação ao próprio endereço (bl +4 / mflr).
#include <xtl.h>
#include <string.h>

extern "C" {

struct XePenterRing
{
    volatile unsigned idx;   // quantas entradas já foram gravadas
    unsigned lo, hi;         // faixa da pilha da thread do jogo (r1 fora dela: não grava)
    unsigned pad;
    unsigned ring[256];
};
XePenterRing xe_penter_ring = { 0, 0, 0, 0, { 0 } };

#pragma section(".text$xepen", read, execute)
extern const unsigned xe_penter_code[19];  // extern: um const de C++ teria ligação interna e sumiria do objeto
__declspec(allocate(".text$xepen")) const unsigned xe_penter_code[19] = {
    0x7C0802A6,  //  0 mflr   r0              ; r0 = retorno (dentro da função que entrou)
    0x48000005,  //  1 bl     +4
    0x7D6802A6,  //  2 mflr   r11             ; r11 = endereço desta instrução
    0x7C0803A6,  //  3 mtlr   r0              ; LR de volta
    0x816B0040,  //  4 lwz    r11,64(r11)     ; r11 = &xe_penter_ring (palavra 18)
    0x818B0004,  //  5 lwz    r12,4(r11)      ; lo
    0x7C016040,  //  6 cmplw  cr0,r1,r12
    0x41800028,  //  7 blt    cr0,17
    0x818B0008,  //  8 lwz    r12,8(r11)      ; hi
    0x7C016040,  //  9 cmplw  cr0,r1,r12
    0x4080001C,  // 10 bge    cr0,17
    0x818B0000,  // 11 lwz    r12,0(r11)      ; idx
    0x398C0001,  // 12 addi   r12,r12,1
    0x918B0000,  // 13 stw    r12,0(r11)
    0x558C15BA,  // 14 rlwinm r12,r12,2,22,29 ; (idx & 255) * 4
    0x7D8C5A14,  // 15 add    r12,r12,r11
    0x900C0010,  // 16 stw    r0,16(r12)      ; ring[idx & 255] = retorno
    0x4E800020,  // 17 blr
    (unsigned)&xe_penter_ring,  // 18 dados
};

// __pexit (/GH, antes do epílogo, com o retorno já em r3/f1): o mesmo, gravando o endereço com o bit 0 ligado
// (saída). A função em que o jogo está preso é a que entrou e não saiu.
extern const unsigned xe_pexit_code[20];
__declspec(allocate(".text$xepen")) const unsigned xe_pexit_code[20] = {
    0x7C0802A6,  //  0 mflr   r0
    0x48000005,  //  1 bl     +4
    0x7D6802A6,  //  2 mflr   r11
    0x7C0803A6,  //  3 mtlr   r0
    0x60000001,  //  4 ori    r0,r0,1         ; marca de saída
    0x816B0044,  //  5 lwz    r11,68(r11)     ; r11 = &xe_penter_ring (palavra 19)
    0x818B0004,  //  6 lwz    r12,4(r11)
    0x7C016040,  //  7 cmplw  cr0,r1,r12
    0x41800028,  //  8 blt    cr0,18
    0x818B0008,  //  9 lwz    r12,8(r11)
    0x7C016040,  // 10 cmplw  cr0,r1,r12
    0x4080001C,  // 11 bge    cr0,18
    0x818B0000,  // 12 lwz    r12,0(r11)
    0x398C0001,  // 13 addi   r12,r12,1
    0x918B0000,  // 14 stw    r12,0(r11)
    0x558C15BA,  // 15 rlwinm r12,r12,2,22,29
    0x7D8C5A14,  // 16 add    r12,r12,r11
    0x900C0010,  // 17 stw    r0,16(r12)
    0x4E800020,  // 18 blr
    (unsigned)&xe_penter_ring,  // 19 dados
};

void xe_trace_set_stack(unsigned lo, unsigned hi)
{
    xe_penter_ring.lo = lo;
    xe_penter_ring.hi = hi;
}

// Chamada no começo de uma thread (irq, render do GX): se STR_TRACE_THREAD tem este nome, o rastro passa a seguir a
// pilha desta thread (stackBytes = tamanho dado ao CreateThread). Devolve 1 se assumiu.
char* getenv(const char* name);
int xe_trace_claim(const char* name, unsigned stackBytes)
{
    const char* t = getenv("STR_TRACE_THREAD");
    if (!t || strcmp(t, name) != 0)
        return 0;
    volatile unsigned here = 0;
    const unsigned top = ((unsigned)&here + 0xFFFFu) & ~0xFFFFu;
    xe_trace_set_stack(top - stackBytes - 0x10000u, top);
    return 1;
}

// Copia as últimas n entradas, da mais nova para a mais velha; devolve quantas.
int xe_trace_last(unsigned* out, int n)
{
    const unsigned idx = xe_penter_ring.idx;
    int k = 0;
    for (; k < n && k < 256 && (unsigned)k < idx; k++)
        out[k] = xe_penter_ring.ring[(idx - (unsigned)k) & 255];
    return k;
}

unsigned xe_trace_count(void) { return xe_penter_ring.idx; }

}  // extern "C"

#pragma comment(linker, "/ALTERNATENAME:__penter=xe_penter_code")
#pragma comment(linker, "/ALTERNATENAME:__pexit=xe_pexit_code")
