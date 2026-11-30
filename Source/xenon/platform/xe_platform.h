// Interface interna da camada de plataforma do Xbox 360 (Source/xenon/platform).
#pragma once
#include <stdarg.h>

#ifndef STR_VERSION
#define STR_VERSION "dev"
#endif

#ifdef __cplusplus
extern "C" {
#endif

// xe_log.cpp: log assíncrono em game:\strikers.log
void xe_log_init(const char* path);
void xe_log(const char* fmt, ...);
void xe_vlog(const char* fmt, va_list ap);
void xe_log_flush(void);
void xe_fatal(const char* fmt, ...);

// xe_msl.c: tabelas do runtime do MSL
void xe_msl_init(void);

// xe_sys.cpp: lado XDK (memória, relógio, fila de interrupções, reinício)
void* xe_sys_phys_alloc(unsigned size, unsigned align);
void* xe_sys_virtual_at(unsigned addr, unsigned size);
unsigned long long xe_sys_qpc(void);
unsigned long long xe_sys_qpf(void);
unsigned long long xe_sys_seconds_since_2000(void);
void xe_sys_sleep_ms(unsigned ms);
void xe_sys_relaunch(int toDashboard);
void xe_irq_init(void);
void xe_sys_heartbeat_start(void);
void xe_api_hit(int id, const char* name);  // contador de chamadas por função (pulso de diagnóstico)
#define XE_API(id, name) xe_api_hit((id), (name))
void xe_irq_post(void (*fn)(void*), void* arg);
int xe_irq_pending(void);
int xe_irq_pop(void (**fn)(void*), void** arg);

// Source/xenon/gx/str_gx_glue.cpp: janela de memória do núcleo GX e avisos de cache
void xe_gx_platform_init(void);

// xe_os.cpp: OS do SDK
void xe_os_init(void);
void xe_irq_run(void);  // entrega as interrupções pendentes na thread do jogo (se ligadas)
extern unsigned xe_mem1_base;
extern unsigned xe_mem1_size;

#ifdef __cplusplus
}
#endif
