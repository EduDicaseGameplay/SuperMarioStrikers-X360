/* XENON: do host.h do port de PC o mixer so usa o relogio monotonico (Source/xenon/platform/xe_sys.cpp). */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
unsigned long long port_monotonic_ns(void);
#ifdef __cplusplus
}
#endif
