Copied from the Super Mario Sunshine Xbox 360 port (MIT, SoftwareAura LLC; see LICENSE.txt), from the
staged VS2010 tree (C:\work\sms-xenon\stage, port patches applied): the GX register core
(platform/gx/src) and the Xenos back end (xenon/gx), with its MSVC shims (xenon/msvc).
Changes for LuigisMansion-X360 are marked "LM360".

Super Mario Strikers X360 (2026-11-27): copied from LuigisMansion-X360 0.3.10 (Source/thirdparty/sms_gx), so
the LM360 fixes (Z texture, IA8 depth copies, async shaders) come along. port_include/ holds three small headers
of the Sunshine 360 port's platform layer the core includes (msl_math.h, port_fpu.h, port_settings.h), copied from
its staged tree (MIT, same LICENSE.txt). Changes for Strikers are marked "STR360".

STR360 changes (2026-11-27):
- xenon/gx/xe_gx_hlsl.cpp: asynchronous shader compiles are off unless SMS_XE_ASYNC_SHADERS=1 (with them the
  render thread hung at the first match with an empty cache, in Xenia; compiling on the render thread did not);
  the compile thread, when on, runs on hardware thread 5. The disk cache (pack.bin, programs.bin) is no longer
  written on the render thread: records are queued and xeGxFlushCacheWrites (called on the game's thread by the
  Strikers platform) appends them, same bytes, same files.
- xenon/gx/xe_gx_queue.cpp: xeGxQueueState (the ring's positions and the command the render thread runs, for the
  Strikers heartbeat), and xe_trace_claim("gx") at the render thread's start (diagnostic trace, -Trace builds).
- Earlier STR360 changes: SDK const-aligned signatures, GXInitTexObjFilter/GXInitTexObjMaxAniso, write-gather pipe.

STR360 changes (2026-11-29):
- xenon/gx/xe_gx_render.cpp writeBackMode: EFB copies are not written back to RAM unless SMS_GX_COPY_WRITEBACK=1
  (or all). Strikers' projected shadows are 80x74 A8 copies that the game reads as 80x80 I8 textures; a written-back
  copy serves only reads of its exact shape, so the shadows came from RAM: empty under Xenia (no shadows, dark
  specks) and a frame or two late on the console, at ~11 readbacks a frame. Strikers never reads a copy with the
  CPU. The game side (port patch 60) declares the shadow textures 80x74 and scales their v by 80/74.
- xenon/gx/xe_gx_render.cpp storeWriteBackBytes: SMS_XE_DUMP_WB=WxH (diagnostic) dumps every 400th write-back of
  that size (up to 12) as the copy's RGBA and the GX bytes, to game:\wbdump_N.rgba / .gx.

STR360 changes (2026-12-06):
- platform/gx/src/gx_internal.h XeHostHeapScope, used in runCommands, callDisplayList, GXInit, flushBatch, copyEfb and
  xeGxFlushCacheWrites: Strikers replaces the global operator new with its own 33 MB heap, so the core's std containers
  (texture, display list and program caches) grew inside it until the second Cup match no longer fit. While the core
  works, operator new takes system memory instead; the game's nlFree returns each block to the heap it came from.
