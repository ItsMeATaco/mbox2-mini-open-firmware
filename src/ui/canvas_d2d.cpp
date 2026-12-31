#include "ui/canvas_d2d.h"

#include <wincodec.h>

using Microsoft::WRL::ComPtr;

namespace {

D2D1_RECT_F D2d(const RectF& r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); }
D2D1_POINT_2F D2d(PointF p) { return D2D1::Point2F(p.x, p.y); }

std::wstring PickFamily(IDWriteFactory* dwrite, std::initializer_list<const wchar_t*> candidates) {
  ComPtr<IDWriteFontCollection> fonts;
  dwrite->GetSystemFontCollection(&fonts);
  for (const wchar_t* name : candidates) {
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (fonts && SUCCEEDED(fonts->FindFamilyName(name, &index, &exists)) && exists) return name;
  }
  return L"Segoe UI";
}

}  // namespace

HRESULT D2dCanvas::Init(HWND hwnd) {
  hwnd_ = hwnd;
  dpi_ = static_cast<float>(GetDpiForWindow(hwnd));
  HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf());
  if (SUCCEEDED(hr)) {
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                             reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()));
  }
  if (SUCCEEDED(hr)) hr = CreateFormats();
  return hr;
}

HRESULT D2dCanvas::CreateFormats() {
  const std::wstring text = PickFamily(dwrite_.Get(), {L"Segoe UI Variable Text", L"Segoe UI"});
  const std::wstring display = PickFamily(dwrite_.Get(), {L"Segoe UI Variable Display", L"Segoe UI"});
  const std::wstring mono = PickFamily(dwrite_.Get(), {L"Cascadia Mono", L"Consolas"});
  constexpr DWRITE_FONT_WEIGHT kNormal = DWRITE_FONT_WEIGHT_NORMAL, kSemiBold = DWRITE_FONT_WEIGHT_SEMI_BOLD;
  const struct {
    Font font;
    const std::wstring& family;
    float size;
    DWRITE_FONT_WEIGHT weight;
    bool wrap, trim;
  } fonts[] = {
      {Font::Display, display, 26.0f, kSemiBold, false, false}, {Font::Title, display, 22.0f, kSemiBold, false, false},
      {Font::Heading, display, 15.0f, kSemiBold, false, false}, {Font::Body, text, 13.0f, kNormal, true, false},
      {Font::Small, text, 12.0f, kNormal, true, false},         {Font::Caps, text, 11.5f, kSemiBold, false, false},
      {Font::Mono, mono, 12.0f, kNormal, false, false},         {Font::MonoLarge, mono, 17.0f, kNormal, false, false},
      {Font::Trimmed, text, 13.0f, kNormal, false, true},       {Font::SmallTrimmed, text, 12.0f, kNormal, false, true},
  };
  for (const auto& f : fonts) {
    ComPtr<IDWriteTextFormat>& format = formats_[static_cast<int>(f.font)];
    dwrite_->CreateTextFormat(f.family.c_str(), nullptr, f.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                              f.size, L"en-us", &format);
    if (!format) return E_FAIL;
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if (!f.wrap) format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (f.trim) {
      DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
      ComPtr<IDWriteInlineObject> ellipsis;
      dwrite_->CreateEllipsisTrimmingSign(format.Get(), &ellipsis);
      format->SetTrimming(&trimming, ellipsis.Get());
    }
  }
  return S_OK;
}

HRESULT D2dCanvas::CreateTarget() {
  if (hwnd_target_) return S_OK;
  RECT client;
  GetClientRect(hwnd_, &client);
  D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      dpi_, dpi_);
  HRESULT hr = factory_->CreateHwndRenderTarget(
      properties,
      D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(client.right - client.left, client.bottom - client.top)),
      &hwnd_target_);
  if (SUCCEEDED(hr)) hr = hwnd_target_->CreateSolidColorBrush(D2D1::ColorF(kText), &brush_);
  if (SUCCEEDED(hr)) target_ = hwnd_target_;
  return hr;
}

void D2dCanvas::Resize() {
  if (!hwnd_target_) return;
  RECT client;
  GetClientRect(hwnd_, &client);
  hwnd_target_->Resize(D2D1::SizeU(client.right - client.left, client.bottom - client.top));
}

HRESULT D2dCanvas::Paint(const Draw& draw) {
  HRESULT hr = CreateTarget();
  if (FAILED(hr)) return hr;
  target_->BeginDraw();
  draw(*this);
  hr = target_->EndDraw();
  if (hr == D2DERR_RECREATE_TARGET) {
    brush_.Reset();
    target_.Reset();
    hwnd_target_.Reset();
  }
  return hr;
}

HRESULT D2dCanvas::RenderToPng(const Draw& draw, UINT width_px, UINT height_px, const wchar_t* path) {
  ComPtr<IWICImagingFactory> wic;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> bitmap_target;
  HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
  if (SUCCEEDED(hr)) {
    hr = wic->CreateBitmap(width_px, height_px, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap);
  }
  if (SUCCEEDED(hr)) {
    hr = factory_->CreateWicBitmapRenderTarget(
        bitmap.Get(),
        D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi_,
                                     dpi_),
        &bitmap_target);
  }
  if (FAILED(hr)) return hr;

  ComPtr<ID2D1RenderTarget> saved_target = target_;
  ComPtr<ID2D1SolidColorBrush> saved_brush = brush_;
  target_ = bitmap_target;
  brush_.Reset();
  hr = target_->CreateSolidColorBrush(D2D1::ColorF(kText), &brush_);
  if (SUCCEEDED(hr)) {
    target_->BeginDraw();
    draw(*this);
    hr = target_->EndDraw();
  }
  target_ = saved_target;
  brush_ = saved_brush;
  if (FAILED(hr)) return hr;

  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppPBGRA;
  if (SUCCEEDED(hr)) hr = wic->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path, GENERIC_WRITE);
  if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
  if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
  if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
  if (SUCCEEDED(hr)) hr = frame->SetSize(width_px, height_px);
  if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
  if (SUCCEEDED(hr)) hr = frame->WriteSource(bitmap.Get(), nullptr);
  if (SUCCEEDED(hr)) hr = frame->Commit();
  if (SUCCEEDED(hr)) hr = encoder->Commit();
  return hr;
}

void D2dCanvas::SetDpi(UINT dpi) {
  dpi_ = static_cast<float>(dpi);
  if (target_) target_->SetDpi(dpi_, dpi_);
}

ID2D1SolidColorBrush* D2dCanvas::Brush(uint32_t color, float opacity) {
  brush_->SetColor(D2D1::ColorF(color));
  brush_->SetOpacity(opacity);
  return brush_.Get();
}

PointF D2dCanvas::Size() const {
  const D2D1_SIZE_F size = target_->GetSize();
  return {size.width, size.height};
}

void D2dCanvas::Clear(uint32_t color) { target_->Clear(D2D1::ColorF(color)); }

void D2dCanvas::Text(const std::wstring& text, Font font, RectF rect, uint32_t color, Align align) {
  IDWriteTextFormat* format = formats_[static_cast<int>(font)].Get();
  format->SetTextAlignment(align == Align::Center  ? DWRITE_TEXT_ALIGNMENT_CENTER
                           : align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                   : DWRITE_TEXT_ALIGNMENT_LEADING);
  target_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), format, D2d(rect), Brush(color),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
  format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

float D2dCanvas::TextWidth(const std::wstring& text, Font font) {
  ComPtr<IDWriteTextLayout> layout;
  if (FAILED(dwrite_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                       formats_[static_cast<int>(font)].Get(), 2000.0f, 100.0f, &layout))) {
    return 0.0f;
  }
  DWRITE_TEXT_METRICS metrics{};
  layout->GetMetrics(&metrics);
  return metrics.widthIncludingTrailingWhitespace;
}

void D2dCanvas::Fill(RectF rect, uint32_t color, float radius, float opacity) {
  if (radius > 0.0f) {
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2d(rect), radius, radius), Brush(color, opacity));
  } else {
    target_->FillRectangle(D2d(rect), Brush(color, opacity));
  }
}

void D2dCanvas::Stroke(RectF rect, uint32_t color, float radius, float width) {
  const float half = width / 2.0f;
  const D2D1_RECT_F r = D2D1::RectF(rect.left + half, rect.top + half, rect.right - half, rect.bottom - half);
  if (radius > 0.0f) {
    target_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(color), width);
  } else {
    target_->DrawRectangle(r, Brush(color), width);
  }
}

void D2dCanvas::Line(PointF from, PointF to, uint32_t color, float width, float opacity) {
  target_->DrawLine(D2d(from), D2d(to), Brush(color, opacity), width);
}

void D2dCanvas::Circle(PointF center, float radius, uint32_t color) {
  target_->FillEllipse(D2D1::Ellipse(D2d(center), radius, radius), Brush(color));
}

void D2dCanvas::Ring(PointF center, float radius, uint32_t color, float width) {
  target_->DrawEllipse(D2D1::Ellipse(D2d(center), radius, radius), Brush(color), width);
}

void D2dCanvas::Polyline(const std::vector<PointF>& points, uint32_t color, float width, float opacity, float fill_to) {
  if (points.size() < 2) return;
  ComPtr<ID2D1PathGeometry> path;
  ComPtr<ID2D1GeometrySink> sink;
  if (FAILED(factory_->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
  const bool fill = fill_to >= 0.0f;
  sink->BeginFigure(fill ? D2D1::Point2F(points.front().x, fill_to) : D2d(points.front()),
                    fill ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
  for (size_t i = fill ? 0 : 1; i < points.size(); ++i) sink->AddLine(D2d(points[i]));
  if (fill) sink->AddLine(D2D1::Point2F(points.back().x, fill_to));
  sink->EndFigure(fill ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
  if (FAILED(sink->Close())) return;
  if (fill) {
    target_->FillGeometry(path.Get(), Brush(color, opacity));
  } else {
    target_->DrawGeometry(path.Get(), Brush(color, opacity), width);
  }
}

void D2dCanvas::Dots(const PointF* points, size_t count, float size, uint32_t color, float opacity) {
  ID2D1SolidColorBrush* brush = Brush(color, opacity);
  const float half = size / 2.0f;
  for (size_t i = 0; i < count; ++i) {
    const PointF& p = points[i];
    target_->FillRectangle(D2D1::RectF(p.x - half, p.y - half, p.x + half, p.y + half), brush);
  }
}

void D2dCanvas::PushClip(RectF rect) { target_->PushAxisAlignedClip(D2d(rect), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); }
void D2dCanvas::PopClip() { target_->PopAxisAlignedClip(); }
