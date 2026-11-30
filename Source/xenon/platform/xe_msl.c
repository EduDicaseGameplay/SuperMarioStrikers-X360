/* Partes do runtime do MSL (CodeWarrior) que o código do jogo usa diretamente. */
#include "ctype_api.h"

/* Classes do "C" locale com os bits do MSL: controle 0-31 e 127; tab a CR também "motion"; espaço; pontuação
 * 33-47, 58-64, 91-96, 123-126; dígitos (e hex); letras (a-f/A-F também hex). Acima de 127: nada. */
unsigned char __ctype_map[256];

static void xe_msl_ctype_init(void)
{
	int c;
	for (c = 0; c < 256; c++) {
		unsigned char f = 0;
		if (c < 32 || c == 127) f |= __control_char;
		if (c >= 9 && c <= 13) f |= __motion_char;
		if (c == ' ') f |= __space_char;
		if ((c >= 33 && c <= 47) || (c >= 58 && c <= 64) || (c >= 91 && c <= 96) || (c >= 123 && c <= 126)) f |= __punctuation;
		if (c >= '0' && c <= '9') f |= __digit | __hex_digit;
		if (c >= 'a' && c <= 'z') f |= __lower_case;
		if (c >= 'A' && c <= 'Z') f |= __upper_case;
		if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) f |= __hex_digit;
		__ctype_map[c] = f;
	}
}

/* Chamado pela inicialização da plataforma antes de qualquer construtor do jogo. */
void xe_msl_init(void)
{
	xe_msl_ctype_init();
}

/* Padrões de bits das constantes de ponto flutuante do MSL (infinito, NaN silencioso, maior float finito). */
int __float_huge[] = { 0x7F800000 };
int __float_nan[] = { 0x7FFFFFFF };
int __float_max[] = { 0x7F7FFFFF };
int __float_min[] = { 0x00800000 }; /* menor float normal positivo, como o float.c do MSL */

/* Runtime C++ do CodeWarrior que o código do jogo chama pelo nome (GoalieSave.cpp, Variant.cpp). */

/* new[] do CW: 16 bytes de cabeçalho antes do array (tamanho do elemento e quantidade); o construtor, quando
 * existe, recebe (objeto, 1 = objeto completo). O jogo só chama com construtor nulo. */
void* __construct_new_array(void* block, void* ctor, void* dtor, size_t size, size_t n)
{
	char* p = (char*)block;
	size_t i;
	(void)dtor;
	if (!p)
		return 0;
	((size_t*)p)[0] = size;
	((size_t*)p)[1] = n;
	p += 16;
	if (ctor)
		for (i = 0; i < n; i++)
			((void (*)(void*, int))ctor)(p + i * size, 1);
	return p;
}

/* double -> unsigned long com saturação, como o asm do runtime do CW: < 0 dá 0; >= 2^32 ou NaN dá 0xFFFFFFFF;
 * senão o valor truncado em direção a zero. */
unsigned long __cvt_fp2unsigned(double d)
{
	if (d < 0.0)
		return 0;
	if (!(d < 4294967296.0))
		return 0xFFFFFFFFul;
	if (d < 2147483648.0)
		return (unsigned long)(long)d;
	return (unsigned long)(long)(d - 2147483648.0) + 0x80000000ul;
}
