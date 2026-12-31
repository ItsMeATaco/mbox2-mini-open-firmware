#include "hub/setup.h"

#include <knownfolders.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cstdio>

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Mbox2Hub";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"Mbox2Hub";

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
  PWSTR path = nullptr;
  std::wstring out;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) out = path;
  CoTaskMemFree(path);
  return out;
}

std::wstring Shortcut() {
  const std::wstring programs = KnownFolder(FOLDERID_Programs);
  return programs.empty() ? L"" : programs + L"\\Mbox Hub.lnk";
}

std::string Failed(const char* what, long code) {
  char text[128];
  std::snprintf(text, sizeof text, "%s failed (error 0x%lX)", what, static_cast<unsigned long>(code));
  return text;
}

LSTATUS Set(const wchar_t* name, const std::wstring& value) {
  return RegSetKeyValueW(HKEY_CURRENT_USER, kUninstallKey, name, REG_SZ, value.c_str(),
                         static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

std::wstring StartupCommand() { return L"\"" + HubInstallFolder() + L"\\mbox2hub.exe\" --tray"; }

}  // namespace

std::wstring HubInstallFolder() {
  const std::wstring programs = KnownFolder(FOLDERID_UserProgramFiles);
  return programs.empty() ? L"" : programs + L"\\Mbox Hub";
}

std::string RegisterHub(const std::wstring& version) {
  // "Start with Windows" set by an earlier copy, elsewhere: it starts this one from now on.
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
    const std::wstring command = StartupCommand();
    RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, command.c_str(),
                    static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
  }
  const std::wstring folder = HubInstallFolder(), exe = folder + L"\\mbox2hub.exe";
  ComPtr<IShellLinkW> link;
  ComPtr<IPersistFile> file;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
  if (SUCCEEDED(hr)) hr = link->SetPath(exe.c_str());
  if (SUCCEEDED(hr)) hr = link->SetWorkingDirectory(folder.c_str());
  if (SUCCEEDED(hr)) hr = link->SetDescription(L"Levels, health and firmware updates for the Mbox 2 Mini");
  if (SUCCEEDED(hr)) hr = link.As(&file);
  if (SUCCEEDED(hr)) hr = file->Save(Shortcut().c_str(), TRUE);
  if (FAILED(hr)) return Failed("adding it to the Start menu", hr);

  LSTATUS status = Set(L"DisplayName", L"Mbox Hub");
  if (!status) status = Set(L"DisplayVersion", version);
  if (!status) status = Set(L"DisplayIcon", exe);
  if (!status) status = Set(L"Publisher", L"Mbox 2 Mini open firmware");
  if (!status) status = Set(L"InstallLocation", folder);
  if (!status) status = Set(L"UninstallString", L"\"" + exe + L"\" --uninstall");
  const DWORD one = 1, kilobytes = 1200;
  for (const wchar_t* name : {L"NoModify", L"NoRepair"}) {
    if (!status) status = RegSetKeyValueW(HKEY_CURRENT_USER, kUninstallKey, name, REG_DWORD, &one, sizeof one);
  }
  if (!status) {
    status = RegSetKeyValueW(HKEY_CURRENT_USER, kUninstallKey, L"EstimatedSize", REG_DWORD, &kilobytes, sizeof kilobytes);
  }
  return status ? Failed("adding it to the installed apps", status) : "";
}

void UpdateHubVersion(const std::wstring& version) {
  wchar_t old[64] = {};
  DWORD size = sizeof old;
  if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, old, &size) == ERROR_SUCCESS &&
      version != old) {
    Set(L"DisplayVersion", version);
  }
}

void UnregisterHub() {
  DeleteFileW(Shortcut().c_str());
  RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallKey);
  wchar_t command[1024] = {};
  DWORD size = sizeof command;
  const std::wstring ours = StartupCommand();
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, command, &size) == ERROR_SUCCESS &&
      CompareStringOrdinal(command, -1, ours.c_str(), -1, TRUE) == CSTR_EQUAL) {
    RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
  }
}

bool QuitRunningHub(DWORD wait_ms) {
  HWND window = FindWindowW(kHubWindowClass, nullptr);
  if (!window) return true;
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
  PostMessageW(window, WM_COMMAND, kHubQuitCommand, 0);
  if (!process) return false;
  const bool gone = WaitForSingleObject(process, wait_ms) == WAIT_OBJECT_0;
  CloseHandle(process);
  return gone;
}

void DeleteHubFilesAfterExit() {
  const std::wstring folder = HubInstallFolder();
  if (folder.empty()) return;
  for (const wchar_t* name : {L"mbox2asio.dll", L"mbox2-open.bin", L"mbox2hub.exe.old", L"mbox2asio.dll.old", L"mbox2-open.bin.old"}) {
    DeleteFileW((folder + L"\\" + name).c_str());
  }
  // A running exe can't delete itself: a hidden command prompt does, trying for about 20 seconds. The path goes in
  // through the environment, so no character in it is read as part of the command.
  SetEnvironmentVariableW(L"MBOX_HUB_FOLDER", folder.c_str());
  wchar_t system[MAX_PATH] = {};
  GetSystemDirectoryW(system, MAX_PATH);
  const std::wstring shell = std::wstring(system) + L"\\cmd.exe";
  std::wstring command = L"\"" + shell + L"\" /d /v:on /c \"for /l %i in (1,1,20) do if exist \"!MBOX_HUB_FOLDER!\\mbox2hub.exe\" "
                         L"(ping -n 2 127.0.0.1 >nul & del \"!MBOX_HUB_FOLDER!\\mbox2hub.exe\") & "
                         L"rmdir \"!MBOX_HUB_FOLDER!\"\"";
  STARTUPINFOW startup{sizeof startup};
  PROCESS_INFORMATION process{};
  if (CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, system, &startup,
                     &process)) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
}
