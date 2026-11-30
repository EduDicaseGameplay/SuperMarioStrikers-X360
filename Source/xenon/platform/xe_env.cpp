// Ambiente do port: o console não tem variáveis de ambiente. As linhas KEY=VALUE de game:\strikers_env.txt fazem esse
// papel (chaves de diagnóstico do port de PC, como STRIKERS_LOG_AUDIO, e do núcleo GX, como SMS_XE_TRACE_FRAME).
// Sem o arquivo, getenv devolve NULL e tudo fica no padrão. O arquivo nunca deve ficar na pasta do console de quem
// só joga. Mesma ideia do lm_env.txt do LuigisMansion-X360.
#include <xtl.h>
#include <stdio.h>
#include <string.h>

extern "C" {

static char s_env[8192];
static int s_envLoaded = 0;
static char s_val[8][1024];  // STR_AUTOPRESS longo: com 256 só os primeiros ~22 toques valiam
static int s_valNext = 0;

char* getenv(const char* name)
{
    if (!s_envLoaded)
    {
        s_envLoaded = 1;
        FILE* f = fopen("game:\\strikers_env.txt", "rb");
        if (f)
        {
            size_t n = fread(s_env, 1, sizeof(s_env) - 2, f);
            s_env[n] = 0;
            fclose(f);
        }
    }
    const size_t len = strlen(name);
    for (char* p = s_env; *p;)
    {
        char* e = p;
        while (*e && *e != '\n' && *e != '\r')
            e++;
        if ((size_t)(e - p) > len && !strncmp(p, name, len) && p[len] == '=')
        {
            char* val = s_val[s_valNext++ & 7];  // vários valores vivos ao mesmo tempo
            size_t n = (size_t)(e - p) - len - 1;
            if (n > sizeof(s_val[0]) - 1)
                n = sizeof(s_val[0]) - 1;
            memcpy(val, p + len + 1, n);
            val[n] = 0;
            return val;
        }
        p = *e ? e + 1 : e;
    }
    return 0;
}

// Relógio monotônico em nanossegundos (host.h do port de PC; usado pelo mixer para medir o próprio custo).
unsigned long long port_monotonic_ns(void)
{
    static LARGE_INTEGER f = {0};
    LARGE_INTEGER n;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&n);
    return (unsigned long long)(n.QuadPart / f.QuadPart) * 1000000000ull +
           (unsigned long long)(n.QuadPart % f.QuadPart) * 1000000000ull / (unsigned long long)f.QuadPart;
}

}  // extern "C"
