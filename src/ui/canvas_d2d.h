#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>

#include "ui/canvas.h"

class D2dCanvas : public Canvas {
 public:
  using Draw = std::function<void(Canvas&)>;

  HRESULT Init(HWND hwnd);
  void Resize();
  void SetDpi(UINT dpi);
  HRESULT Paint(const Draw& draw);
  // Draws into a PNG instead (works without a visible desktop).
  HRESULT RenderToPng(const Draw& draw, UINT width_px, UINT height_px, const wchar_t* path);
  PointF ToDips(POINT pixel) const { return {pixel.x * 96.0f / dpi_, pixel.y * 96.0f / dpi_}; }

  PointF Size() const override;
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
  HRESULT CreateTarget();
  HRESULT CreateFormats();
  ID2D1SolidColorBrush* Brush(uint32_t color, float opacity = 1.0f);

  HWND hwnd_ = nullptr;
  float dpi_ = 96.0f;
  Microsoft::WRL::ComPtr<ID2D1Factory> factory_;
  Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
  Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> hwnd_target_;
  Microsoft::WRL::ComPtr<ID2D1RenderTarget> target_;  // the window or a PNG bitmap
  Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
  Microsoft::WRL::ComPtr<IDWriteTextFormat> formats_[static_cast<int>(Font::Count)];
};
