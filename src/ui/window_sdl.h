// An SDL window with an NvgCanvas in it: under window.h's RunWindow for the installer, and used directly by the hub.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>

#include "ui/canvas_nvg.h"

class SdlWindow {
 public:
  using Draw = std::function<void(Canvas&)>;
  ~SdlWindow() { Close(); }
  // Sizes in device-independent pixels. Starts SDL's video if it isn't running.
  bool Create(const std::string& title, float width, float height, bool resizable, bool hidden, std::string* error);
  void Close();
  void SetMinimum(float width, float height);
  void SetSize(float width, float height);
  void Paint(const Draw& draw);
  bool Snapshot(const Draw& draw, float width, float height, const std::string& path);
  PointF ToDips(float x, float y) const;  // from an SDL mouse event
  void SetHand(bool hand);
  bool Visible() const;
  SDL_Window* Get() const { return window_; }

 private:
  float Scale() const;  // window coordinates per device-independent pixel
  SDL_Window* window_ = nullptr;
  SDL_GLContext gl_ = nullptr;
  std::unique_ptr<NvgCanvas> canvas_;
  SDL_Cursor *hand_ = nullptr, *arrow_ = nullptr;
  bool is_hand_ = false;
};

SDL_Surface* LoadIcon();  // the program's icon; the caller frees it
