// O "write-gather pipe" do GameCube no Xbox 360: o objeto que o GXVert.h do Strikers (patch 46) usa no lugar do
// endereço 0xCC008000. Cada atribuição (`GXWGFifo.u16 = x`) chama xe_gx_pipe* (Source/xenon/gx/str_gx_glue.cpp), que
// entrega o valor ao parser de FIFO do núcleo GX.
#include <dolphin/gx.h>
#include <dolphin/gx/GXVert.h>

extern "C" {
const XeWGPipe xe_wg_pipe = {};
}
