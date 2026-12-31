// The Mbox's audio as the Linux sound server (PulseAudio, or PipeWire through its PulseAudio side) has it: the inputs
// recorded, and the output through its monitor source. The counterpart of hub/meters.h. libpulse is loaded at run time;
// without it, or without a sound server, the meters stay off and the notes say why. UI thread only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

class SoundServer {
 public:
  using Tap = std::function<void(const float* stereo, size_t frames, uint32_t rate)>;

  SoundServer();
  ~SoundServer();
  // Finds the Mbox's sink and source by its ALSA card; call about once a second. -1: no Mbox.
  void Refresh(int card, uint32_t rate_in_use);
  void SetWanted(bool inputs, bool output);
  // As EndpointMeters::Read: peaks since the last call (In 1, In 2, Out 1, Out 2), and the audio itself.
  void Read(float peaks[4], const Tap& output, const Tap& inputs);
  bool OutputsFound() const;
  bool InputsLive() const;
  std::wstring InputsNote() const;
  std::wstring OutputNote() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};
