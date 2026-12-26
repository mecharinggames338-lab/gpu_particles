// Audio reactivity backend: miniaudio (WASAPI loopback + file playback),
// 1024-sample mono ring buffer, Hann window, compact radix-2 FFT,
// three smoothed normalized bands (bass / mid / high).
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#include "audio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace {

const int FFT_N = 1024;
float g_ring[FFT_N];          // last 1024 mono samples
int   g_ringPos = 0;          // write cursor
float g_smooth[3] = {0.0f, 0.0f, 0.0f};

ma_context g_ctx;
ma_device  g_loopDev = {};       // system audio capture (loopback)
ma_device  g_micDev  = {};       // microphone capture
ma_device  g_fileDev = {};       // file playback
ma_decoder g_dec = {};
bool       g_decOk = false;
bool       g_loopOn = false;
bool       g_micOn = false;
bool       g_fileOn = false;
bool       g_filePaused = false;
unsigned   g_sampleRate = 44100;
std::string g_track;

void pushSamples(const float* data, int frames, int channels){
  for (int i = 0; i < frames; i++){
    float s = 0.0f;
    for (int c = 0; c < channels; c++) s += data[(size_t)i * (size_t)channels + (size_t)c];
    g_ring[g_ringPos] = s / (float)channels;
    g_ringPos = (g_ringPos + 1) % FFT_N;
  }
}

void loopCallback(ma_device* d, void* out, const void* in, ma_uint32 frames){
  (void)out;
  // while a file is playing, its own playback callback already feeds the ring
  if (in && !g_fileOn) pushSamples((const float*)in, (int)frames, (int)d->capture.channels);
}

void micCallback(ma_device* d, void* out, const void* in, ma_uint32 frames){
  (void)out; // capture device has no output: nothing is played back, no feedback
  if (in) pushSamples((const float*)in, (int)frames, (int)d->capture.channels);
}

void fileCallback(ma_device* d, void* out, const void* in, ma_uint32 frames){
  (void)in;
  // paused: emit silence instead of decoding (device keeps running)
  if (g_filePaused){
    std::memset(out, 0, (size_t)frames * d->playback.channels * sizeof(float));
    return;
  }
  ma_uint64 written = 0;
  if (ma_decoder_read_pcm_frames(&g_dec, out, frames, &written) != MA_SUCCESS) written = 0;
  if (written > 0) pushSamples((const float*)out, (int)written, (int)d->playback.channels);
  if (written < frames) ma_device_stop(d);  // end of track
}

// compact iterative radix-2 FFT, in-place
void fft(float* re, float* im){
  for (int i = 1, j = 0; i < FFT_N; i++){
    int bit = FFT_N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j){ std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
  }
  for (int len = 2; len <= FFT_N; len <<= 1){
    const float ang = 6.283185307179586f / (float)len;
    const float wr = std::cos(ang), wi = std::sin(ang);
    for (int i = 0; i < FFT_N; i += len){
      float cr = 1.0f, ci = 0.0f;
      for (int k = 0; k < len / 2; k++){
        const int a = i + k, b = a + len / 2;
        const float tr = re[b] * cr - im[b] * ci;
        const float ti = re[b] * ci + im[b] * cr;
        re[b] = re[a] - tr; im[b] = im[a] - ti;
        re[a] += tr;        im[a] += ti;
        const float nr = cr * wr - ci * wi;
        ci = cr * wi + ci * wr; cr = nr;
      }
    }
  }
}

} // namespace

namespace audio {

bool init(){
  ma_result r = ma_context_init(nullptr, 0, nullptr, &g_ctx);
  if (r != MA_SUCCESS){
    fprintf(stderr, "[audio] context init failed: %s\n", ma_result_description(r));
    return false;
  }
  printf("[audio] miniaudio context OK\n");
  return true;
}

void shutdown(){
  stopFile();
  stopMic();
  stopLoopback();
  ma_context_uninit(&g_ctx);
}

bool startLoopback(){
  if (g_loopOn) return true;
  ma_device_config cfg = ma_device_config_init(ma_device_type_loopback);
  cfg.capture.format = ma_format_f32;
  cfg.capture.channels = 2;
  cfg.sampleRate = 0;  // shared device rate
  cfg.dataCallback = loopCallback;
  ma_result r = ma_device_init(&g_ctx, &cfg, &g_loopDev);
  if (r != MA_SUCCESS){
    fprintf(stderr, "[audio] WASAPI loopback init failed: %s\n", ma_result_description(r));
    return false;
  }
  g_sampleRate = g_loopDev.sampleRate;
  ma_device_start(&g_loopDev);
  g_loopOn = true;
  printf("[audio] loopback started (%u Hz)\n", g_sampleRate);
  return true;
}

void stopLoopback(){
  if (!g_loopOn) return;
  ma_device_uninit(&g_loopDev);
  g_loopOn = false;
}

bool startMic(){
  if (g_micOn) return true;
  // fallback chain: 48 kHz or native rate, stereo (downmixed) or mono
  const ma_uint32 rates[] = { 48000, 0 };
  const ma_uint32 chans[] = { 2, 1 };
  for (ma_uint32 r : rates){
    for (ma_uint32 c : chans){
      ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
      cfg.capture.format = ma_format_f32;
      cfg.capture.channels = c;
      cfg.sampleRate = r;
      cfg.dataCallback = micCallback;
      const ma_result res = ma_device_init(&g_ctx, &cfg, &g_micDev);
      if (res == MA_SUCCESS){
        g_sampleRate = g_micDev.sampleRate;
        ma_device_start(&g_micDev);
        g_micOn = true;
        printf("[audio] microphone started (%u Hz, %u ch)\n", g_sampleRate, c);
        return true;
      }
      fprintf(stderr, "[audio] mic init failed (rate=%u ch=%u): %s\n",
              r, c, ma_result_description(res));
    }
  }
  fprintf(stderr, "[audio] microphone unavailable or busy - audio reactive off\n");
  return false;
}

void stopMic(){
  if (!g_micOn) return;
  ma_device_uninit(&g_micDev);
  g_micOn = false;
}

bool micActive(){ return g_micOn; }

bool startFile(const std::string& path){
  stopFile();
  ma_result r = ma_decoder_init_file(path.c_str(), nullptr, &g_dec);
  if (r != MA_SUCCESS){
    fprintf(stderr, "[audio] decoder init failed: %s\n", ma_result_description(r));
    return false;
  }
  g_decOk = true;
  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = 0;
  cfg.dataCallback = fileCallback;
  r = ma_device_init(&g_ctx, &cfg, &g_fileDev);
  if (r != MA_SUCCESS){
    fprintf(stderr, "[audio] playback device init failed: %s\n", ma_result_description(r));
    ma_decoder_uninit(&g_dec); g_decOk = false;
    return false;
  }
  g_sampleRate = g_fileDev.sampleRate;
  ma_device_start(&g_fileDev);
  g_fileOn = true; g_filePaused = false;
  const size_t slash = path.find_last_of("/\\");
  g_track = (slash == std::string::npos) ? path : path.substr(slash + 1);
  printf("[audio] playing file: %s (%u Hz)\n", g_track.c_str(), g_sampleRate);
  return true;
}

void stopFile(){
  if (g_fileOn) ma_device_uninit(&g_fileDev);
  if (g_decOk){ ma_decoder_uninit(&g_dec); g_decOk = false; }
  g_fileOn = false; g_filePaused = false;
}

void pauseFile(bool pause){
  if (!g_fileOn) return;
  g_filePaused = pause;
}

bool fileActive(){ return g_fileOn; }
bool filePaused(){ return g_filePaused; }
std::string currentTrack(){ return g_track; }

Bands update(float gain){
  Bands b{};
  if (!g_loopOn && !g_micOn && !g_fileOn) return b;

  // Hann window over the last 1024 samples, then FFT
  static float re[FFT_N], im[FFT_N];
  for (int i = 0; i < FFT_N; i++){
    const float w = 0.5f * (1.0f - std::cos(6.283185307179586f * (float)i / (float)(FFT_N - 1)));
    re[i] = g_ring[(size_t)(g_ringPos + i) % FFT_N] * w;
    im[i] = 0.0f;
  }
  fft(re, im);

  float eB = 0, eM = 0, eH = 0; int nB = 0, nM = 0, nH = 0;
  const float sr = (float)g_sampleRate;
  for (int k = 1; k < FFT_N / 2; k++){
    const float f = (float)k * sr / (float)FFT_N;
    const float m = std::sqrt(re[k] * re[k] + im[k] * im[k]) * (2.0f / FFT_N);
    if (f < 150.0f){ eB += m * m; nB++; }
    else if (f < 2000.0f){ eM += m * m; nM++; }
    else if (f <= 16000.0f){ eH += m * m; nH++; }
  }
  const float tB = nB ? std::sqrt(eB / nB) : 0.0f;
  const float tM = nM ? std::sqrt(eM / nM) : 0.0f;
  const float tH = nH ? std::sqrt(eH / nH) : 0.0f;

  // fast attack, smooth decay
  auto smooth = [](float& cur, float target){
    cur = (target > cur) ? cur + (target - cur) * 0.5f : cur * 0.92f;
  };
  smooth(g_smooth[0], (std::min)(1.0f, tB * gain * 3.0f));
  smooth(g_smooth[1], (std::min)(1.0f, tM * gain * 3.0f));
  smooth(g_smooth[2], (std::min)(1.0f, tH * gain * 3.0f));
  b.bass = g_smooth[0]; b.mid = g_smooth[1]; b.high = g_smooth[2];
  return b;
}

} // namespace audio