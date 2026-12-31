#pragma once

#include <vector>

#include "ui/canvas.h"

struct NVGcontext;

class NvgCanvas : public Canvas {
 public:
  ~NvgCanvas() override;
  bool Init();  // with an OpenGL 3.2 context current
  void Begin(int width_px, int height_px, float scale);  // scale: pixels per device-independent pixel
  void End();

  PointF Size() const override { return size_; }
  void Clear(uint32_t color) override;
  void Text(const std::wstring& text, Font font, RectF rect, uint32_t color, Align align) override;
  float TextWidth(const std::wstring& text, Font font) override;
  void Fill(RectF rect, uint32_t color, float radius, float opacity) override;
  void Stroke(RectF rect, uint32_t color, float radius, float width) override;
  void Line(PointF from, PointF to, uint32_t color, float width, float opacity) override;
  void Circle(PointF center, float radius, uint32_t color) override;
  void Ring(PointF center, float radius, uint32_t color, float width) override;
  void Polyline(const std::vector<PointF>& points, uint32_t color, float width, float opacity, float fill_to) override;
  void Dots(const PointF* points, size_t count, float size, uint32_t color, float opacity) override;
  void PushClip(RectF rect) override;
  void PopClip() override;

 private:
  void Use(Font font);

  NVGcontext* vg_ = nullptr;
  PointF size_;
};
