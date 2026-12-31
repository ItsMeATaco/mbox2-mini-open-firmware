// The Linux program: the graphical installer and Mbox Hub in one file. It's the hub when it's called mbox-hub, as the
// copy it installs is, and the installer otherwise.
//
//   mbox2-mini-setup                       open the installer
//   mbox2-mini-setup --hub ...             the hub, without installing it (hub/app_linux.h)
//   mbox2-mini-setup --demo STATE x.png    save the installer's image in that state (InstallerApp::Demo), exit
//   mbox2-mini-setup --worker [--flash]    run by the installer itself, as root
//   mbox-hub --remove-rule                 run by the hub's uninstall, as root
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "hub/app_linux.h"
#include "hub/setup_linux.h"
#include "hub/sysfs.h"
#include "installer/app.h"
#include "installer/usb_libusb.h"

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_misc.h>

extern char** environ;

namespace {

int Worker(bool flash) {
  // A window that's gone, or a closed terminal, doesn't stop the work.
  for (int s : {SIGPIPE, SIGHUP, SIGINT, SIGTERM}) signal(s, SIG_IGN);
  auto send = [](std::string line) {
    for (char& c : line) {
      if (c == '\n' || c == '\r') c = ' ';
    }
    line += '\n';
    for (size_t done = 0; done < line.size();) {
      const ssize_t n = write(STDOUT_FILENO, line.data() + done, line.size() - done);
      if (n <= 0) return;
      done += static_cast<size_t>(n);
    }
  };
  std::string error;
  std::unique_ptr<UsbSystem> usb = MakeLibusbSystem([&](const std::string& line) { send("log " + line); }, &error);
  if (!usb) {
    send("log libusb: " + error);
    return 1;
  }
  return RunWorker(*usb, flash, true, InstallUdevRule, send);  // the rule first: the new firmware arrives to it
}

class LinuxPlatform : public Platform {
 public:
  Found Scan() override {
    Found found;
    const std::vector<UsbDevice> devices = FindMboxes();
    for (const UsbDevice& d : devices) {
      found.revision = d.release;
      found.mode = d.vendor == 0x1209      ? Mode::Open
                   : d.vendor == 0x0451    ? Mode::TiBoot
                   : d.product == 0x3001   ? Mode::Update
                                           : Mode::Avid;
    }
    if (devices.size() > 1) found.mode = Mode::Several;
    return found;
  }

  bool StartWorker(bool flash, std::string* error) override {
    if (!flash && UdevRuleInstalled()) {
      ready_ = {"system ok"};
      return true;
    }
    const std::string exe = ExePath();
    std::vector<const char*> command;
    denied_ = false;
    if (geteuid() != 0) {
      if (!HaveProgram("pkexec")) {
        *error = "This desktop can't ask for your password (pkexec isn't installed). In a terminal, run: sudo '" + exe + "' --worker" +
                 (flash ? " --flash" : "") + " and then open the installer again.";
        return false;
      }
      command = {"pkexec"};
    }
    command.insert(command.end(), {exe.c_str(), "--worker"});
    if (flash) command.push_back("--flash");
    command.push_back(nullptr);
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) {
      *error = std::string("Starting the installer's helper failed: ") + std::strerror(errno);
      return false;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    const int code = posix_spawnp(&pid_, command[0], &actions, nullptr, const_cast<char* const*>(command.data()), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (code != 0) {
      close(ends[0]);
      pid_ = 0;
      *error = std::string("Starting the installer's helper failed: ") + std::strerror(code);
      return false;
    }
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    pipe_ = ends[0];
    return true;
  }

  bool ReadWorker(std::vector<std::string>* lines) override {
    if (!ready_.empty()) {
      lines->swap(ready_);
      ready_.clear();
      return true;
    }
    if (pipe_ < 0) return false;
    char buffer[4096];
    ssize_t n;
    while ((n = read(pipe_, buffer, sizeof buffer)) > 0) pending_.append(buffer, static_cast<size_t>(n));
    for (size_t end; (end = pending_.find('\n')) != std::string::npos;) {
      lines->push_back(pending_.substr(0, end));
      pending_.erase(0, end + 1);
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return true;
    close(pipe_);
    pipe_ = -1;
    pending_.clear();
    int status = 0;
    waitpid(pid_, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    Log("worker ended with code " + std::to_string(code));
    denied_ = code == 126 || code == 127;  // pkexec's own: dismissed, or not allowed
    return false;
  }

  bool Refused() const override { return denied_; }

  std::string StoppedText() const override {
    return denied_ ? "The installer needs your password (an administrator's) to reach the Mbox. Try again and enter it."
                   : Platform::StoppedText();
  }

  std::string InstallHub() override {
    if (geteuid() == 0) return "start the installer without sudo to add the hub for your own user";
    if (!QuitRunningHub()) return "it's still running: quit it from its tray icon, then try again";
    return InstallHubFiles();
  }

  std::string LaunchHub() override {
    const std::string hub = HubPath();
    const char* const command[] = {hub.c_str(), nullptr};
    return access(hub.c_str(), X_OK) == 0 && Spawn(command) ? "" : "Mbox Hub didn't start. It's in the applications menu.";
  }

  void OpenLog() override { SDL_OpenURL(("file://" + LogPath()).c_str()); }

  void Log(const std::string& line) override {
    MakeFolders(StateFolder());
    std::FILE* file = std::fopen(LogPath().c_str(), "ae");
    if (!file) return;
    char stamp[32] = {};
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    std::fprintf(file, "%s %s\n", stamp, line.c_str());
    std::fclose(file);
  }

  const wchar_t* SystemStepName() const override { return L"USB access for the hub"; }

 private:
  static std::string LogPath() { return StateFolder() + "/install.log"; }
  std::vector<std::string> ready_;
  int pipe_ = -1;
  pid_t pid_ = 0;
  bool denied_ = false;
  std::string pending_;
};

}  // namespace

int main(int argc, char** argv) {
  const std::string first = argc > 1 ? argv[1] : "", called = argv[0];
  if (first == "--worker") return Worker(argc > 2 && !std::strcmp(argv[2], "--flash"));
  if (first == "--remove-rule") {
    const std::string error = RemoveUdevRule();
    if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    return error.empty() ? 0 : 1;
  }
  if (first == "--hub") return RunHub(argc - 1, argv + 1);
  if (called.substr(called.rfind('/') + 1) == "mbox-hub") return RunHub(argc, argv);

  SDL_SetAppMetadata("Mbox 2 Mini installer", MBOX2_VERSION, "mbox2-mini-setup");
  LinuxPlatform platform;
  InstallerApp app(platform, MBOX2_VERSION);
  if (first == "--demo" && argc == 4) {
    app.Demo(argv[2]);
    return SnapshotWindow(app, InstallerApp::kWidth, InstallerApp::kHeight, argv[3]) ? 0 : 1;
  }
  platform.Log("installer " MBOX2_VERSION " opened");
  return RunWindow(app, L"Mbox 2 Mini installer", InstallerApp::kWidth, InstallerApp::kHeight);
}
