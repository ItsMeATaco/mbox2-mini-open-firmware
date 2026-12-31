#include "ui/window.h"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

#include "ui/canvas_d2d.h"

namespace {

constexpr UINT_PTR kTimer = 1;
constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

struct State {
  WindowHost* host = nullptr;
  D2dCanvas canvas;
  float width = 0, height = 0;
  bool hand = false;
} g;
HWND g_window = nullptr;

SIZE FrameSize(UINT dpi) {
  RECT r = {0, 0, MulDiv(static_cast<int>(g.width), dpi, 96), MulDiv(static_cast<int>(g.height), dpi, 96)};
  AdjustWindowRectExForDpi(&r, kStyle, FALSE, 0, dpi);
  return {r.right - r.left, r.bottom - r.top};
}

LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  const POINT at = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
  switch (message) {
    case WM_PAINT: {
      PAINTSTRUCT paint;
      BeginPaint(hwnd, &paint);
      g.canvas.Paint([](Canvas& c) { g.host->Draw(c); });
      EndPaint(hwnd, &paint);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: g.canvas.Resize(); return 0;
    case WM_TIMER:
      g.host->Tick();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_MOUSEMOVE: g.hand = g.host->Hover(g.canvas.ToDips(at)); return 0;
    case WM_SETCURSOR:
      if (LOWORD(lparam) != HTCLIENT) break;
      SetCursor(LoadCursorW(nullptr, g.hand ? IDC_HAND : IDC_ARROW));
      return TRUE;
    case WM_LBUTTONUP: g.host->Click(g.canvas.ToDips(at)); return 0;
    case WM_DPICHANGED: {
      const RECT* r = reinterpret_cast<const RECT*>(lparam);
      g.canvas.SetDpi(HIWORD(wparam));
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE:
      if (g.host->MayClose()) DestroyWindow(hwnd);
      return 0;
    case WM_QUERYENDSESSION: return g.host->MayClose();
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

bool Create(WindowHost& host, const std::wstring& title, float width, float height) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  g.host = &host;
  g.width = width;
  g.height = height;
  HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = Proc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.lpszClassName = L"Mbox2Window";
  RegisterClassExW(&wc);
  g_window = CreateWindowExW(0, wc.lpszClassName, title.c_str(), kStyle, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr,
                             nullptr, instance, nullptr);
  if (!g_window) return false;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
  const SIZE size = FrameSize(GetDpiForWindow(g_window));
  MONITORINFO monitor{sizeof monitor};
  GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &monitor);
  const RECT& work = monitor.rcWork;
  SetWindowPos(g_window, nullptr, (work.left + work.right - size.cx) / 2, (work.top + work.bottom - size.cy) / 2, size.cx,
               size.cy, SWP_NOZORDER);
  return SUCCEEDED(g.canvas.Init(g_window));
}

}  // namespace

int RunWindow(WindowHost& host, const std::wstring& title, float width, float height) {
  if (!Create(host, title, width, height)) return 1;
  ShowWindow(g_window, SW_SHOW);
  SetForegroundWindow(g_window);
  SetTimer(g_window, kTimer, 33, nullptr);
  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  return 0;
}

void CloseWindow() { PostMessageW(g_window, WM_CLOSE, 0, 0); }

bool SnapshotWindow(WindowHost& host, float width, float height, const std::string& path) {
  if (!Create(host, L"", width, height)) return false;
  const UINT dpi = GetDpiForWindow(g_window);
  return SUCCEEDED(g.canvas.RenderToPng([&](Canvas& c) { host.Draw(c); }, MulDiv(static_cast<int>(width), dpi, 96),
                                        MulDiv(static_cast<int>(height), dpi, 96),
                                        std::wstring(path.begin(), path.end()).c_str()));
}
