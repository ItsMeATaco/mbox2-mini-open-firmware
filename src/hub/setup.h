// Mbox Hub as an installed program, for this user only: its folder, Start menu entry and place in Settings > Apps.
// The installer (src/installer/app_win.cpp) puts it there; the hub keeps the version up to date and removes itself.
#pragma once

#include <windows.h>

#include <string>

inline constexpr wchar_t kHubWindowClass[] = L"Mbox2HubWindow";
inline constexpr UINT kHubQuitCommand = 7;  // WM_COMMAND: the tray menu's Quit

std::wstring HubInstallFolder();  // %LOCALAPPDATA%\Programs\Mbox Hub
// The Start menu entry and the Settings > Apps entry for the hub in HubInstallFolder(). An existing "Start with Windows"
// entry is pointed at it too. Needs COM. Empty on success.
std::string RegisterHub(const std::wstring& version);
// Only the version, after the hub has updated itself; does nothing for a hub that wasn't installed.
void UpdateHubVersion(const std::wstring& version);
// Removes both entries, and the "Start with Windows" entry if it starts this copy.
void UnregisterHub();
// Asks a running hub to quit and waits for it. False if it's still running after `wait_ms`.
bool QuitRunningHub(DWORD wait_ms);
// Deletes the installed files once the calling process, which is one of them, has exited.
void DeleteHubFilesAfterExit();
