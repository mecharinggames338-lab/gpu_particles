#pragma once
#include <string>

// Audio reactivity backend: WASAPI loopback capture + file playback (mp3/wav/flac),
// 1024-sample mono ring buffer, Hann window, compact radix-2 FFT,
// three smoothed normalized bands (bass / mid / high) in 0..1.
namespace audio {

struct Bands {
  float bass = 0.0f;
  float mid  = 0.0f;
  float high = 0.0f;
};

bool init();
void shutdown();

// system audio capture via WASAPI loopback
bool startLoopback();
void stopLoopback();

// microphone capture (input only, never routed to speakers - no feedback)
bool startMic();
void stopMic();
bool micActive();

// play a file through the speakers; the playback stream is analyzed directly
bool startFile(const std::string& path);
void stopFile();
void pauseFile(bool pause);
bool fileActive();
bool filePaused();
std::string currentTrack();

// call once per frame: FFT over the ring buffer, smoothing, normalized 0..1 bands
Bands update(float gain);

} // namespace audio