#include "ui/window_sdl.h"

#include <cmath>
#include <vector>

#include "ui/gl.h"
#include "ui/window.h"

extern "C" const unsigned char icon_png[], icon_png_end[];

SDL_Surface* LoadIcon() {
  return SDL_LoadPNG_IO(SDL_IOFromConstMem(icon_png, static_cast<size_t>(icon_png_end - icon_png)), true);
}

bool SdlWindow::Create(const std::string& title, float width, float height, bool resizable, bool hidden, std::string* error) {
  SDL_SetHint(SDL_HINT_APP_NAME, "Mbox Hub");
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    *error = SDL_GetError();
    return false;
  }
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
  if (resizable) flags |= SDL_WINDOW_RESIZABLE;
  window_ = SDL_CreateWindow(title.c_str(), static_cast<int>(width), static_cast<int>(height), flags);
  if (window_) gl_ = SDL_GL_CreateContext(window_);
  if (!gl_) {
    *error = SDL_GetError();
    return false;
  }
  SDL_GL_SetSwapInterval(1);
  canvas_ = std::make_unique<NvgCanvas>();
  if (!canvas_->Init()) {
    *error = "OpenGL 3.2 isn't available";
    return false;
  }
  hand_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
  arrow_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
  if (SDL_Surface* icon = LoadIcon()) {
    SDL_SetWindowIcon(window_, icon);
    SDL_DestroySurface(icon);
  }
  if (Scale() != 1.0f) SetSize(width, height);
  if (!hidden) SDL_ShowWindow(window_);
  return true;
}

void SdlWindow::Close() {
  canvas_.reset();
  if (gl_) SDL_GL_DestroyContext(gl_);
  if (window_) SDL_DestroyWindow(window_);
  gl_ = nullptr;
  window_ = nullptr;
}

float SdlWindow::Scale() const {
  const float density = SDL_GetWindowPixelDensity(window_), display = SDL_GetWindowDisplayScale(window_);
  return density > 0.0f && display > 0.0f ? display / density : 1.0f;
}

void SdlWindow::SetMinimum(float width, float height) {
  SDL_SetWindowMinimumSize(window_, static_cast<int>(std::lround(width * Scale())), static_cast<int>(std::lround(height * Scale())));
}

void SdlWindow::SetSize(float width, float height) {
  SDL_SetWindowSize(window_, static_cast<int>(std::lround(width * Scale())), static_cast<int>(std::lround(height * Scale())));
}

PointF SdlWindow::ToDips(float x, float y) const { return {x / Scale(), y / Scale()}; }

void SdlWindow::Paint(const Draw& draw) {
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  const float display = SDL_GetWindowDisplayScale(window_);
  SDL_GL_MakeCurrent(window_, gl_);
  canvas_->Begin(w, h, display > 0.0f ? display : 1.0f);
  draw(*canvas_);
  canvas_->End();
  SDL_GL_SwapWindow(window_);
}

bool SdlWindow::Snapshot(const Draw& draw, float width, float height, const std::string& path) {
  SetSize(width, height);
  SDL_SyncWindow(window_);
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  const float display = SDL_GetWindowDisplayScale(window_);
  SDL_GL_MakeCurrent(window_, gl_);
  canvas_->Begin(w, h, display > 0.0f ? display : 1.0f);
  draw(*canvas_);
  canvas_->End();
  std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
  gl::p_glPixelStorei(GL_PACK_ALIGNMENT, 1);
  gl::p_glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
  SDL_Surface* surface = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, pixels.data(), w * 4);
  const bool ok = surface && SDL_FlipSurface(surface, SDL_FLIP_VERTICAL) && SDL_SavePNG(surface, path.c_str());
  SDL_DestroySurface(surface);
  return ok;
}

void SdlWindow::SetHand(bool hand) {
  if (hand == is_hand_) return;
  is_hand_ = hand;
  SDL_SetCursor(hand ? hand_ : arrow_);
}

bool SdlWindow::Visible() const { return !(SDL_GetWindowFlags(window_) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)); }

namespace {
bool g_close = false;
}

int RunWindow(WindowHost& host, const std::wstring& title, float width, float height) {
  SdlWindow window;
  std::string error;
  if (!window.Create(std::string(title.begin(), title.end()), width, height, false, false, &error)) {
    SDL_Log("can't open the window: %s", error.c_str());
    return 1;
  }
  Uint64 last = 0;
  for (;;) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: g_close = true; break;
        case SDL_EVENT_MOUSE_MOTION: window.SetHand(host.Hover(window.ToDips(event.motion.x, event.motion.y))); break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if (event.button.button == SDL_BUTTON_LEFT) host.Click(window.ToDips(event.button.x, event.button.y));
          break;
        default: break;
      }
    }
    if (g_close && host.MayClose()) return 0;
    g_close = false;
    host.Tick();
    window.Paint([&](Canvas& c) { host.Draw(c); });
    const Uint64 now = SDL_GetTicks();
    if (now - last < 33) SDL_Delay(static_cast<Uint32>(33 - (now - last)));
    last = SDL_GetTicks();
  }
}

void CloseWindow() { g_close = true; }

bool SnapshotWindow(WindowHost& host, float width, float height, const std::string& path) {
  SdlWindow window;
  std::string error;
  if (!window.Create("", width, height, false, true, &error)) {
    SDL_Log("can't open the window: %s", error.c_str());
    return false;
  }
  return window.Snapshot([&](Canvas& c) { host.Draw(c); }, width, height, path);
}
