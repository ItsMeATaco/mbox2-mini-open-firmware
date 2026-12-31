// One window drawn on a Canvas, and its event loop: Win32 (window_win.cpp) or SDL (window_sdl.cpp).
#pragma once

#include <functional>
#include <string>

#include "ui/canvas.h"

class WindowHost {
 public:
  virtual ~WindowHost() = default;
  virtual void Draw(Canvas& canvas) = 0;
  virtual bool Hover(PointF at) = 0;  // the mouse moved; returns whether it's over something to click
  virtual void Click(PointF at) = 0;
  virtual void Tick() = 0;            // about 30 times a second; the window is redrawn after it
  virtual bool MayClose() = 0;
};

// Opens the window (its size in device-independent pixels, fixed) and runs until it's closed.
// Windows takes the program's icon resource 1 for it.
int RunWindow(WindowHost& host, const std::wstring& title, float width, float height);
void CloseWindow();  // from the host's callbacks

// Draws the host once into a PNG, without a window.
bool SnapshotWindow(WindowHost& host, float width, float height, const std::string& path);
