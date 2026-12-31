// Runs the analysis (hub/analysis.h) on the audio the meters deliver and puts it in the window's model: loudness from
// the output always, the spectrum and phase meter only while their view is chosen.
#pragma once

#include <cstddef>
#include <cstdint>

#include "hub/analysis.h"
#include "hub/ui.h"

class Analyzer {
 public:
  void Select(View view, int source);  // source: 0 output, 1 inputs. Starts the spectrum and phase meter over
  void SetSmoothing(int smoothing) { smoothing_ = smoothing; }  // 0 1/6 octave, 1 1/3 octave
  void ResetLoudness() { loudness_.ResetMeasurement(); }
  void Output(const float* stereo, size_t frames, uint32_t rate);
  void Inputs(const float* stereo, size_t frames, uint32_t rate);
  void Fill(float dt, UiModel* model);

 private:
  void Feed(const float* stereo, size_t frames, uint32_t rate);

  View view_ = View::Levels;
  int source_ = 0, smoothing_ = 0;
  LoudnessMeter loudness_;
  SpectrumAnalyzer spectrum_;
  PhaseMeter phase_;
  uint32_t phase_rate_ = 0;  // the rate phase_ was reset for; 0 before its first audio
};

// Moves the level meters towards new peaks (0..1: In 1, In 2, Out 1, Out 2), with their release, hold and clip lights.
void UpdateMeters(const float peaks[4], float dt, UiModel* model);
