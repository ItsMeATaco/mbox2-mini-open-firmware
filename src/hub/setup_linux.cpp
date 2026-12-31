#include "hub/setup_linux.h"

#include <climits>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "installer/firmware.h"

extern char** environ;
extern "C" const unsigned char icon_png[], icon_png_end[];

namespace {

constexpr char kRulePath[] = "/etc/udev/rules.d/70-mbox2-mini.rules";
// "uaccess" gives the device to whoever sits at the computer; 70 comes before the systemd rule that acts on it (73).
constexpr char kRule[] =
    "# Mbox 2 Mini with the open firmware: Mbox Hub reads its counters and updates its firmware over USB.\n"
    "SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTR{idVendor}==\"1209\", ATTR{idProduct}==\"4d32\", TAG+=\"uaccess\"\n"
    "SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTR{idVendor}==\"1209\", ATTR{idProduct}==\"0001\", "
    "ATTR{product}==\"Mbox 2 Mini\", TAG+=\"uaccess\"\n";

std::string Base(const char* variable, const char* fallback) {
  const char* set = std::getenv(variable);
  if (set && set[0] == '/') return set;
  const char* home = std::getenv("HOME");
  return std::string(home ? home : "") + fallback;
}

std::string DataHome() { return Base("XDG_DATA_HOME", "/.local/share"); }
std::string MenuEntry() { return DataHome() + "/applications/mbox-hub.desktop"; }
std::string IconPath() { return DataHome() + "/icons/hicolor/256x256/apps/mbox-hub.png"; }
std::string AutostartEntry() { return Base("XDG_CONFIG_HOME", "/.config") + "/autostart/mbox-hub.desktop"; }

std::string Folder(const std::string& path) { return path.substr(0, path.rfind('/')); }

// By way of a new file, so a running program is replaced and never half written.
std::string WriteNew(const std::string& path, const void* data, size_t size, mode_t mode) {
  const std::string fresh = path + ".new";
  unlink(fresh.c_str());
  const int file = open(fresh.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
  if (file < 0) return "writing " + path + " failed: " + std::strerror(errno);
  const char* at = static_cast<const char*>(data);
  bool ok = true;
  while (ok && size) {
    const ssize_t n = write(file, at, size);
    ok = n > 0;
    if (ok) at += n, size -= static_cast<size_t>(n);
  }
  ok = fchmod(file, mode) == 0 && ok;
  ok = close(file) == 0 && ok;
  if (ok && rename(fresh.c_str(), path.c_str()) == 0) return "";
  const std::string error = "writing " + path + " failed: " + std::strerror(errno);
  unlink(fresh.c_str());
  return error;
}

std::string WriteText(const std::string& path, const std::string& text) { return WriteNew(path, text.data(), text.size(), 0644); }

std::string ReadAll(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

// For a desktop file's Exec key: quoted, with its special characters escaped.
std::string Quoted(const std::string& path) {
  std::string out = "\"";
  for (char c : path) {
    if (c == '\\') out += "\\\\\\\\";
    else if (c == '"' || c == '`' || c == '$') out += std::string("\\\\") + c;
    else if (c == '%') out += "%%";
    else out += c;
  }
  return out + "\"";
}

int Run(const char* const arguments[]) {
  pid_t pid;
  if (posix_spawnp(&pid, arguments[0], nullptr, nullptr, const_cast<char* const*>(arguments), environ) != 0) return -1;
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void ReloadUdev() {
  const char* const reload[] = {"udevadm", "control", "--reload", nullptr};
  Run(reload);
  const char* const trigger[] = {"udevadm", "trigger", "--action=add", "--subsystem-match=usb", "--attr-match=idVendor=1209", nullptr};
  Run(trigger);
}

}  // namespace

std::string DataFolder() { return DataHome() + "/mbox-hub"; }
std::string ConfigFolder() { return Base("XDG_CONFIG_HOME", "/.config") + "/mbox-hub"; }
std::string StateFolder() { return Base("XDG_STATE_HOME", "/.local/state") + "/mbox-hub"; }
std::string HubPath() { return DataFolder() + "/mbox-hub"; }

bool MakeFolders(const std::string& path) {
  for (size_t at = 1; at != std::string::npos;) {
    at = path.find('/', at + 1);
    if (mkdir(path.substr(0, at).c_str(), 0755) != 0 && errno != EEXIST) return false;
  }
  return true;
}

std::string ExePath() {
  char path[PATH_MAX];
  const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
  std::string exe = n > 0 ? std::string(path, static_cast<size_t>(n)) : "";
  const std::string replaced = " (deleted)";  // an update put a new file in its place
  if (exe.size() > replaced.size() && exe.compare(exe.size() - replaced.size(), replaced.size(), replaced) == 0) {
    exe.resize(exe.size() - replaced.size());
  }
  return exe;
}

bool HaveProgram(const char* name) {
  std::stringstream folders(std::getenv("PATH") ? std::getenv("PATH") : "/usr/bin:/bin");
  for (std::string folder; std::getline(folders, folder, ':');) {
    if (access((folder + "/" + name).c_str(), X_OK) == 0) return true;
  }
  return false;
}

bool Spawn(const char* const arguments[]) {
  const pid_t pid = fork();
  if (pid < 0) return false;
  if (pid == 0) {  // twice, so nobody has to collect it
    setsid();
    if (fork() == 0) {
      const int none = open("/dev/null", O_RDWR);
      dup2(none, 0);
      dup2(none, 1);
      dup2(none, 2);
      execvp(arguments[0], const_cast<char* const*>(arguments));
    }
    _exit(0);
  }
  waitpid(pid, nullptr, 0);
  return true;
}

std::string InstallHubFiles() {
  for (const std::string& folder : {DataFolder(), Folder(MenuEntry()), Folder(IconPath())}) {
    if (!MakeFolders(folder)) return "creating " + folder + " failed: " + std::strerror(errno);
  }
  const std::string program = ReadAll("/proc/self/exe");
  if (program.empty()) return "the installer can't read itself";
  std::string error = WriteNew(HubPath(), program.data(), program.size(), 0755);
  if (error.empty()) error = WriteNew(DataFolder() + "/mbox2-open.bin", kFirmware, kFirmwareSize, 0644);
  if (error.empty()) error = WriteNew(IconPath(), icon_png, static_cast<size_t>(icon_png_end - icon_png), 0644);
  if (error.empty()) {
    error = WriteText(MenuEntry(),
                      "[Desktop Entry]\nType=Application\nName=Mbox Hub\nComment=Levels, health and firmware updates for the Mbox 2 Mini\n"
                      "Exec=" + Quoted(HubPath()) + "\nIcon=mbox-hub\nCategories=AudioVideo;Audio;\nStartupWMClass=mbox-hub\n"
                      "Actions=uninstall;\n\n[Desktop Action uninstall]\nName=Uninstall Mbox Hub\nExec=" + Quoted(HubPath()) + " --uninstall\n");
  }
  if (error.empty() && Autostart()) SetAutostart(true, HubPath());
  return error;
}

bool UdevRuleInstalled() { return ReadAll(kRulePath) == kRule; }

std::string InstallUdevRule() {
  if (!UdevRuleInstalled()) {
    if (!MakeFolders(Folder(kRulePath))) return "creating /etc/udev/rules.d failed";
    const std::string error = WriteText(kRulePath, kRule);
    if (!error.empty()) return error;
  }
  ReloadUdev();
  return "";
}

std::string RemoveUdevRule() {
  if (unlink(kRulePath) != 0 && errno != ENOENT) return std::string("removing the USB rule failed: ") + std::strerror(errno);
  ReloadUdev();
  return "";
}

void RemoveHubFiles() {
  SetAutostart(false);
  for (const std::string& path : {MenuEntry(), IconPath(), DataFolder() + "/mbox2-open.bin", HubPath()}) unlink(path.c_str());
  rmdir(DataFolder().c_str());
}

bool Autostart() { return access(AutostartEntry().c_str(), F_OK) == 0; }

void SetAutostart(bool on, const std::string& program) {
  if (!on) {
    unlink(AutostartEntry().c_str());
    return;
  }
  MakeFolders(Folder(AutostartEntry()));
  WriteText(AutostartEntry(), "[Desktop Entry]\nType=Application\nName=Mbox Hub\nExec=" + Quoted(program) +
                                  " --tray\nIcon=mbox-hub\nX-GNOME-Autostart-enabled=true\n");
}
