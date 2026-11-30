// THP (vídeo da Nintendo, JPEG por quadro): PROVISÓRIO. O decodificador do SDK (THPDec.c da decompilação) usa
// assembly de paired singles em ~10 trechos (IDCT, dequantização, saída em tiles); a versão em C conferida contra a
// saída original é uma etapa própria (KNOWN_ISSUES STR-12). Até lá, THPInit diz "indisponível" e o jogo segue sem os
// vídeos (THPSimpleInit devolve 0, caminho previsto pelo próprio jogo). O áudio do THP é o THPAudio.c do SDK.
#include <dolphin/os.h>
#include <dolphin/thp.h>
#include <dolphin/thp/THPPlayer.h>
#include "xe_platform.h"

extern "C" {

BOOL THPInit(void)
{
    xe_log("[thp] decodificador de video ainda nao portado: video pulado (STR-12)");
    return FALSE;
}

s32 THPVideoDecode(void* file, void* tileY, void* tileU, void* tileV, void* work)
{
    (void)file;
    (void)tileY;
    (void)tileU;
    (void)tileV;
    (void)work;
    xe_log("[thp] THPVideoDecode chamado sem THPInit");
    return -1;
}

}  // extern "C"
