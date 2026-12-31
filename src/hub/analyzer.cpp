#include "hub/analyzer.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kSpectrumColumns = 320;  // log-spaced bands from 20 Hz to 20 kHz

// Meter ballistics.
constexpr float kReleaseDbPerSecond = 26.0f;
constexpr float kPeakHoldSeconds = 1.5f;
constexpr float kPeakFallDbPerSecond = 20.0f;
constexpr float kClipLevel = 0.9886f;  // -0.1 dBFS

}  // namespace

void Analyzer::Select(View view, int source) {
  view_ = view;
  source_ = source;
  spectrum_ = {};
  phase_ = {};
  phase_rate_ = 0;
}

void Analyzer::Feed(const float* stereo, size_t frames, uint32_t rate) {
  if (view_ == View::Spectrum) {
    if (spectrum_.Rate() != rate) spectrum_.Reset(rate);
    spectrum_.Push(stereo, frames);
  } else if (view_ == View::Phase) {
    if (rate != phase_rate_) {
      phase_.Reset(rate);
      phase_rate_ = rate;
    }
    phase_.Push(stereo, frames);
  }
}

void Analyzer::Output(const float* stereo, size_t frames, uint32_t rate) {
  if (loudness_.Rate() != rate) loudness_.Reset(rate);
  loudness_.Process(stereo, frames);
  if (source_ == 0) Feed(stereo, frames, rate);
}

void Analyzer::Inputs(const float* stereo, size_t frames, uint32_t rate) {
  if (source_ == 1) Feed(stereo, frames, rate);
}

void Analyzer::Fill(float dt, UiModel* model) {
  LoudnessView& l = model->loudness;
  l.momentary = loudness_.Momentary();
  l.short_term = loudness_.ShortTerm();
  l.integrated = loudness_.Integrated();
  l.range = loudness_.Range();
  l.momentary_max = loudness_.MomentaryMax();
  l.short_term_max = loudness_.ShortTermMax();
  l.true_peak_max = loudness_.TruePeakMax();
  l.seconds = loudness_.Seconds();
  if (view_ == View::Loudness) {
    l.momentary_history.assign(loudness_.MomentaryHistory().begin(), loudness_.MomentaryHistory().end());
    l.short_term_history.assign(loudness_.ShortTermHistory().begin(), loudness_.ShortTermHistory().end());
  }
  if (view_ == View::Spectrum) {
    spectrum_.Update(kSpectrumColumns, smoothing_ ? 1.0 / 3.0 : 1.0 / 6.0, dt);
    model->spectrum.level = spectrum_.Level();
    model->spectrum.peak = spectrum_.Peak();
  }
  if (view_ == View::Phase) {
    model->phase.correlation = phase_.Correlation();
    model->phase.gain_db = phase_.GainDb();
    phase_.Points(&model->phase.points);
  }
}

void UpdateMeters(const float peaks[4], float dt, UiModel* model) {
  for (int i = 0; i < 4; ++i) {
    MeterView& meter = model->meters[i];
    float db = peaks[i] > 0.0f ? 20.0f * std::log10(peaks[i]) : -120.0f;
    meter.level_db = std::max(db, meter.level_db - kReleaseDbPerSecond * dt);
    if (db >= meter.peak_db) {
      meter.peak_db = db;
      meter.hold_seconds = kPeakHoldSeconds;
    } else if (meter.hold_seconds > 0.0f) {
      meter.hold_seconds -= dt;
    } else {
      meter.peak_db = std::max(meter.level_db, meter.peak_db - kPeakFallDbPerSecond * dt);
    }
    if (peaks[i] >= kClipLevel) meter.clip = true;
  }
}
