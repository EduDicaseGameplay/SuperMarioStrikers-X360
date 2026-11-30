/* STR360: o que o nucleo GX do Sunshine espera do types.h do Sunshine (64 bits) e o Strikers nao tem. */
#pragma once
#ifndef PTR32
#define PTR32(T) T*
#endif
#ifndef PORT_GAME_HI
#define PORT_GAME_HI 0u
#endif

