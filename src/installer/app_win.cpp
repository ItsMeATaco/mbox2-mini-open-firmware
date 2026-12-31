// Mbox2MiniSetup.exe: the graphical installer on Windows, with the firmware, Mbox Hub and the ASIO driver inside.
//
//   Mbox2MiniSetup.exe                       open the window
//   Mbox2MiniSetup.exe --demo STATE x.png    save the window's image in that state (InstallerApp::Demo), exit
//   Mbox2MiniSetup.exe --worker PIPE [--flash]   run by the installer itself, with administrator rights
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdio>
#include <ctime>

#include "hub/asio_driver.h"
#include "hub/setup.h"
#include "installer/app.h"
#include "installer/firmware.h"
#include "installer/resource.h"
#include "installer/usb_win.h"

namespace {

constexpr wchar_t kTitle[] = L"Mbox 2 Mini installer";
constexpr wchar_t kPipePrefix[] = L"\\\\.\\pipe\\mbox2-install-";

std::wstring ExePath() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  return path;
}

std::string Failed(const std::string& what, DWORD error) { return what + " failed: " + fi::Win32Text(error); }

std::string WriteFileBytes(const std::wstring& path, const void* data, size_t size) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return Failed("writing " + fi::Narrow(path), GetLastError());
  DWORD written = 0;
  const bool ok = WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) && written == size;
  const DWORD error = GetLastError();
  CloseHandle(file);
  return ok ? "" : Failed("writing " + fi::Narrow(path), error);
}

std::string WriteResource(int id, const std::wstring& path) {
  HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
  HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
  if (!loaded) return "the installer is damaged: download it again";
  return WriteFileBytes(path, LockResource(loaded), SizeofResource(nullptr, resource));
}

// Replaces a file that may be a running program: that can be renamed, not overwritten. The hub deletes the .old
// files the next time it starts.
std::string Replace(int id, const std::wstring& path) {
  const std::wstring fresh = path + L".new", old = path + L".old";
  const std::string error = WriteResource(id, fresh);
  if (!error.empty()) return error;
  if (MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return "";
  if (MoveFileExW(path.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    if (MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return "";
    const DWORD code = GetLastError();
    MoveFileExW(old.c_str(), path.c_str(), 0);
    return Failed("replacing " + fi::Narrow(path), code);
  }
  return Failed("replacing " + fi::Narrow(path), GetLastError());
}

// The ASIO driver, by way of Program Files: only administrators can write there, so nothing can swap the file
// between unpacking and registering it.
std::string InstallDriver() {
  const std::wstring target = AsioInstallPath();
  if (target.empty()) return "Program Files wasn't found";
  const std::wstring folder = target.substr(0, target.find_last_of(L'\\')), unpacked = folder + L"\\mbox2asio.new.dll";
  CreateDirectoryW(folder.c_str(), nullptr);
  std::string error = WriteResource(IDR_ASIO, unpacked);
  if (error.empty()) error = InstallAsioDriver(unpacked);
  DeleteFileW(unpacked.c_str());
  return error;
}

int Worker(const std::wstring& pipe_name, bool flash) {
  if (pipe_name.rfind(kPipePrefix, 0) != 0) return 1;
  HANDLE pipe = CreateFileW(pipe_name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) return 1;
  // Not while the firmware is being written: the computer going to sleep.
  SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
  // A window that's gone doesn't stop the work.
  auto send = [&](const std::string& line) {
    std::string text = line;
    for (char& c : text) {
      if (c == '\n' || c == '\r') c = ' ';
    }
    text += '\n';
    DWORD written = 0;
    WriteFile(pipe, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
  };
  fi::WindowsUsb usb([&](const std::string& line) { send("log " + line); });
  const int code = RunWorker(usb, flash, false, InstallDriver, send);
  FlushFileBuffers(pipe);
  CloseHandle(pipe);
  return code;
}

class WindowsPlatform : public Platform {
 public:
  WindowsPlatform() : usb_([this](const std::string& line) { Log(line); }) {
    PWSTR base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
      const std::wstring folder = std::wstring(base) + L"\\Mbox2Hub";
      CreateDirectoryW(folder.c_str(), nullptr);
      log_path_ = folder + L"\\install.log";
    }
    CoTaskMemFree(base);
  }

  Found Scan() override { return usb_.Scan(); }

  bool StartWorker(bool flash, std::string* error) override {
    CloseWorker();
    GUID id;
    wchar_t text[40] = {};
    CoCreateGuid(&id);
    StringFromGUID2(id, text, 40);
    const std::wstring name = std::wstring(kPipePrefix) + text;
    pipe_ = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                             PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 1 << 20, 0, nullptr);
    if (pipe_ == INVALID_HANDLE_VALUE) {
      *error = Failed("starting the installer's helper", GetLastError());
      return false;
    }
    const std::wstring exe = ExePath(), arguments = L"--worker " + name + (flash ? L" --flash" : L"");
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.hwnd = GetActiveWindow();
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = arguments.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) {
      const DWORD code = GetLastError();
      *error = code == ERROR_CANCELLED ? "Windows asks for your permission before the installer may use the Mbox and add "
                                         "the ASIO driver. Try again and choose Yes."
                                       : Failed("starting the installer's helper", code);
      Log("worker not started: " + *error);
      CloseWorker();
      return false;
    }
    process_ = info.hProcess;
    return true;
  }

  bool ReadWorker(std::vector<std::string>* lines) override {
    if (!process_) return false;
    const bool ended = WaitForSingleObject(process_, 0) == WAIT_OBJECT_0;  // before reading: nothing comes after it
    ConnectNamedPipe(pipe_, nullptr);
    char buffer[4096];
    DWORD got = 0;
    while (ReadFile(pipe_, buffer, sizeof buffer, &got, nullptr) && got) pending_.append(buffer, got);
    for (size_t end; (end = pending_.find('\n')) != std::string::npos;) {
      lines->push_back(pending_.substr(0, end));
      pending_.erase(0, end + 1);
    }
    if (!ended) return true;
    DWORD code = 0;
    GetExitCodeProcess(process_, &code);
    Log("worker ended with code " + std::to_string(code));
    CloseWorker();
    return false;
  }

  std::string InstallHub() override {
    const std::wstring folder = HubInstallFolder();
    if (folder.empty()) return "your programs folder wasn't found";
    const int made = SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    if (made != ERROR_SUCCESS && made != ERROR_ALREADY_EXISTS) return Failed("creating its folder", made);
    std::string error = Replace(IDR_HUB, folder + L"\\mbox2hub.exe");
    if (error.empty()) error = Replace(IDR_ASIO, folder + L"\\mbox2asio.dll");
    if (error.empty()) error = WriteFileBytes(folder + L"\\mbox2-open.bin", kFirmware, kFirmwareSize);
    if (error.empty()) error = RegisterHub(L"" MBOX2_VERSION);
    return error;
  }

  std::string LaunchHub() override {
    // An older copy that's still running would only come to the front.
    if (!QuitRunningHub(5000)) return "Mbox Hub is still running. Quit it from its tray icon, then try again.";
    const std::wstring exe = HubInstallFolder() + L"\\mbox2hub.exe";
    if (IsUserAnAdmin()) {  // through Explorer, so the hub doesn't get this window's administrator rights
      const std::wstring quoted = L"\"" + exe + L"\"";
      const auto code = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"explorer.exe", quoted.c_str(), nullptr, SW_SHOWNORMAL));
      return code > 32 ? "" : "Mbox Hub didn't start. It's in the Start menu.";
    }
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + exe + L"\"";
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, HubInstallFolder().c_str(), &startup,
                        &process)) {
      return Failed("starting Mbox Hub", GetLastError());
    }
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return "";
  }

  void OpenLog() override { ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + log_path_ + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }

  void Log(const std::string& line) override {
    FILE* file = _wfopen(log_path_.c_str(), L"a");
    if (!file) return;
    char stamp[32] = {};
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    std::fprintf(file, "%s %s\n", stamp, line.c_str());
    std::fclose(file);
  }

  const wchar_t* SystemStepName() const override { return L"ASIO driver for music programs"; }

 private:
  void CloseWorker() {
    if (process_) CloseHandle(process_);
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
    process_ = nullptr;
    pipe_ = INVALID_HANDLE_VALUE;
    pending_.clear();
  }

  fi::WindowsUsb usb_;
  std::wstring log_path_;
  HANDLE pipe_ = INVALID_HANDLE_VALUE, process_ = nullptr;
  std::string pending_;
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argc >= 3 && !wcscmp(argv[1], L"--worker")) return Worker(argv[2], argc > 3 && !wcscmp(argv[3], L"--flash"));

  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
  WindowsPlatform platform;
  InstallerApp app(platform, MBOX2_VERSION);
  if (argc == 4 && !wcscmp(argv[1], L"--demo")) {
    app.Demo(fi::Narrow(argv[2]));
    return SnapshotWindow(app, InstallerApp::kWidth, InstallerApp::kHeight, fi::Narrow(argv[3])) ? 0 : 1;
  }
  CreateMutexW(nullptr, FALSE, L"Local\\Mbox2MiniSetup");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (HWND other = FindWindowW(L"Mbox2Window", kTitle)) SetForegroundWindow(other);
    return 0;
  }
  platform.Log("installer " MBOX2_VERSION " opened");
  return RunWindow(app, kTitle, InstallerApp::kWidth, InstallerApp::kHeight);
}
