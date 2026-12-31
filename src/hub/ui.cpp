#include "hub/ui.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

#include "hub/analysis.h"

namespace {

constexpr float kPad = 24.0f;
constexpr float kGap = 16.0f;
constexpr float kRightWidth = 340.0f;  // the side column
static_assert(kRightWidth + kGap == Ui::kSideWidth);
constexpr float kMeterRangeDb = 60.0f;
constexpr float kMeterWidth = 64.0f;
constexpr float kBarWidth = 22.0f;
constexpr float kDawHeight = 302.0f;

const wchar_t* const kTileLabels[4] = {L"Clock lock", L"Dropouts", L"Packet gaps", L"Playback stream"};

RectF Rect(float l, float t, float r, float b) { return {l, t, r, b}; }

}  // namespace

float Ui::Pill(float right, float y, const std::wstring& text, uint32_t dot, bool mono) {
  Font format = mono ? Font::Mono : Font::Body;
  float width = TextWidth(text, format) + 24.0f + (dot ? 16.0f : 0.0f);
  RectF r = Rect(right - width, y, right, y + 30.0f);
  Fill(r, kPanel, 15.0f);
  Stroke(r, kBorder, 15.0f);
  float x = r.left + 12.0f;
  if (dot) {
    Circle(x + 4.0f, y + 15.0f, 4.0f, dot);
    x += 16.0f;
  }
  Text(text, format, Rect(x, y + 6.0f, r.right, y + 26.0f), kText);
  return r.left;
}

// A small cog: eight teeth around a disc with a hole in the button's colour.
void Ui::Gear(float cx, float cy, uint32_t color, uint32_t hole) {
  for (int i = 0; i < 8; ++i) {
    const float a = i * 3.14159265f / 4.0f, c = std::cos(a), s = std::sin(a);
    Line(cx + 4.5f * c, cy + 4.5f * s, cx + 8.0f * c, cy + 8.0f * s, color, 3.0f);
  }
  Circle(cx, cy, 5.8f, color);
  Circle(cx, cy, 2.4f, hole);
}

void Ui::Toggle(RectF rect, bool on, bool hover) {
  // rect is the 44x24 track
  Fill(rect, on ? kAccent : (hover ? 0x3D4148 : kControl), 12.0f);
  float cx = on ? rect.right - 12.0f : rect.left + 12.0f;
  Circle(cx, (rect.top + rect.bottom) / 2.0f, 9.0f, kText);
}

void Ui::Badge(float right, float top, const std::wstring& text, bool attention) {
  float width = TextWidth(text, Font::Small) + 20.0f;
  RectF badge = Rect(right - width, top, right, top + 24.0f);
  Stroke(badge, kControl, 12.0f);
  Text(text, Font::Small, Rect(badge.left, top + 4.0f, badge.right, top + 22.0f), attention ? kAmber : kSecondary,
       Align::Center);
}

RectF Ui::SmallButton(float right, float top, const std::wstring& text, bool hover, bool primary, bool enabled,
                            float height) {
  const float w = TextWidth(text, Font::Small) + 24.0f;
  RectF button = Rect(right - w, top, right, top + height);
  uint32_t color = kText;
  if (!enabled) {
    Stroke(button, kBorder, 6.0f);
    color = kTertiary;
  } else if (primary) {
    Fill(button, hover ? 0x5BDCC5 : kAccent, 6.0f);
    color = kBg;
  } else {
    if (hover) Fill(button, kHover, 6.0f);
    Stroke(button, kControl, 6.0f);
  }
  const float text_top = top + (height - 18.0f) / 2.0f;
  Text(text, Font::Small, Rect(button.left, text_top, button.right, text_top + 18.0f), color, Align::Center);
  return button;
}

// One vertical meter column: clip light, peak readout, bar, label.
void Ui::Meter(float x, float top, float bar_height, const MeterView& meter, const wchar_t* label, bool live) {
  float cx = x + kMeterWidth / 2.0f;
  Fill(Rect(cx - kBarWidth / 2.0f, top, cx + kBarWidth / 2.0f, top + 5.0f), meter.clip ? kRed : kBorder, 2.0f);

  wchar_t readout[16];
  if (!live || meter.peak_db <= -kMeterRangeDb + 0.5f) {
    Print(readout, L"%ls", live ? L"\x2212\x221E" : L"\x2014");
  } else {
    Print(readout, L"%.1f", meter.peak_db);
    if (readout[0] == L'-') readout[0] = L'\x2212';
  }
  Text(readout, Font::Mono, Rect(x - 8.0f, top + 10.0f, x + kMeterWidth + 8.0f, top + 28.0f),
       meter.clip ? kRed : kSecondary, Align::Center);

  float bar_top = top + 33.0f;
  float bar_bottom = bar_top + bar_height;
  RectF bar = Rect(cx - kBarWidth / 2.0f, bar_top, cx + kBarWidth / 2.0f, bar_bottom);
  Fill(bar, kTrack, 4.0f);

  auto y_of = [&](float db) {
    float fraction = std::clamp((db + kMeterRangeDb) / kMeterRangeDb, 0.0f, 1.0f);
    return bar_bottom - fraction * bar_height;
  };
  if (live && meter.level_db > -kMeterRangeDb) {
    float level = y_of(meter.level_db);
    float amber = y_of(-12.0f), red = y_of(-3.0f);
    float l = bar.left + 1.0f, r = bar.right - 1.0f;
    Fill(Rect(l, std::max(level, amber), r, bar_bottom - 1.0f), kAccent);
    if (level < amber) Fill(Rect(l, std::max(level, red), r, amber), kAmber);
    if (level < red) Fill(Rect(l, level, r, red), kRed);
  }
  if (live && meter.peak_db > -kMeterRangeDb) {
    float y = y_of(meter.peak_db);
    Fill(Rect(bar.left + 1.0f, y, bar.right - 1.0f, y + 2.0f), kText);
  }
  Stroke(bar, kBorder, 4.0f);
  Text(label, Font::Small, Rect(x - 8.0f, bar_bottom + 8.0f, x + kMeterWidth + 8.0f, bar_bottom + 26.0f), kSecondary,
       Align::Center);
}

void Ui::Draw(Canvas& canvas, const UiModel& m, Hit hover) {
  canvas_ = &canvas;
  canvas.Clear(kBg);
  const PointF size = canvas.Size();
  const float W = std::max(size.x, MinWidth(m.side_open));
  const float H = std::max(size.y, MinHeight(m.side_open, m.show_daw));
  for (auto& r : hit_) r = Rect(0, 0, 0, 0);

  // ---- Header
  {
    float x = kPad, y = kPad;
    DrawMbox(canvas, x, y);

    // The settings cog opens the side column; filled while it's open.
    RectF cog = Rect(W - kPad - 30.0f, y + 12.0f, W - kPad, y + 42.0f);
    uint32_t fill = m.side_open ? kControl : hover == Hit::Settings ? kHover : kPanel;
    Fill(cog, fill, 15.0f);
    Stroke(cog, m.side_open ? kControl : kBorder, 15.0f);
    Gear((cog.left + cog.right) / 2.0f, (cog.top + cog.bottom) / 2.0f, m.side_open ? kText : kSecondary, fill);
    if (m.side_attention && !m.side_open) Circle(cog.right - 4.0f, cog.top + 4.0f, 4.0f, kAmber);
    SetHit(Hit::Settings, cog);

    float right = cog.left - 8.0f;
    if (!m.rate.empty()) right = Pill(right, y + 12.0f, m.rate, m.rate_kind == 2 ? kAmber : 0, true) - 8.0f;
    if (!m.update.empty()) {
      const float left = Pill(right, y + 12.0f, m.update, kAccent, false);
      const RectF pill = Rect(left, y + 12.0f, right, y + 42.0f);
      Stroke(pill, hover == Hit::Update ? kAccent : kControl, 15.0f);
      SetHit(Hit::Update, pill);
      right = left - 8.0f;
    }
    uint32_t dot = m.status_kind == 1 ? kAccent : m.status_kind == 2 ? kAmber : kTertiary;
    const float pills_left = Pill(right, y + 12.0f, m.status, dot, false);

    Text(L"Mbox 2 Mini", Font::Title, Rect(x + 54.0f, y + 2.0f, pills_left - 16.0f, y + 32.0f), kText);
    Text(m.subtitle, Font::Trimmed, Rect(x + 54.0f, y + 33.0f, pills_left - 16.0f, y + 52.0f), kSecondary);
  }

  const float content_top = kPad + 72.0f;
  const float bottom = H - kPad;
  if (!m.side_open) {
    DrawMain(m, hover, Rect(kPad, content_top, W - kPad, bottom));
    return;
  }
  const float right_left = W - kPad - kRightWidth;
  DrawMain(m, hover, Rect(kPad, content_top, right_left - kGap, bottom));

  // ---- Side column: firmware on top; the dropout log gets the space above the DAW and startup cards.
  const float cl = right_left, cr = W - kPad;
  constexpr float kStartupHeight = 72.0f;
  const float startup_top = bottom - kStartupHeight;
  const float daw_top = m.show_daw ? startup_top - kGap - kDawHeight : startup_top;
  const float log_top = DrawFirmware(m, hover, content_top, cl, cr) + kGap;
  DrawLog(m, hover, Rect(cl, log_top, cr, std::max(log_top + 100.0f, daw_top - kGap)));
  if (m.show_daw) DrawDaw(m, hover, daw_top, cl, cr);
  DrawStartup(m, hover, Rect(cl, startup_top, cr, bottom));
}

float Ui::Segmented(float x, float y, float height, const wchar_t* const* labels, int count, int selected, Hit first,
                    Hit hover, Font format, bool right_aligned) {
  float widths[8] = {};
  float total = 6.0f;
  for (int i = 0; i < count && i < 8; ++i) {
    widths[i] = TextWidth(labels[i], format) + 24.0f;
    total += widths[i];
  }
  if (right_aligned) x -= total;
  RectF track = Rect(x, y, x + total, y + height);
  Fill(track, kBg, 8.0f);
  Stroke(track, kControl, 8.0f);
  float sx = x + 3.0f;
  const float text_height = format == Font::Small ? 16.0f : 17.0f;
  for (int i = 0; i < count && i < 8; ++i) {
    RectF seg = Rect(sx, y + 3.0f, sx + widths[i], y + height - 3.0f);
    Hit h = static_cast<Hit>(static_cast<int>(first) + i);
    if (i == selected) {
      Fill(seg, kControl, 6.0f);
    } else if (hover == h) {
      Fill(seg, kHover, 6.0f);
    }
    Text(labels[i], format, Rect(seg.left, y + (height - text_height) / 2.0f - 1.0f, seg.right, y + height),
         i == selected ? kText : kSecondary, Align::Center);
    SetHit(h, seg);
    sx += widths[i];
  }
  return total;
}

namespace {

// "-18.3" with a real minus sign, or an em dash when there's no value.
std::wstring Number(double value, const wchar_t* format = L"%.1f") {
  if (!std::isfinite(value)) return L"\x2014";
  wchar_t text[32];
  Print(text, format, value);
  std::wstring s = text;
  if (!s.empty() && s[0] == L'-') s[0] = L'\x2212';
  if (s == L"\x2212" L"0.0") s = L"0.0";
  return s;
}

}  // namespace

void Ui::DrawMain(const UiModel& m, Hit hover, RectF panel) {
  Card(panel);
  const float x = panel.left + 20.0f, right = panel.right - 20.0f;
  static const wchar_t* const kTabs[] = {L"Levels", L"Loudness", L"Spectrum", L"Phase"};
  const float tabs_right = x + Segmented(x, panel.top + 14.0f, 34.0f, kTabs, 4, static_cast<int>(m.view),
                                         Hit::ViewLevels, hover, Font::Body);

  float controls_left;
  if (m.view == View::Levels || m.view == View::Loudness) {
    std::wstring label = m.view == View::Levels ? L"Reset clip lights" : L"Reset";
    Hit hit = m.view == View::Levels ? Hit::ResetClips : Hit::ResetLoudness;
    float bw = TextWidth(label, Font::Body) + 28.0f;
    RectF button = Rect(right - bw, panel.top + 14.0f, right, panel.top + 48.0f);
    Button(button, label, hover == hit);
    SetHit(hit, button);
    controls_left = button.left;
  } else {
    static const wchar_t* const kSources[] = {L"Output", L"In 1/2"};
    controls_left = right - Segmented(right, panel.top + 14.0f, 34.0f, kSources, 2, m.source, Hit::SourceOutput,
                                      hover, Font::Body, true);
  }
  // The converter reset, where it fits between the tabs and the view's own control.
  if (!m.reset_label.empty()) {
    const float bw = TextWidth(m.reset_label, Font::Body) + 28.0f;
    const float br = controls_left - 8.0f;
    const RectF button = Rect(br - bw, panel.top + 14.0f, br, panel.top + 48.0f);
    if (button.left >= tabs_right + 12.0f) {
      Button(button, m.reset_label, hover == Hit::ResetConverters, m.reset_enabled);
      if (m.reset_enabled) SetHit(Hit::ResetConverters, button);
    }
  }

  const float tiles_top = panel.bottom - 20.0f - 78.0f;
  RectF area = Rect(x, panel.top + 62.0f, right, tiles_top - 16.0f);
  switch (m.view) {
    case View::Levels:
      DrawMeters(m, area);
      break;
    case View::Loudness:
      DrawLoudness(m, area);
      break;
    case View::Spectrum:
      DrawSpectrum(m, hover, area);
      break;
    case View::Phase:
      DrawPhase(m, area);
      break;
  }

  float tile_w = (panel.right - panel.left - 40.0f - 3.0f * 12.0f) / 4.0f;
  for (int i = 0; i < 4; ++i) {
    float tx = x + i * (tile_w + 12.0f);
    RectF tile = Rect(tx, tiles_top, tx + tile_w, tiles_top + 78.0f);
    Fill(tile, kTile, 10.0f);
    Stroke(tile, kBorder, 10.0f);
    Text(kTileLabels[i], Font::SmallTrimmed, Rect(tx + 14.0f, tiles_top + 11.0f, tile.right - 8.0f, tiles_top + 28.0f),
         kSecondary);
    Text(m.tile_value[i], Font::MonoLarge, Rect(tx + 14.0f, tiles_top + 30.0f, tile.right - 8.0f, tiles_top + 54.0f),
         m.tile_attention[i] ? kAmber : kText);
    Text(m.tile_sub[i], Font::SmallTrimmed, Rect(tx + 14.0f, tiles_top + 54.0f, tile.right - 8.0f, tiles_top + 72.0f),
         kTertiary);
  }
}

void Ui::DrawMeters(const UiModel& m, RectF area) {
  if (!m.meters_note.empty()) {
    Text(m.meters_note, Font::SmallTrimmed, Rect(area.left, area.top - 4.0f, area.right, area.top + 12.0f), kTertiary,
         Align::Right);
  }
  const float group_top = area.top + 12.0f;
  const float meter_top = group_top + 26.0f;
  const float bar_height = std::max(80.0f, area.bottom - meter_top - 71.0f);

  // Center the scale and both meter groups.
  const float block_width = 30.0f + 14.0f + 2.0f * (2.0f * kMeterWidth + 12.0f) + 44.0f;
  const float block_left = area.left + std::max(0.0f, (area.right - area.left - block_width) / 2.0f);

  // dB scale, aligned with the bars
  float scale_right = block_left + 30.0f;
  for (int db : {0, -6, -12, -24, -48}) {
    float y = meter_top + 33.0f + bar_height * (1.0f - (db + kMeterRangeDb) / kMeterRangeDb);
    wchar_t label[8];
    Print(label, db ? L"\x2212%d" : L"%d", -db);
    Text(label, Font::Mono, Rect(block_left - 10.0f, y - 8.0f, scale_right, y + 10.0f), kTertiary,
         Align::Right);
  }

  float gx = scale_right + 14.0f;
  Text(L"INPUTS", Font::Caps, Rect(gx + 8.0f, group_top, gx + 200.0f, group_top + 16.0f), kSecondary);
  Meter(gx, meter_top, bar_height, m.meters[0], L"In 1", m.inputs_live);
  Meter(gx + kMeterWidth + 12.0f, meter_top, bar_height, m.meters[1], L"In 2", m.inputs_live);
  float divider = gx + 2.0f * kMeterWidth + 12.0f + 22.0f;
  Line(divider, group_top, divider, meter_top + 33.0f + bar_height + 26.0f, kBorder);
  float ox = divider + 22.0f;
  Text(L"OUTPUTS", Font::Caps, Rect(ox + 8.0f, group_top, ox + 200.0f, group_top + 16.0f), kSecondary);
  Meter(ox, meter_top, bar_height, m.meters[2], L"Out 1", m.outputs_live);
  Meter(ox + kMeterWidth + 12.0f, meter_top, bar_height, m.meters[3], L"Out 2", m.outputs_live);
}

void Ui::DrawLoudness(const UiModel& m, RectF area) {
  const LoudnessView& l = m.loudness;
  wchar_t duration[32];
  int seconds = static_cast<int>(l.seconds);
  Print(duration, L"over %d:%02d", seconds / 60, seconds % 60);
  struct Readout {
    const wchar_t* label;
    std::wstring value;
    const wchar_t* unit;
    std::wstring sub;
    bool attention;
  } readouts[5] = {
      {L"Momentary", Number(l.momentary), L"LUFS", L"max " + Number(l.momentary_max), false},
      {L"Short-term", Number(l.short_term), L"LUFS", L"max " + Number(l.short_term_max), false},
      {L"Integrated", Number(l.integrated), L"LUFS", duration, false},
      {L"Range", Number(std::isfinite(l.integrated) ? l.range : -INFINITY), L"LU", L"LRA", false},
      {L"True peak", Number(l.true_peak_max), L"dBTP", L"max", std::isfinite(l.true_peak_max) && l.true_peak_max > -1.0},
  };
  const float gap = 10.0f, tile_h = 80.0f;
  const float tile_w = (area.right - area.left - 4.0f * gap) / 5.0f;
  for (int i = 0; i < 5; ++i) {
    const Readout& r = readouts[i];
    float tx = area.left + i * (tile_w + gap);
    RectF tile = Rect(tx, area.top, tx + tile_w, area.top + tile_h);
    Fill(tile, kTile, 10.0f);
    Stroke(tile, kBorder, 10.0f);
    Text(r.label, Font::SmallTrimmed, Rect(tx + 12.0f, area.top + 10.0f, tile.right - 6.0f, area.top + 27.0f), kSecondary);
    float vw = TextWidth(r.value, Font::MonoLarge);
    Text(r.value, Font::MonoLarge, Rect(tx + 12.0f, area.top + 30.0f, tile.right - 4.0f, area.top + 54.0f),
         r.attention ? kAmber : kText);
    Text(r.unit, Font::Small, Rect(tx + 16.0f + vw, area.top + 35.0f, tile.right - 4.0f, area.top + 52.0f), kTertiary);
    Text(r.sub, Font::SmallTrimmed, Rect(tx + 12.0f, area.top + 56.0f, tile.right - 6.0f, area.top + 73.0f), kTertiary);
  }

  // Loudness over the last minute: momentary (thin) and short-term (accent), with two common targets.
  RectF g = Rect(area.left + 34.0f, area.top + tile_h + 20.0f, area.right - 96.0f, area.bottom - 50.0f);
  if (g.bottom - g.top < 60.0f) g.bottom = g.top + 60.0f;
  Fill(g, kTrack, 6.0f);
  constexpr float kTop = 0.0f, kBottom = -70.0f;  // the absolute gate
  auto y_of = [&](float lufs) {
    return g.top + (kTop - std::clamp(lufs, kBottom, kTop)) / (kTop - kBottom) * (g.bottom - g.top);
  };
  for (int db = -10; db >= -60; db -= 10) {
    float y = y_of(static_cast<float>(db));
    Line(g.left, y, g.right, y, kBorder);
    wchar_t label[8];
    Print(label, L"\x2212%d", -db);
    Text(label, Font::Mono, Rect(area.left - 4.0f, y - 8.0f, g.left - 6.0f, y + 10.0f), kTertiary,
         Align::Right);
  }
  struct Target {
    float lufs;
    const wchar_t* label;
  } targets[] = {{-14.0f, L"\x2212" L"14 streaming"}, {-23.0f, L"\x2212" L"23 EBU R128"}};
  for (const Target& t : targets) {
    float y = y_of(t.lufs);
    canvas_->Line({g.left, y}, {g.right, y}, kAmber, 1.0f, 0.6f);
    Text(t.label, Font::Small, Rect(g.right + 8.0f, y - 8.0f, area.right + 4.0f, y + 10.0f), kSecondary);
  }
  auto curve = [&](const std::vector<float>& history) {
    std::vector<PointF> points;
    const size_t n = history.size();
    const float step = (g.right - g.left) / (LoudnessMeter::kHistory - 1);
    for (size_t i = 0; i < n; ++i) {
      if (history[i] <= -199.0f) continue;  // no value yet
      points.push_back(PointF{g.right - (n - 1 - i) * step, y_of(history[i])});
    }
    return points;
  };
  canvas_->PushClip(g);
  Polyline(curve(l.momentary_history), kSecondary, 1.0f, 0.7f);
  Polyline(curve(l.short_term_history), kAccent, 2.0f);
  canvas_->PopClip();
  Stroke(g, kBorder, 6.0f);
  Text(L"\x2212" L"60 s", Font::Small, Rect(g.left, g.bottom + 4.0f, g.left + 80.0f, g.bottom + 20.0f), kTertiary);
  Text(L"short-term", Font::Small, Rect(g.left, g.bottom + 4.0f, g.right, g.bottom + 20.0f), kAccent,
       Align::Center);
  Text(L"now", Font::Small, Rect(g.right - 60.0f, g.bottom + 4.0f, g.right, g.bottom + 20.0f), kTertiary,
       Align::Right);
  Text(m.analysis_note, Font::Small, Rect(area.left, area.bottom - 22.0f, area.right, area.bottom + 14.0f), kTertiary);
}

void Ui::DrawSpectrum(const UiModel& m, Hit hover, RectF area) {
  static const wchar_t* const kSmoothing[] = {L"1/6 octave", L"1/3 octave"};
  Segmented(area.left, area.top - 2.0f, 28.0f, kSmoothing, 2, m.smoothing, Hit::Smoothing6, hover, Font::Small);
  Text(L"band level \x00B7 white: peak hold", Font::Small, Rect(area.left, area.top + 4.0f, area.right, area.top + 22.0f),
       kTertiary, Align::Right);

  RectF p = Rect(area.left + 34.0f, area.top + 40.0f, area.right - 6.0f, area.bottom - 50.0f);
  if (p.bottom - p.top < 60.0f) p.bottom = p.top + 60.0f;
  Fill(p, kTrack, 6.0f);
  constexpr float kRange = 90.0f;
  auto y_of = [&](float db) { return p.top + std::clamp(-db, 0.0f, kRange) / kRange * (p.bottom - p.top); };
  auto x_of = [&](double hz) { return p.left + static_cast<float>(std::log(hz / 20.0) / std::log(1000.0)) * (p.right - p.left); };
  for (int db = -10; db >= -80; db -= 10) {
    float y = y_of(static_cast<float>(db));
    Line(p.left, y, p.right, y, kBorder);
    if (db % 20 == 0) {
      wchar_t label[8];
      Print(label, L"\x2212%d", -db);
      Text(label, Font::Mono, Rect(area.left - 4.0f, y - 8.0f, p.left - 6.0f, y + 10.0f), kTertiary,
           Align::Right);
    }
  }
  Text(L"0", Font::Mono, Rect(area.left - 4.0f, p.top - 2.0f, p.left - 6.0f, p.top + 16.0f), kTertiary,
       Align::Right);
  struct Tick {
    double hz;
    const wchar_t* label;
  } ticks[] = {{20, L"20"},     {50, L"50"},    {100, L"100"}, {200, L"200"}, {500, L"500"},
               {1000, L"1k"},   {2000, L"2k"},  {5000, L"5k"}, {10000, L"10k"}, {20000, L"20k"}};
  for (const Tick& t : ticks) {
    float tx = x_of(t.hz);
    if (t.hz > 20 && t.hz < 20000) Line(tx, p.top, tx, p.bottom, kBorder);
    Text(t.label, Font::Mono, Rect(tx - 24.0f, p.bottom + 4.0f, tx + 24.0f, p.bottom + 20.0f), kTertiary,
         Align::Center);
  }
  auto curve = [&](const std::vector<float>& db) {
    std::vector<PointF> points(db.size());
    const size_t n = db.size();
    for (size_t j = 0; j < n; ++j) {
      points[j] = {p.left + (p.right - p.left) * j / (n - 1), y_of(db[j])};
    }
    return points;
  };
  if (m.spectrum.level.size() >= 2) {
    canvas_->PushClip(p);
    std::vector<PointF> level = curve(m.spectrum.level);
    Polyline(level, kAccent, 1.0f, 0.18f, p.bottom);
    Polyline(level, kAccent, 1.5f);
    Polyline(curve(m.spectrum.peak), kText, 1.0f, 0.55f);
    canvas_->PopClip();
  }
  Stroke(p, kBorder, 6.0f);
  Text(m.analysis_note, Font::Small, Rect(area.left, area.bottom - 22.0f, area.right, area.bottom + 14.0f), kTertiary);
}

void Ui::DrawPhase(const UiModel& m, RectF area) {
  const PhaseView& ph = m.phase;
  // Correlation: +1 mono, 0 unrelated, -1 out of phase.
  const float label_w = 92.0f, value_w = 56.0f;
  Text(L"Correlation", Font::Body, Rect(area.left, area.top + 2.0f, area.left + label_w, area.top + 22.0f), kText);
  RectF bar = Rect(area.left + label_w, area.top + 2.0f, area.right - value_w, area.top + 22.0f);
  Fill(bar, kTrack, 4.0f);
  const float cx = (bar.left + bar.right) / 2.0f, half = (bar.right - bar.left) / 2.0f - 2.0f;
  if (std::isfinite(ph.correlation)) {
    float vx = cx + static_cast<float>(ph.correlation) * half;
    Fill(Rect(std::min(cx, vx), bar.top + 3.0f, std::max(cx, vx) + 1.0f, bar.bottom - 3.0f),
         ph.correlation >= 0.0 ? kAccent : kRed, 2.0f);
    Fill(Rect(vx - 1.5f, bar.top + 1.0f, vx + 1.5f, bar.bottom - 1.0f), kText);
  }
  Line(cx, bar.top, cx, bar.bottom, kControl);
  Stroke(bar, kBorder, 4.0f);
  Text(Number(ph.correlation, L"%+.2f"), Font::Mono, Rect(bar.right, area.top + 3.0f, area.right, area.top + 21.0f),
       std::isfinite(ph.correlation) && ph.correlation < 0.0 ? kRed : kText, Align::Right);
  struct Mark {
    float at;
    const wchar_t* label;
  } marks[] = {{-1.0f, L"\x2212" L"1"}, {-0.5f, L"\x2212" L"0.5"}, {0.0f, L"0"}, {0.5f, L"+0.5"}, {1.0f, L"+1"}};
  for (const Mark& mk : marks) {
    float mx = cx + mk.at * half;
    Text(mk.label, Font::Small, Rect(mx - 24.0f, bar.bottom + 3.0f, mx + 24.0f, bar.bottom + 19.0f), kTertiary,
         Align::Center);
  }

  // Goniometer: mid up, side across; left channel alone draws the upper-left diagonal, right the upper-right.
  const float top = area.top + 52.0f, bottom = area.bottom - 30.0f;
  const float size = std::max(80.0f, std::min(area.right - area.left, bottom - top));
  const float gx = (area.left + area.right) / 2.0f, gy = top + size / 2.0f;
  RectF square = Rect(gx - size / 2.0f, top, gx + size / 2.0f, top + size);
  Fill(square, kTrack, 6.0f);
  const float r = size / 2.0f - 10.0f;
  Line(gx, gy - r, gx, gy + r, kBorder);
  Line(gx - r, gy, gx + r, gy, kBorder);
  Line(gx - r * 0.7071f, gy - r * 0.7071f, gx + r * 0.7071f, gy + r * 0.7071f, kBorder);
  Line(gx + r * 0.7071f, gy - r * 0.7071f, gx - r * 0.7071f, gy + r * 0.7071f, kBorder);
  Text(L"M", Font::Small, Rect(gx + 4.0f, square.top + 4.0f, gx + 30.0f, square.top + 20.0f), kTertiary);
  Text(L"L", Font::Small, Rect(gx - r * 0.7071f - 16.0f, gy - r * 0.7071f - 8.0f, gx - r * 0.7071f - 2.0f, gy - r * 0.7071f + 10.0f),
       kTertiary);
  Text(L"R", Font::Small, Rect(gx + r * 0.7071f + 4.0f, gy - r * 0.7071f - 8.0f, gx + r * 0.7071f + 20.0f, gy - r * 0.7071f + 10.0f),
       kTertiary);
  Text(L"S", Font::Small, Rect(square.right - 18.0f, gy + 2.0f, square.right - 4.0f, gy + 18.0f), kTertiary);

  const size_t n = ph.points.size() / 2;
  if (n) {
    canvas_->PushClip(square);
    std::vector<PointF> points(n);
    for (size_t i = 0; i < n; ++i) points[i] = {gx + ph.points[2 * i] * r, gy - ph.points[2 * i + 1] * r};
    constexpr int kGroups = 8;
    for (int group = 0; group < kGroups; ++group) {  // newer points brighter
      const size_t begin = n * group / kGroups, end = n * (group + 1) / kGroups;
      canvas_->Dots(points.data() + begin, end - begin, 1.6f, kAccent, 0.15f + 0.8f * (group + 1) / kGroups);
    }
    canvas_->PopClip();
  }
  Stroke(square, kBorder, 6.0f);
  wchar_t gain[32];
  Print(gain, L"auto gain %+.0f dB", ph.gain_db);
  Text(gain, Font::Small, Rect(square.left + 8.0f, square.bottom - 20.0f, square.right - 8.0f, square.bottom - 4.0f),
       kTertiary, Align::Right);
  Text(m.analysis_note, Font::Small, Rect(area.left, area.bottom - 22.0f, area.right, area.bottom + 14.0f), kTertiary);
}

float Ui::DrawFirmware(const UiModel& m, Hit hover, float top, float cl, float cr) {
  const float il = cl + 20.0f, ir = cr - 20.0f;
  RectF card = Rect(cl, top, cr, top + 204.0f);
  Card(card);
  Text(L"Firmware", Font::Heading, Rect(il, top + 20.0f, ir - 130.0f, top + 42.0f), kText);
  if (!m.fw_installed.empty()) Badge(ir, top + 19.0f, m.fw_installed);

  Text(L"Image", Font::Body, Rect(il, top + 58.0f, il + 60.0f, top + 78.0f), kSecondary);
  Text(m.fw_image.empty() ? L"None chosen" : m.fw_image, Font::Trimmed, Rect(il + 64.0f, top + 58.0f, ir, top + 78.0f),
       m.fw_image.empty() ? kTertiary : kText, Align::Right);
  Text(m.fw_image_info, Font::SmallTrimmed, Rect(il, top + 81.0f, ir, top + 99.0f), m.fw_image_ok ? kTertiary : kAmber,
       Align::Right);

  float bw = (ir - il - 10.0f) / 2.0f;
  RectF choose = Rect(il, top + 110.0f, il + bw, top + 144.0f);
  RectF install = Rect(ir - bw, top + 110.0f, ir, top + 144.0f);
  Button(choose, L"Choose image\x2026", hover == Hit::ChooseImage, !m.fw_busy);
  Button(install, m.fw_busy ? L"Installing\x2026" : L"Install", hover == Hit::Install, m.fw_can_install, true);
  if (!m.fw_busy) SetHit(Hit::ChooseImage, choose);
  if (m.fw_can_install) SetHit(Hit::Install, install);

  float ny = top + 158.0f;
  if (m.fw_busy) {
    Fill(Rect(il, ny, ir, ny + 6.0f), kTrack, 3.0f);
    Fill(Rect(il, ny, il + (ir - il) * std::clamp(m.fw_progress, 0.0f, 1.0f), ny + 6.0f), kAccent, 3.0f);
    ny += 14.0f;
  }
  uint32_t color = m.fw_note_kind == 3 ? kRed : m.fw_note_kind == 2 ? kAmber : kTertiary;
  Text(m.fw_note, Font::Small, Rect(il, ny, ir, card.bottom - 8.0f), color);
  return card.bottom;
}

void Ui::DrawLog(const UiModel& m, Hit hover, RectF card) {
  Card(card);
  const float il = card.left + 20.0f, ir = card.right - 20.0f, top = card.top;
  Text(L"Dropout log", Font::Heading, Rect(il, top + 20.0f, ir - 100.0f, top + 42.0f), kText);
  std::wstring open = L"Open log";
  float w = TextWidth(open, Font::Small) + 24.0f;
  RectF button = Rect(ir - w, top + 17.0f, ir, top + 45.0f);
  if (hover == Hit::OpenLog) Fill(button, kHover, 6.0f);
  Stroke(button, kControl, 6.0f);
  Text(open, Font::Small, Rect(button.left, top + 22.0f, button.right, top + 40.0f), kText,
       Align::Center);
  SetHit(Hit::OpenLog, button);

  const float footer_top = card.bottom - 34.0f;
  float y = top + 58.0f;
  if (m.log_times.empty()) {
    Text(m.log_empty, Font::Body, Rect(il, y, ir, footer_top - 4.0f), kSecondary);
  } else {
    for (size_t i = 0; i < m.log_times.size() && y + 20.0f <= footer_top; ++i, y += 22.0f) {
      Text(m.log_times[i], Font::Mono, Rect(il, y + 1.0f, il + 72.0f, y + 19.0f), kSecondary);
      Text(m.log_texts[i], Font::SmallTrimmed, Rect(il + 76.0f, y + 1.0f, ir, y + 19.0f), kText);
    }
  }
  Line(il, footer_top, ir, footer_top, kBorder);
  Text(m.log_footer, Font::SmallTrimmed, Rect(il, footer_top + 9.0f, ir, footer_top + 27.0f), kTertiary);
}

// The ASIO driver: whether it's installed, the buffer size it prefers (in samples over milliseconds at 48 kHz),
// its last open from the driver's log, and what blocks it.
float Ui::DrawDaw(const UiModel& m, Hit hover, float top, float cl, float cr) {
  const float il = cl + 20.0f, ir = cr - 20.0f;
  RectF card = Rect(cl, top, cr, top + kDawHeight);
  Card(card);
  Text(L"DAW (ASIO)", Font::Heading, Rect(il, top + 20.0f, ir - 130.0f, top + 42.0f), kText);
  if (!m.daw_action.empty()) {
    RectF button = SmallButton(ir, top + 17.0f, m.daw_action, hover == Hit::DawAction, true, m.daw_action_enabled);
    if (m.daw_action_enabled) SetHit(Hit::DawAction, button);
  } else if (!m.daw_badge.empty()) {
    Badge(ir, top + 19.0f, m.daw_badge, m.daw_path_attention);
  }
  float path_right = ir;
  if (m.daw_remove) {
    RectF button = SmallButton(ir, top + 49.0f, L"Remove", hover == Hit::DawRemove, false, true, 22.0f);
    SetHit(Hit::DawRemove, button);
    path_right = button.left - 8.0f;
  }
  Text(m.daw_path, Font::SmallTrimmed, Rect(il, top + 52.0f, path_right, top + 70.0f),
       m.daw_path_attention ? kAmber : kTertiary);

  constexpr int kCount = static_cast<int>(std::size(kDriverBufferChoices));
  const float sw = (ir - il) / kCount;
  RectF control = Rect(il, top + 76.0f, ir, top + 120.0f);
  Fill(control, kBg, 8.0f);
  Stroke(control, kControl, 8.0f);
  for (int i = 0; i < kCount; ++i) {
    RectF seg = Rect(il + i * sw + 3.0f, control.top + 3.0f, il + (i + 1) * sw - 3.0f, control.bottom - 3.0f);
    Hit h = static_cast<Hit>(static_cast<int>(Hit::Buffer0) + i);
    const bool selected = i == m.daw_buffer;
    if (selected) {
      Fill(seg, kControl, 6.0f);
    } else if (hover == h) {
      Fill(seg, kHover, 6.0f);
    }
    Text(std::to_wstring(kDriverBufferChoices[i]), Font::Mono, Rect(seg.left, seg.top + 3.0f, seg.right, seg.top + 21.0f),
         selected ? kText : kSecondary, Align::Center);
    Text(std::to_wstring(kDriverBufferChoices[i] / 48) + L" ms", Font::Small,
         Rect(seg.left, seg.top + 20.0f, seg.right, seg.bottom), selected ? kSecondary : kTertiary,
         Align::Center);
    SetHit(h, seg);
  }
  Text(m.daw_caption, Font::Small, Rect(il, top + 128.0f, ir, top + 162.0f), kTertiary);

  Line(il, top + 168.0f, ir, top + 168.0f, kBorder);
  Text(m.daw_session, Font::SmallTrimmed, Rect(il, top + 174.0f, ir, top + 192.0f),
       m.daw_session_attention ? kAmber : kSecondary);
  Text(m.daw_session_detail, Font::Small, Rect(il, top + 192.0f, ir, top + 242.0f), kTertiary);
  Text(m.daw_reminder, Font::Small, Rect(il, top + 246.0f, ir, card.bottom - 6.0f),
       m.daw_reminder_attention ? kAmber : kTertiary);
  return card.bottom;
}

void Ui::DrawStartup(const UiModel& m, Hit hover, RectF card) {
  Card(card);
  const float il = card.left + 20.0f, ir = card.right - 20.0f;
  const float cy = (card.top + card.bottom) / 2.0f;
  Text(m.startup_label, Font::Body, Rect(il, cy - 20.0f, ir - 60.0f, cy), kText);
  Text(m.startup_note, Font::SmallTrimmed, Rect(il, cy + 1.0f, ir - 60.0f, cy + 19.0f), kTertiary);
  RectF track = Rect(ir - 44.0f, cy - 12.0f, ir, cy + 12.0f);
  Toggle(track, m.startup, hover == Hit::Startup);
  SetHit(Hit::Startup, Rect(track.left - 8.0f, card.top + 4.0f, track.right + 4.0f, card.bottom - 4.0f));
}

Hit Ui::HitTest(PointF at) const {
  for (int i = 1; i < static_cast<int>(Hit::Count); ++i) {
    if (hit_[i].Contains(at.x, at.y)) return static_cast<Hit>(i);
  }
  return Hit::None;
}
