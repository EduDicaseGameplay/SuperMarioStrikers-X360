/* Xenon: o jogo só guarda ponteiros _FILE* (nlFileGC.h); a E/S de arquivos é da camada do port. */
#pragma once
#include <stdio.h>
typedef FILE _FILE; /* o jogo chama fopen e guarda o resultado como _FILE* */
