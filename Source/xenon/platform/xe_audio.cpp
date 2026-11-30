// Saída de áudio do Xbox 360 para o MusyX (no lugar do audio_out.cpp/SDL do port de PC): uma voz XAudio2, PCM 16 bits
// estéreo a 32 kHz, big-endian como o Xenon escreve (técnica do audio360.cpp do LuigisMansion-X360 e do xe_audio.cpp
// do Sunshine 360). Uma FIFO de quadros entre o jogo e o XAudio2: o callback do XAudio2 consome; a bomba
// (PortAudioUpdate) produz tiques de 5 ms do MusyX (salPortNextBuffer) até a FIFO ter a folga desejada.
// A bomba roda como interrupção na thread do jogo (xe_irq_run), como o DMA do AI no GameCube: com as interrupções
// desligadas pelo MusyX (seções críticas) ela espera, e durante as esperas de disco a música continua.
#include <xtl.h>
#include <xaudio2.h>
#include <string.h>
#include "xe_platform.h"
#include "port/audio.h"  // assinaturas do port de PC (Source/thirdparty/strikers_pc_audio)

extern "C" {
void xe_irq_set_periodic(void (*fn)(void));
void* salPortNextBuffer(void);
unsigned int salPortBufferBytes(void);
}

namespace
{
const int kRate = 32000;
const int kBuffers = 4, kFrames = 256;  // 4 x 8 ms no XAudio2
const unsigned kFifo = 8192;            // quadros (256 ms), potência de 2
const unsigned kTargetFrames = 8 * 160; // 8 tiques de 5 ms à frente (40 ms): folga para um quadro perdido a 30 fps
const int kMaxTicksPerPump = 24;        // teto de recuperação: uma travada longa não acelera o sequenciador

IXAudio2* s_xa = NULL;
IXAudio2SourceVoice* s_voice = NULL;
short s_pcm[kBuffers][kFrames * 2];
short s_fifo[kFifo * 2];
volatile unsigned s_rd = 0, s_wr = 0;  // contadores de quadros (produtor: jogo; consumidor: XAudio2)
volatile unsigned s_underruns = 0;
unsigned long s_ticks = 0;
bool s_started = false;
double s_pumpMs = 0, s_pumpMaxMs = 0;
unsigned long s_pumps = 0;

void fill(short* out, int frames)
{
    unsigned rd = s_rd;
    const unsigned avail = s_wr - rd;
    MemoryBarrier();
    int n = (int)(avail < (unsigned)frames ? avail : (unsigned)frames);
    for (int i = 0; i < n; i++, rd++)
    {
        const unsigned k = (rd & (kFifo - 1)) * 2;
        out[i * 2] = s_fifo[k];
        out[i * 2 + 1] = s_fifo[k + 1];
    }
    if (n < frames)
    {
        if (s_started && s_ticks)
            s_underruns++;
        memset(out + n * 2, 0, (frames - n) * 4);
    }
    MemoryBarrier();
    s_rd = rd;
}

void submit(int i)
{
    fill(s_pcm[i], kFrames);
    XAUDIO2_BUFFER b = {0};
    b.AudioBytes = sizeof s_pcm[i];
    b.pAudioData = (const BYTE*)s_pcm[i];
    b.pContext = (void*)(INT_PTR)i;
    s_voice->SubmitSourceBuffer(&b);
}

struct Callback : IXAudio2VoiceCallback
{
    void STDMETHODCALLTYPE OnBufferEnd(void* ctx) { submit((int)(INT_PTR)ctx); }
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() {}
    void STDMETHODCALLTYPE OnStreamEnd() {}
    void STDMETHODCALLTYPE OnBufferStart(void*) {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) {}
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) {}
} s_callback;

void push(const short* lr, unsigned frames)
{
    unsigned wr = s_wr;
    const unsigned room = kFifo - (wr - s_rd);
    if (frames > room)
        frames = room;
    for (unsigned i = 0; i < frames; i++, wr++)
    {
        const unsigned k = (wr & (kFifo - 1)) * 2;
        s_fifo[k] = lr[i * 2];
        s_fifo[k + 1] = lr[i * 2 + 1];
    }
    MemoryBarrier();
    s_wr = wr;
}

// Interrupção de áudio (xe_irq_run): produz tiques até a folga.
void pump_irq(void)
{
    if (!s_started)
        return;
    const unsigned queued = s_wr - s_rd;
    if (queued >= kTargetFrames)
        return;
    const unsigned bytes = salPortBufferBytes();
    if (!bytes)
        return;
    const unsigned framesPerTick = bytes / 4;
    int want = (int)((kTargetFrames - queued + framesPerTick - 1) / framesPerTick);
    if (want > kMaxTicksPerPump)
        want = kMaxTicksPerPump;
    const unsigned long long t0 = xe_sys_qpc();
    for (int i = 0; i < want; i++)
    {
        void* pcm = salPortNextBuffer();
        if (!pcm)
            break;
        push((const short*)pcm, framesPerTick);
        s_ticks++;
    }
    const double ms = (double)(xe_sys_qpc() - t0) * 1000.0 / (double)xe_sys_qpf();
    s_pumps++;
    s_pumpMs += ms;
    if (ms > s_pumpMaxMs)
        s_pumpMaxMs = ms;
    if ((s_pumps % 3600) == 0)
    {
        xe_log("[audio] %lu tiques, %u faltas de dados, bomba media %.2f ms, max %.2f ms", s_ticks, s_underruns,
               s_pumpMs / (double)s_pumps, s_pumpMaxMs);
        s_pumpMaxMs = 0;
    }
}
}  // namespace

extern "C" {

void (*xe_audio_irq)(void) = NULL;  // chamado por xe_irq_run (xe_os.cpp)
unsigned xe_audio_ticks(void) { return (unsigned)s_ticks; }  // pulso de diagnóstico

int PortAudioStart(void)
{
    if (s_voice)
        return 1;
    IXAudio2MasteringVoice* master = NULL;
    HRESULT h = XAudio2Create(&s_xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (SUCCEEDED(h))
        h = s_xa->CreateMasteringVoice(&master);
    WAVEFORMATEX wf = {0};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = kRate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = kRate * 4;
    if (SUCCEEDED(h))
        h = s_xa->CreateSourceVoice(&s_voice, &wf, 0, XAUDIO2_DEFAULT_FREQ_RATIO, &s_callback);
    if (FAILED(h))
    {
        xe_log("[audio] XAudio2 falhou: %08X (sem som)", (unsigned)h);
        s_voice = NULL;
        return 0;
    }
    for (int i = 0; i < kBuffers; i++)
        submit(i);
    s_voice->Start(0);
    s_started = true;
    xe_audio_irq = pump_irq;
    xe_irq_set_periodic(pump_irq);  // a thread de interrupções chama a bomba a cada volta (xe_sys.cpp)
    xe_log("[audio] XAudio2: %d Hz, %d buffers de %d quadros, folga %u quadros", kRate, kBuffers, kFrames,
           kTargetFrames);
    return 1;
}

void PortAudioStop(void)
{
    xe_audio_irq = NULL;
    xe_irq_set_periodic(NULL);
    s_started = false;
    if (s_voice)
    {
        s_voice->Stop(0);
        s_voice->DestroyVoice();
        s_voice = NULL;
    }
    xe_log("[audio] parado: %lu tiques, %u faltas de dados", s_ticks, s_underruns);
}

void PortAudioUpdate(void) { pump_irq(); }
int PortAudioDeviceOpen(void) { return s_voice ? 1 : 0; }

void PortAudioStats(unsigned long* outBuffers, unsigned long* outUnderruns, int* outEverNonSilent)
{
    if (outBuffers)
        *outBuffers = s_ticks;
    if (outUnderruns)
        *outUnderruns = s_underruns;
    if (outEverNonSilent)
        *outEverNonSilent = s_ticks ? 1 : 0;
}

void PortAudioUpdateCost(unsigned long* calls, double* meanMs, double* maxMs, unsigned long* over2ms)
{
    if (calls)
        *calls = s_pumps;
    if (meanMs)
        *meanMs = s_pumps ? s_pumpMs / (double)s_pumps : 0.0;
    if (maxMs)
        *maxMs = s_pumpMaxMs;
    if (over2ms)
        *over2ms = 0;
}

}  // extern "C"
