// The layout of the hub's window, on any Canvas (ui/canvas.h). Everything is in device-independent pixels.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ui/canvas.h"

// The ASIO driver's buffer sizes that the hub offers: whole milliseconds at 48 kHz, as the driver needs (multiples
// of 48 from 144 to 1920, src/asio/engine.h).
inline constexpr int kDriverBufferChoices[5] = {144, 192, 240, 288, 480};

struct MeterView {
  float level_db = -120.0f;  // falls back at a fixed rate after peaks
  float peak_db = -120.0f;   // peak-hold line
  float hold_seconds = 0.0f;
  bool clip = false;
};

enum class View { Levels, Loudness, Spectrum, Phase };

// Analysis values, -infinity (or NaN for the correlation) where there's nothing to show.
struct LoudnessView {
  double momentary = 0, short_term = 0, integrated = 0, range = 0;
  double momentary_max = 0, short_term_max = 0, true_peak_max = 0;
  double seconds = 0;                     // measured since the last reset
  std::vector<float> momentary_history;  // LUFS every 100 ms, oldest first, up to a minute
  std::vector<float> short_term_history;
};

struct SpectrumView {
  std::vector<float> level, peak;  // dB per column, log-spaced from 20 Hz to 20 kHz
};

struct PhaseView {
  double correlation = 0;
  double gain_db = 0;          // the goniometer's automatic gain
  std::vector<float> points;   // x, y pairs, oldest first, about -1..1
};

struct UiModel {
  std::wstring subtitle;
  std::wstring status;   // first pill
  int status_kind = 0;   // 0 neutral, 1 good (accent dot), 2 attention (amber dot)
  std::wstring rate;     // second pill: the Mbox's sample rate; empty hides it
  int rate_kind = 0;     // 0 neutral, 2 attention (Windows' playback and recording rates differ)
  std::wstring update;   // pill offering a new release from GitHub; empty hides it
  bool side_open = false;       // the settings cog's side column: firmware, dropout log, DAW, startup
  bool side_attention = false;  // something there needs a look (amber dot on the cog while it's closed)
  MeterView meters[4];   // In 1, In 2, Out 1, Out 2
  bool inputs_live = false;
  bool outputs_live = false;
  std::wstring meters_note;  // why some meters are off
  std::wstring tile_value[4];
  std::wstring tile_sub[4];
  bool tile_attention[4] = {};
  std::wstring reset_label;    // the converter reset's button beside the main panel's controls; empty hides it
  bool reset_enabled = false;

  // Firmware card
  std::wstring fw_installed;   // badge, e.g. "v0.22 installed"; empty hides it
  std::wstring fw_image;       // chosen image's file name
  std::wstring fw_image_info;  // its version and size, or what's wrong with it
  bool fw_image_ok = false;
  bool fw_can_install = false;
  bool fw_busy = false;
  float fw_progress = 0.0f;    // 0..1 while busy
  std::wstring fw_note;        // progress text, or advice
  int fw_note_kind = 0;        // 0 neutral, 2 attention (amber), 3 error (red)

  // Dropout log card
  std::vector<std::wstring> log_times;  // newest first
  std::vector<std::wstring> log_texts;
  std::wstring log_empty;
  std::wstring log_footer;

  // Analysis views (the main panel's other tabs)
  View view = View::Levels;
  int source = 0;     // spectrum and phase: 0 the output, 1 inputs 1/2
  int smoothing = 0;  // spectrum: 0 1/6 octave, 1 1/3 octave
  std::wstring analysis_note;
  LoudnessView loudness;
  SpectrumView spectrum;
  PhaseView phase;

  // DAW (ASIO) card
  bool show_daw = true;              // Windows only
  std::wstring daw_badge;            // "Installed", "Not installed", ...
  std::wstring daw_action;           // a button in the badge's place: "Install", "Update", "Repair"
  bool daw_action_enabled = true;    // false while an install runs
  bool daw_remove = false;           // a Remove button at the end of the installed driver's path
  std::wstring daw_path;             // the driver's DLL, or how to install it
  bool daw_path_attention = false;
  int daw_buffer = -1;               // the driver's preferred size, as an index into kDriverBufferChoices; -1 none
  std::wstring daw_caption;
  std::wstring daw_session;          // the last open, from the driver's log: one line
  std::wstring daw_session_detail;   // up to two more
  bool daw_session_attention = false;
  std::wstring daw_reminder;         // that the input meters block the driver
  bool daw_reminder_attention = false;

  std::wstring startup_label = L"Start with Windows";
  bool startup = false;
  std::wstring startup_note;
};

enum class Hit {
  None,
  ResetClips,
  ChooseImage,
  Install,
  OpenLog,
  Startup,
  Buffer0,  // the driver's buffer sizes, in kDriverBufferChoices order
  Buffer1,
  Buffer2,
  Buffer3,
  Buffer4,
  ViewLevels,  // the four tabs, in View order
  ViewLoudness,
  ViewSpectrum,
  ViewPhase,
  ResetLoudness,
  ResetConverters,
  SourceOutput,
  SourceInputs,
  Smoothing6,
  Smoothing3,
  Settings,  // the cog: shows or hides the side column
  Update,    // the header's update pill
  DawAction,
  DawRemove,
  Count
};

class Ui {
 public:
  void Draw(Canvas& canvas, const UiModel& model, Hit hover);
  Hit HitTest(PointF at) const;  // against the last Draw

  // Smallest client size (in DIPs) at which the layout fits, with the side column open or closed.
  static constexpr float MinWidth(bool side_open) { return side_open ? 940.0f : 640.0f; }
  static constexpr float MinHeight(bool side_open, bool daw = true) { return side_open && daw ? 850.0f : 560.0f; }
  // What the side column adds to the width: the column and the gap before it.
  static constexpr float kSideWidth = 356.0f;

 private:
  void DrawMain(const UiModel& m, Hit hover, RectF panel);
  void DrawMeters(const UiModel& m, RectF area);
  void DrawLoudness(const UiModel& m, RectF area);
  void DrawSpectrum(const UiModel& m, Hit hover, RectF area);
  void DrawPhase(const UiModel& m, RectF area);
  // A row of options in a track; the selected one filled. Returns the control's width.
  float Segmented(float x, float y, float height, const wchar_t* const* labels, int count, int selected, Hit first,
                  Hit hover, Font format, bool right_aligned = false);
  float DrawFirmware(const UiModel& m, Hit hover, float top, float cl, float cr);
  void DrawLog(const UiModel& m, Hit hover, RectF card);
  float DrawDaw(const UiModel& m, Hit hover, float top, float cl, float cr);
  void DrawStartup(const UiModel& m, Hit hover, RectF card);

  void Text(const std::wstring& text, Font font, RectF rect, uint32_t color, Align align = Align::Left) {
    canvas_->Text(text, font, rect, color, align);
  }
  float TextWidth(const std::wstring& text, Font font) { return canvas_->TextWidth(text, font); }
  void Fill(RectF rect, uint32_t color, float radius = 0.0f) { canvas_->Fill(rect, color, radius); }
  void Stroke(RectF rect, uint32_t color, float radius = 0.0f, float width = 1.0f) {
    canvas_->Stroke(rect, color, radius, width);
  }
  void Line(float x0, float y0, float x1, float y1, uint32_t color, float width = 1.0f) {
    canvas_->Line({x0, y0}, {x1, y1}, color, width);
  }
  void Circle(float cx, float cy, float r, uint32_t color) { canvas_->Circle({cx, cy}, r, color); }
  void Polyline(const std::vector<PointF>& points, uint32_t color, float width, float opacity = 1.0f,
                float fill_to = -1.0f) {
    canvas_->Polyline(points, color, width, opacity, fill_to);
  }
  void Button(RectF rect, const std::wstring& text, bool hover, bool enabled = true, bool primary = false) {
    DrawButton(*canvas_, rect, text, hover, enabled, primary);
  }
  void Card(RectF rect) { DrawCard(*canvas_, rect); }

  float Pill(float right, float y, const std::wstring& text, uint32_t dot, bool mono);  // returns its left edge
  void Badge(float right, float top, const std::wstring& text, bool attention = false);
  void Toggle(RectF rect, bool on, bool hover);
  void Gear(float cx, float cy, uint32_t color, uint32_t hole);
  // A compact button ending at `right` (like "Open log"); returns its rectangle.
  RectF SmallButton(float right, float top, const std::wstring& text, bool hover, bool primary = false,
                          bool enabled = true, float height = 28.0f);
  void Meter(float x, float top, float bar_height, const MeterView& meter, const wchar_t* label, bool live);
  void SetHit(Hit hit, RectF rect) { hit_[static_cast<int>(hit)] = rect; }

  Canvas* canvas_ = nullptr;  // during Draw

  // Hit areas from the last paint.
  RectF hit_[static_cast<int>(Hit::Count)] = {};
};
