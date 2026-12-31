// What the hub's and the installer's windows are drawn with, in device-independent pixels: Direct2D on Windows
// (canvas_d2d.cpp), OpenGL through NanoVG on Linux (canvas_nvg.cpp).
#pragma once

#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>

struct PointF {
  float x = 0, y = 0;
};

struct RectF {
  float left = 0, top = 0, right = 0, bottom = 0;
  bool Contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// Body and Small wrap at the rectangle's right edge; the others stay on one line, and the Trimmed two end in an
// ellipsis when they don't fit.
enum class Font { Display, Title, Heading, Body, Small, Caps, Mono, MonoLarge, Trimmed, SmallTrimmed, Count };
enum class Align { Left, Center, Right };

class Canvas {
 public:
  virtual ~Canvas() = default;

  virtual PointF Size() const = 0;
  virtual void Clear(uint32_t color) = 0;
  // Text starts at the rectangle's top and is clipped to it. Colors are 0xRRGGBB.
  virtual void Text(const std::wstring& text, Font font, RectF rect, uint32_t color, Align align = Align::Left) = 0;
  virtual float TextWidth(const std::wstring& text, Font font) = 0;
  virtual void Fill(RectF rect, uint32_t color, float radius = 0.0f, float opacity = 1.0f) = 0;
  virtual void Stroke(RectF rect, uint32_t color, float radius = 0.0f, float width = 1.0f) = 0;  // inside the rectangle
  virtual void Line(PointF from, PointF to, uint32_t color, float width = 1.0f, float opacity = 1.0f) = 0;
  virtual void Circle(PointF center, float radius, uint32_t color) = 0;
  virtual void Ring(PointF center, float radius, uint32_t color, float width) = 0;
  // A line through `points`, or with fill_to >= 0, the area between it and the horizontal line y = fill_to.
  virtual void Polyline(const std::vector<PointF>& points, uint32_t color, float width, float opacity = 1.0f,
                        float fill_to = -1.0f) = 0;
  // Small squares of this size centered on the points.
  virtual void Dots(const PointF* points, size_t count, float size, uint32_t color, float opacity) = 0;
  virtual void PushClip(RectF rect) = 0;
  virtual void PopClip() = 0;
};

// The palette.
constexpr uint32_t kBg = 0x0E0F11;
constexpr uint32_t kPanel = 0x17191C;
constexpr uint32_t kBorder = 0x26292E;
constexpr uint32_t kTile = 0x121417;
constexpr uint32_t kText = 0xECEAE4;
constexpr uint32_t kSecondary = 0xA3A19A;
constexpr uint32_t kTertiary = 0x8A8880;
constexpr uint32_t kAccent = 0x3CCFB4;
constexpr uint32_t kAccentHover = 0x5BDCC5;
constexpr uint32_t kAmber = 0xF0B23C;
constexpr uint32_t kRed = 0xF2584B;
constexpr uint32_t kTrack = 0x0B0C0E;
constexpr uint32_t kControl = 0x33373D;
constexpr uint32_t kHover = 0x22252A;

inline void DrawCard(Canvas& c, RectF rect) {
  c.Fill(rect, kPanel, 12.0f);
  c.Stroke(rect, kBorder, 12.0f);
}

inline void DrawButton(Canvas& c, RectF rect, const std::wstring& text, bool hover, bool enabled = true,
                       bool primary = false) {
  uint32_t color = kText;
  if (!enabled) {
    color = kTertiary;
    c.Stroke(rect, kBorder, 8.0f);
  } else if (primary) {
    c.Fill(rect, hover ? kAccentHover : kAccent, 8.0f);
    color = kBg;
  } else {
    if (hover) c.Fill(rect, kHover, 8.0f);
    c.Stroke(rect, kControl, 8.0f);
  }
  c.Text(text, Font::Body, {rect.left, rect.top + (rect.bottom - rect.top - 17.0f) / 2.0f, rect.right, rect.bottom},
         color, Align::Center);
}

// The Mbox drawn in the header: a box with two knobs.
inline void DrawMbox(Canvas& c, float x, float y) {
  c.Stroke({x + 3.0f, y + 15.0f, x + 37.0f, y + 37.0f}, kText, 4.0f, 1.5f);
  c.Ring({x + 12.0f, y + 26.0f}, 4.0f, kText, 1.5f);
  c.Ring({x + 24.0f, y + 26.0f}, 4.0f, kText, 1.5f);
  c.Line({x + 31.0f, y + 21.0f}, {x + 31.0f, y + 31.0f}, kText, 1.5f);
}

template <size_t N, typename... Args>
void Print(wchar_t (&buffer)[N], const wchar_t* format, Args... args) {
  if (std::swprintf(buffer, N, format, args...) < 0) buffer[0] = L'\0';
}
