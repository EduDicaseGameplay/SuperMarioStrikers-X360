/* Xenon: no lugar do cmath.h do MSL (CodeWarrior). O jogo usa as sobrecargas float do std do MSL. */
#pragma once
#include <math.h>
#ifdef __cplusplus
namespace std
{
inline float fabsf(float x) { return ::fabsf(x); }
}
#endif
