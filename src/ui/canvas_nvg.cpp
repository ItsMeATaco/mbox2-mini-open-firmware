#include "ui/canvas_nvg.h"

#include <SDL3/SDL_video.h>

#include <cmath>

#include "ui/gl.h"

namespace gl {
#define X(name) decltype(&::name) p_##name = nullptr;
MBOX_GL(X)
#undef X

bool Load() {
  bool ok = true;
#define X(name) ok = (p_##name = reinterpret_cast<decltype(p_##name)>(SDL_GL_GetProcAddress(#name))) != nullptr && ok;
  MBOX_GL(X)
#undef X
  return ok;
}
}  // namespace gl

using namespace gl;
#include "ui/gl_names.h"

#include <nanovg.h>
#define NANOVG_GL3_IMPLEMENTATION
#include <nanovg_gl.h>

// fonts.S
extern "C" const unsigned char font_text[], font_text_end[], font_display[], font_display_end[], font_mono[], font_mono_end[],
    font_caps[], font_caps_end[];

namespace {

// Inter runs wider than the Windows version's Segoe UI: a little smaller, it fills the same places. The baseline and
// line height follow Segoe UI's too.
struct Style {
  const char* face;
  float size, nominal;
  bool wrap, trim;
};
constexpr Style kStyles[] = {
    {"display", 25.0f, 26.0f, false, false}, {"display", 21.0f, 22.0f, false, false}, {"display", 14.5f, 15.0f, false, false},
    {"text", 12.5f, 13.0f, true, false},     {"text", 11.5f, 12.0f, true, false},     {"caps", 11.0f, 11.5f, false, false},
    {"mono", 11.5f, 12.0f, false, false},    {"mono", 16.5f, 17.0f, false, false},    {"text", 12.5f, 13.0f, false, true},
    {"text", 11.5f, 12.0f, false, true},
};
static_assert(sizeof kStyles / sizeof *kStyles == static_cast<size_t>(Font::Count));
constexpr float kAscent = 1.08f, kLine = 1.33f;

const Style& StyleOf(Font font) { return kStyles[static_cast<int>(font)]; }

NVGcolor Color(uint32_t rgb, float opacity = 1.0f) {
  return nvgRGBAf((rgb >> 16 & 255) / 255.0f, (rgb >> 8 & 255) / 255.0f, (rgb & 255) / 255.0f, opacity);
}

std::string Utf8(const std::wstring& text) {
  std::string out;
  for (wchar_t w : text) {
    const uint32_t c = static_cast<uint32_t>(w);
    if (c < 0x80) {
      out += static_cast<char>(c);
      continue;
    }
    const int extra = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out += static_cast<char>((extra == 1 ? 0xC0 : extra == 2 ? 0xE0 : 0xF0) | c >> 6 * extra);
    for (int k = extra - 1; k >= 0; --k) out += static_cast<char>(0x80 | (c >> 6 * k & 63));
  }
  return out;
}

}  // namespace

NvgCanvas::~NvgCanvas() {
  if (vg_) nvgDeleteGL3(vg_);
}

bool NvgCanvas::Init() {
  if (!gl::Load()) return false;
  vg_ = nvgCreateGL3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
  if (!vg_) return false;
  auto add = [&](const char* name, const unsigned char* data, const unsigned char* end) {
    return nvgCreateFontMem(vg_, name, const_cast<unsigned char*>(data), static_cast<int>(end - data), 0) >= 0;
  };
  return add("text", font_text, font_text_end) && add("display", font_display, font_display_end) &&
         add("caps", font_caps, font_caps_end) && add("mono", font_mono, font_mono_end);
}

void NvgCanvas::Begin(int width_px, int height_px, float scale) {
  size_ = {width_px / scale, height_px / scale};
  p_glViewport(0, 0, width_px, height_px);
  nvgBeginFrame(vg_, size_.x, size_.y, scale);
}

void NvgCanvas::End() { nvgEndFrame(vg_); }

void NvgCanvas::Clear(uint32_t color) {
  p_glClearColor((color >> 16 & 255) / 255.0f, (color >> 8 & 255) / 255.0f, (color & 255) / 255.0f, 1.0f);
  p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

void NvgCanvas::Use(Font font) {
  nvgFontFace(vg_, StyleOf(font).face);
  nvgFontSize(vg_, StyleOf(font).size);
  nvgTextAlign(vg_, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
}

float NvgCanvas::TextWidth(const std::wstring& text, Font font) {
  Use(font);
  const std::string s = Utf8(text);
  return nvgTextBounds(vg_, 0, 0, s.c_str(), nullptr, nullptr);
}

void NvgCanvas::Text(const std::wstring& text, Font font, RectF rect, uint32_t color, Align align) {
  if (text.empty() || rect.right <= rect.left) return;
  const Style& style = StyleOf(font);
  const float width = rect.right - rect.left;
  std::string s = Utf8(text);
  Use(font);
  nvgFillColor(vg_, Color(color));
  auto measure = [&](const std::string& t) { return nvgTextBounds(vg_, 0, 0, t.c_str(), nullptr, nullptr); };
  if (style.trim && measure(s) > width) {
    std::wstring shorter = text;
    do {
      shorter.pop_back();
      s = Utf8(shorter) + "\xE2\x80\xA6";
    } while (!shorter.empty() && measure(s) > width);
  }
  nvgSave(vg_);
  nvgIntersectScissor(vg_, rect.left, rect.top, width, rect.bottom - rect.top);
  float y = rect.top + kAscent * style.nominal;
  auto line = [&](const char* begin, const char* end, float line_width) {
    const float x = align == Align::Center  ? rect.left + (width - line_width) / 2.0f
                    : align == Align::Right ? rect.right - line_width
                                            : rect.left;
    nvgText(vg_, x, y, begin, end);
  };
  if (!style.wrap) {
    line(s.c_str(), nullptr, measure(s));
  } else {
    const char* at = s.c_str();
    const char* end = at + s.size();
    NVGtextRow rows[8];
    while (int n = nvgTextBreakLines(vg_, at, end, width, rows, 8)) {
      for (int i = 0; i < n; ++i) {
        line(rows[i].start, rows[i].end, rows[i].width);
        y += std::round(kLine * style.nominal);
      }
      at = rows[n - 1].next;
    }
  }
  nvgRestore(vg_);
}

void NvgCanvas::Fill(RectF r, uint32_t color, float radius, float opacity) {
  nvgBeginPath(vg_);
  nvgRoundedRect(vg_, r.left, r.top, r.right - r.left, r.bottom - r.top, radius);
  nvgFillColor(vg_, Color(color, opacity));
  nvgFill(vg_);
}

void NvgCanvas::Stroke(RectF r, uint32_t color, float radius, float width) {
  nvgBeginPath(vg_);
  nvgRoundedRect(vg_, r.left + width / 2.0f, r.top + width / 2.0f, r.right - r.left - width, r.bottom - r.top - width, radius);
  nvgStrokeColor(vg_, Color(color));
  nvgStrokeWidth(vg_, width);
  nvgStroke(vg_);
}

void NvgCanvas::Line(PointF from, PointF to, uint32_t color, float width, float opacity) {
  nvgBeginPath(vg_);
  nvgMoveTo(vg_, from.x, from.y);
  nvgLineTo(vg_, to.x, to.y);
  nvgStrokeColor(vg_, Color(color, opacity));
  nvgStrokeWidth(vg_, width);
  nvgStroke(vg_);
}

void NvgCanvas::Circle(PointF center, float radius, uint32_t color) {
  nvgBeginPath(vg_);
  nvgCircle(vg_, center.x, center.y, radius);
  nvgFillColor(vg_, Color(color));
  nvgFill(vg_);
}

void NvgCanvas::Ring(PointF center, float radius, uint32_t color, float width) {
  nvgBeginPath(vg_);
  nvgCircle(vg_, center.x, center.y, radius);
  nvgStrokeColor(vg_, Color(color));
  nvgStrokeWidth(vg_, width);
  nvgStroke(vg_);
}

void NvgCanvas::Polyline(const std::vector<PointF>& points, uint32_t color, float width, float opacity, float fill_to) {
  if (points.size() < 2) return;
  const bool fill = fill_to >= 0.0f;
  nvgBeginPath(vg_);
  if (fill) nvgMoveTo(vg_, points.front().x, fill_to);
  for (size_t i = 0; i < points.size(); ++i) {
    if (i || fill) {
      nvgLineTo(vg_, points[i].x, points[i].y);
    } else {
      nvgMoveTo(vg_, points[i].x, points[i].y);
    }
  }
  if (fill) {
    nvgLineTo(vg_, points.back().x, fill_to);
    nvgClosePath(vg_);
    nvgFillColor(vg_, Color(color, opacity));
    nvgFill(vg_);
  } else {
    nvgLineJoin(vg_, NVG_ROUND);
    nvgStrokeColor(vg_, Color(color, opacity));
    nvgStrokeWidth(vg_, width);
    nvgStroke(vg_);
    nvgLineJoin(vg_, NVG_MITER);
  }
}

void NvgCanvas::Dots(const PointF* points, size_t count, float size, uint32_t color, float opacity) {
  nvgFillColor(vg_, Color(color, opacity));
  for (size_t i = 0; i < count; ++i) {
    nvgBeginPath(vg_);
    nvgRect(vg_, points[i].x - size / 2.0f, points[i].y - size / 2.0f, size, size);
    nvgFill(vg_);
  }
}

void NvgCanvas::PushClip(RectF r) {
  nvgSave(vg_);
  nvgIntersectScissor(vg_, r.left, r.top, r.right - r.left, r.bottom - r.top);
}

void NvgCanvas::PopClip() { nvgRestore(vg_); }
