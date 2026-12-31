#include "hub/app_linux.h"

#include <SDL3/SDL.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

#include "hub/analyzer.h"
#include "hub/device_link.h"
#include "hub/model.h"
#include "hub/setup_linux.h"
#include "hub/sound_server.h"
#include "hub/sysfs.h"
#include "hub/text.h"
#include "hub/ui.h"
#include "ui/window_sdl.h"

namespace {

constexpr float kWidth = 1080.0f, kHeight = 840.0f;
constexpr Uint64 kNotifyIntervalMs = 60000;  // at most one dropout notification a minute
constexpr Uint64 kFirstCheckMs = 20000, kCheckIntervalMs = 24ull * 3600000;

class Logger {
 public:
  explicit Logger(const char* name) : path_(StateFolder() + "/" + name) {
    MakeFolders(StateFolder());
    file_ = std::fopen(path_.c_str(), "ae");
  }
  ~Logger() {
    if (file_) std::fclose(file_);
  }
  void Write(const std::string& message) {
    std::lock_guard lock(mutex_);
    if (!file_) return;
    const std::tm local = LocalTime(std::time(nullptr));
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &local);
    std::fprintf(file_, "%s %s\n", stamp, message.c_str());
    std::fflush(file_);
  }
  const std::string& Path() const { return path_; }

 private:
  std::mutex mutex_;
  std::string path_;
  std::FILE* file_ = nullptr;
};

// ~/.config/mbox-hub/settings: one key=value a line.
class Settings {
 public:
  Settings() {
    std::ifstream file(ConfigFolder() + "/settings");
    for (std::string line; std::getline(file, line);) {
      const size_t at = line.find('=');
      if (at != std::string::npos) values_[line.substr(0, at)] = line.substr(at + 1);
    }
  }
  std::string Get(const std::string& key, const std::string& fallback = "") const {
    auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
  }
  int Number(const std::string& key, int fallback) const { return std::atoi(Get(key, std::to_string(fallback)).c_str()); }
  void Set(const std::string& key, const std::string& value) {
    values_[key] = value;
    MakeFolders(ConfigFolder());
    std::ofstream file(ConfigFolder() + "/settings");
    for (const auto& [k, v] : values_) file << k << '=' << v << '\n';
  }

 private:
  std::map<std::string, std::string> values_;
};

// One hub per user: it listens on a socket for the words of a second launch ("show", "quit").
class Instance {
 public:
  ~Instance() {
    if (socket_ < 0) return;
    close(socket_);
    unlink(Address().sun_path);
  }
  static bool Tell(const char* word) {
    const int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const sockaddr_un address = Address();
    const bool ok = s >= 0 && connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
                    send(s, word, std::strlen(word), MSG_NOSIGNAL) > 0;
    if (s >= 0) close(s);
    return ok;
  }
  void Listen() {
    const sockaddr_un address = Address();
    unlink(address.sun_path);  // Tell() found nobody behind it
    socket_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (socket_ >= 0 && (bind(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 || listen(socket_, 4) != 0)) {
      close(socket_);
      socket_ = -1;
    }
  }
  std::string Take() {
    const int s = socket_ < 0 ? -1 : accept4(socket_, nullptr, nullptr, SOCK_CLOEXEC);
    if (s < 0) return "";
    char word[16] = {};
    pollfd wait{s, POLLIN, 0};
    const ssize_t n = poll(&wait, 1, 200) > 0 ? read(s, word, sizeof word - 1) : 0;
    close(s);
    return n > 0 ? word : "";
  }

 private:
  static sockaddr_un Address() {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const char* folder = std::getenv("XDG_RUNTIME_DIR");
    std::string path;
    if (folder && folder[0] == '/') {
      path = std::string(folder) + "/mbox-hub.sock";
    } else {
      MakeFolders(StateFolder());
      path = StateFolder() + "/socket";
    }
    std::snprintf(address.sun_path, sizeof address.sun_path, "%s", path.c_str());
    return address;
  }
  int socket_ = -1;
};

// The latest release on GitHub, asked with curl. The hub only points to it; the installer in it does the update.
class ReleaseCheck {
 public:
  ~ReleaseCheck() {
    if (thread_.joinable()) thread_.join();
  }
  void Start() {
    if (running_) return;
    if (thread_.joinable()) thread_.join();
    running_ = true;
    thread_ = std::thread([this] {
      std::string reply;
      if (std::FILE* pipe = popen("curl -fsSL --max-time 15 -H 'Accept: application/vnd.github+json' "
                                  "'https://api.github.com/repos/" MBOX2_REPOSITORY "/releases/latest' 2>/dev/null", "re")) {
        char buffer[4096];
        for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, pipe)) > 0 && reply.size() < 1 << 20;) reply.append(buffer, n);
        pclose(pipe);
      }
      const std::string tag = Field(reply, "tag_name");
      {
        std::lock_guard lock(mutex_);
        if (!tag.empty()) tag_ = tag;
      }
      running_ = false;
    });
  }
  std::string Tag() const {
    std::lock_guard lock(mutex_);
    return tag_;
  }

 private:
  // A plain string value; tags hold no escapes, and anything else isn't a tag.
  static std::string Field(const std::string& json, const std::string& key) {
    size_t at = json.find("\"" + key + "\"");
    if (at == std::string::npos) return "";
    at = json.find('"', json.find(':', at));
    const size_t end = at == std::string::npos ? at : json.find('"', at + 1);
    if (end == std::string::npos) return "";
    const std::string value = json.substr(at + 1, end - at - 1);
    const bool plain = !value.empty() && value.size() < 32 &&
                       value.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-_") == std::string::npos;
    return plain ? value : "";
  }
  std::thread thread_;
  std::atomic<bool> running_{false};
  mutable std::mutex mutex_;
  std::string tag_;
};

class HubApp {
 public:
  int Run(int argc, char** argv);

 private:
  void UpdateModel();
  void OnChanged();
  void Second();
  void Frame();
  void Click(Hit hit);
  void SetView(View view, int source);
  void ToggleSide();
  void SetImage(const std::wstring& path);
  void ChooseImage();
  void Install();
  void Show();
  void Hide();
  void MetersVisible();
  void MakeTray();
  void Notify(const std::string& title, const std::string& text);
  void Message(const std::string& title, const std::string& text, bool error);
  bool Ask(const std::string& text, const char* yes);
  bool Seen() const { return snapshot_ || window_.Visible(); }
  static void SDLCALL OnFile(void* user, const char* const* files, int filter);

  Logger log_{"hub.log"}, dropout_log_{"dropouts.log"};
  Settings settings_;
  Instance instance_;
  SdlWindow window_;
  Ui ui_;
  UiModel model_;
  Analyzer analyzer_;
  SoundServer sound_;
  ReleaseCheck release_;
  DeviceLink link_;
  DeviceLink::Status status_;
  std::atomic<bool> changed_{true};
  std::mutex mutex_;                              // the two below, from other threads
  std::vector<DeviceLink::Dropout> dropouts_;
  std::wstring chosen_;                           // from the file dialog

  std::time_t started_ = std::time(nullptr);
  FirmwareImage image_;
  std::wstring image_path_;
  std::string image_problem_;
  std::time_t image_time_ = 0;
  DeviceLink::Install::State install_state_ = DeviceLink::Install::State::Idle;
  uint32_t reset_count_ = 0;
  Uint64 last_notify_ = 0, last_check_ = 0;
  int unnotified_ = 0;
  Hit hover_ = Hit::None;
  SDL_Tray* tray_ = nullptr;
  SDL_TrayEntry* tray_reset_ = nullptr;
  bool snapshot_ = false, quit_ = false;
};

std::time_t Modified(const std::wstring& path) {
  struct stat info{};
  return stat(Narrow(path).c_str(), &info) == 0 ? info.st_mtime : 0;
}

void HubApp::Notify(const std::string& title, const std::string& text) {
  log_.Write(title + ": " + text);
  if (snapshot_) return;
  const char* const command[] = {"notify-send", "--app-name=Mbox Hub", "--icon=mbox-hub", "--", title.c_str(), text.c_str(), nullptr};
  if (HaveProgram("notify-send")) Spawn(command);
}

void HubApp::Message(const std::string& title, const std::string& text, bool error) {
  if (window_.Visible()) {
    SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, title.c_str(), text.c_str(), window_.Get());
  }
}

bool HubApp::Ask(const std::string& text, const char* yes) {
  const SDL_MessageBoxButtonData buttons[] = {
      {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"}, {0, 1, yes}};
  const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, window_.Get(), "Mbox Hub", text.c_str(), 2, buttons, nullptr};
  int chosen = 0;
  return SDL_ShowMessageBox(&box, &chosen) && chosen == 1;
}

void HubApp::SetImage(const std::wstring& path) {
  image_path_ = path;
  image_ = {};
  image_problem_.clear();
  image_time_ = path.empty() ? 0 : Modified(path);
  if (!path.empty()) image_problem_ = LoadFirmwareImage(path, &image_);
}

void SDLCALL HubApp::OnFile(void* user, const char* const* files, int) {
  if (!files || !files[0]) return;
  HubApp& app = *static_cast<HubApp*>(user);
  std::lock_guard lock(app.mutex_);
  app.chosen_ = Widen(files[0]);
}

void HubApp::ChooseImage() {
  static const SDL_DialogFileFilter filters[] = {{"Firmware images", "bin"}, {"All files", "*"}};
  const std::string start = Narrow(image_path_);
  SDL_ShowOpenFileDialog(OnFile, this, window_.Get(), filters, 2, start.empty() ? nullptr : start.c_str(), false);
}

void HubApp::Install() {
  SetImage(image_path_);  // what's in the file now
  if (image_problem_.empty() && !image_path_.empty() && status_.maintenance == DeviceLink::Maintenance::Ready &&
      Ask(Narrow(InstallQuestion(image_, image_path_, status_.firmware)), "Install") && link_.StartInstall(image_)) {
    install_state_ = DeviceLink::Install::State::Running;
    log_.Write("Install requested: " + Narrow(image_path_));
  }
  OnChanged();
}

void HubApp::SetView(View view, int source) {
  if (view == model_.view && source == model_.source) return;
  settings_.Set("view", std::to_string(static_cast<int>(view)));
  settings_.Set("source", std::to_string(source));
  model_.view = view;
  model_.source = source;
  model_.spectrum = {};
  model_.phase = {};
  analyzer_.Select(view, source);
  MetersVisible();
}

// The inputs are recorded only while something on screen shows them.
void HubApp::MetersVisible() {
  const bool seen = Seen();
  const bool inputs = model_.view == View::Levels || (model_.view != View::Loudness && model_.source == 1);
  sound_.SetWanted(seen && inputs, seen);
}

void HubApp::ToggleSide() {
  int w = 0, h = 0;
  SDL_GetWindowSize(window_.Get(), &w, &h);
  const PointF size = window_.ToDips(static_cast<float>(w), static_cast<float>(h));
  model_.side_open = !model_.side_open;
  settings_.Set("panel", model_.side_open ? "1" : "0");
  window_.SetMinimum(Ui::MinWidth(model_.side_open), Ui::MinHeight(model_.side_open, false));
  if (!(SDL_GetWindowFlags(window_.Get()) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN))) {
    window_.SetSize(size.x + (model_.side_open ? Ui::kSideWidth : -Ui::kSideWidth), size.y);
  }
}

void HubApp::Click(Hit hit) {
  switch (hit) {
    case Hit::ResetClips:
      for (MeterView& meter : model_.meters) meter.clip = false;
      break;
    case Hit::ChooseImage: ChooseImage(); break;
    case Hit::Install: Install(); break;
    case Hit::OpenLog: SDL_OpenURL(("file://" + dropout_log_.Path()).c_str()); break;
    case Hit::Startup: SetAutostart(!Autostart()); break;
    case Hit::Settings: ToggleSide(); break;
    case Hit::Update: SDL_OpenURL("https://github.com/" MBOX2_REPOSITORY "/releases/latest"); break;
    case Hit::ResetConverters:
      if (link_.ResetConverters()) log_.Write("Converter reset requested");
      break;
    case Hit::ResetLoudness: analyzer_.ResetLoudness(); break;
    case Hit::ViewLevels:
    case Hit::ViewLoudness:
    case Hit::ViewSpectrum:
    case Hit::ViewPhase: SetView(static_cast<View>(static_cast<int>(hit) - static_cast<int>(Hit::ViewLevels)), model_.source); break;
    case Hit::SourceOutput:
    case Hit::SourceInputs: SetView(model_.view, hit == Hit::SourceInputs ? 1 : 0); break;
    case Hit::Smoothing6:
    case Hit::Smoothing3:
      model_.smoothing = hit == Hit::Smoothing3 ? 1 : 0;
      analyzer_.SetSmoothing(model_.smoothing);
      settings_.Set("smoothing", std::to_string(model_.smoothing));
      break;
    default: return;
  }
  UpdateModel();
}

void HubApp::UpdateModel() {
  using State = DeviceLink::Install::State;
  ModelInput input{status_, started_, image_, image_path_, image_problem_, FileName(Widen(dropout_log_.Path()))};
  input.inputs_live = sound_.InputsLive();
  input.outputs_found = sound_.OutputsFound();
  input.inputs_note = sound_.InputsNote();
  input.output_note = sound_.OutputNote();
  FillModel(input, &model_);
  const std::string tag = release_.Tag();
  model_.update = !tag.empty() && CompareVersions(Widen(tag), L"" MBOX2_VERSION) > 0 ? L"Get " + Widen(tag) : L"";
  model_.show_daw = false;
  model_.startup_label = L"Start when you log in";
  model_.startup = Autostart();
  model_.startup_note = tray_ ? L"In the tray, for this user" : L"In the background, for this user";
  const bool open = status_.presence == DeviceLink::Presence::OpenFirmware;
  model_.side_attention = model_.fw_busy || (status_.install.state == State::Done && status_.install.replug) ||
                          status_.install.state == State::Failed ||
                          (open && model_.fw_image_ok && !image_.avid && image_.version > FirmwareNumber(status_.firmware));
}

void HubApp::OnChanged() {
  using State = DeviceLink::Install::State;
  status_ = link_.GetStatus();
  const State state = status_.install.state;
  if (state != install_state_) {
    install_state_ = state;
    if (state == State::Done) {
      const std::string text = "Firmware " + Narrow(Version(status_.install.version)) + " is installed and the Mbox rebooted into it. " +
                               (status_.install.replug ? "Unplug the Mbox and plug it back in before listening."
                                                       : "Sound is back in a few seconds.");
      Notify("Firmware installed", text);
      UpdateModel();
      Message("Firmware installed", text, false);
    } else if (state == State::Failed) {
      Notify("Firmware install failed", status_.install.error);
      UpdateModel();
      Message("Firmware install failed", status_.install.error + "\n\nKeep the Mbox plugged in and install again.", true);
    }
  }
  if (status_.reset.count != reset_count_) {
    reset_count_ = status_.reset.count;
    if (!status_.reset.error.empty()) Notify("Converter reset failed", status_.reset.error);
  }
  if (tray_reset_) SDL_SetTrayEntryEnabled(tray_reset_, status_.can_reset);
  UpdateModel();
}

void HubApp::Second() {
  if (!image_path_.empty() && Modified(image_path_) != image_time_) SetImage(image_path_);
  int card = -1;
  for (const UsbDevice& device : FindMboxes()) {
    if (IsOpenFirmware(device)) card = SoundCard(device);
  }
  const int play = status_.system_play_rate, record = status_.system_rec_rate;
  sound_.Refresh(card, static_cast<uint32_t>(play ? play : record));
  const Uint64 now = SDL_GetTicks();
  if (!snapshot_ && settings_.Number("check_for_updates", 1) && now >= kFirstCheckMs &&
      (!last_check_ || now - last_check_ >= kCheckIntervalMs)) {
    last_check_ = now;
    release_.Start();
  }
  std::vector<DeviceLink::Dropout> dropouts;
  {
    std::lock_guard lock(mutex_);
    dropouts.swap(dropouts_);
  }
  for (const DeviceLink::Dropout& dropout : dropouts) {
    dropout_log_.Write(dropout.text);
    if (dropout.continuation) continue;
    if (last_notify_ && now - last_notify_ < kNotifyIntervalMs) {
      ++unnotified_;
      continue;
    }
    std::string text = Narrow(Clock(dropout.time)) + ": " + dropout.text + ".";
    if (unnotified_) text += " (" + std::to_string(unnotified_) + " more since the last notice.)";
    Notify("Mbox dropout", text);
    last_notify_ = now;
    unnotified_ = 0;
  }
  OnChanged();
}

void HubApp::Frame() {
  static Uint64 last = SDL_GetTicksNS();
  const Uint64 now = SDL_GetTicksNS();
  const float dt = std::min(0.25f, static_cast<float>(now - last) / 1e9f);
  last = now;
  float peaks[4];
  sound_.Read(peaks, [&](const float* stereo, size_t frames, uint32_t rate) { analyzer_.Output(stereo, frames, rate); },
              [&](const float* stereo, size_t frames, uint32_t rate) { analyzer_.Inputs(stereo, frames, rate); });
  analyzer_.Fill(dt, &model_);
  UpdateMeters(peaks, dt, &model_);
}

void HubApp::Show() {
  SDL_ShowWindow(window_.Get());
  SDL_RestoreWindow(window_.Get());
  SDL_RaiseWindow(window_.Get());
  MetersVisible();
}

// Without a tray icon there'd be no way back but a second launch, so closing the window quits then.
void HubApp::Hide() {
  if (!tray_) {
    quit_ = true;
    return;
  }
  SDL_HideWindow(window_.Get());
  MetersVisible();
  if (!settings_.Number("told_about_tray", 0)) {
    settings_.Set("told_about_tray", "1");
    Notify("Mbox Hub is still running", "It watches for dropouts from the tray. Quit it from its tray icon.");
  }
}

void HubApp::MakeTray() {
  SDL_Surface* icon = LoadIcon();
  SDL_Surface* small = icon ? SDL_ScaleSurface(icon, 64, 64, SDL_SCALEMODE_LINEAR) : nullptr;
  tray_ = SDL_CreateTray(small, "Mbox Hub");
  SDL_DestroySurface(small);
  SDL_DestroySurface(icon);
  SDL_TrayMenu* menu = tray_ ? SDL_CreateTrayMenu(tray_) : nullptr;
  if (!menu) return;
  auto add = [&](const char* label, SDL_TrayCallback callback) {
    SDL_TrayEntry* entry = SDL_InsertTrayEntryAt(menu, -1, label, SDL_TRAYENTRY_BUTTON);
    if (entry) SDL_SetTrayEntryCallback(entry, callback, this);
    return entry;
  };
  add("Open Mbox Hub", [](void* app, SDL_TrayEntry*) { static_cast<HubApp*>(app)->Show(); });
  tray_reset_ = add("Reset converters", [](void* app, SDL_TrayEntry*) { static_cast<HubApp*>(app)->Click(Hit::ResetConverters); });
  SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
  add("Quit", [](void* app, SDL_TrayEntry*) { static_cast<HubApp*>(app)->quit_ = true; });
}

int HubApp::Run(int argc, char** argv) {
  bool tray = false;
  std::string snapshot;
  int view = settings_.Number("view", 0), panel = settings_.Number("panel", 0);
  double delay = 3.0;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i], next = i + 1 < argc ? argv[i + 1] : "";
    if (arg == "--tray") tray = true;
    if (arg == "--snapshot") snapshot = next;
    if (arg == "--delay") delay = std::atof(next.c_str());
    if (arg == "--panel") panel = next == "open";
    if (arg == "--view") {
      const char* const views[] = {"levels", "loudness", "spectrum", "phase"};
      for (int v = 0; v < 4; ++v) {
        if (next == views[v]) view = v;
      }
    }
  }
  snapshot_ = !snapshot.empty();
  if (!snapshot_) {
    if (Instance::Tell("show")) return 0;
    instance_.Listen();
  }
  log_.Write("---- Mbox Hub " MBOX2_VERSION " started");
  model_.view = static_cast<View>(std::clamp(view, 0, 3));
  model_.source = settings_.Number("source", 0) ? 1 : 0;
  model_.smoothing = settings_.Number("smoothing", 0) ? 1 : 0;
  model_.side_open = panel != 0;
  model_.show_daw = false;
  analyzer_.Select(model_.view, model_.source);
  analyzer_.SetSmoothing(model_.smoothing);

  std::string error;
  const float width = model_.side_open ? kWidth : kWidth - Ui::kSideWidth;
  if (!window_.Create("Mbox Hub", width, kHeight, true, tray || snapshot_, &error)) {
    log_.Write("Can't open the window: " + error);
    std::fprintf(stderr, "Mbox Hub can't open its window: %s\n", error.c_str());
    return 1;
  }
  window_.SetMinimum(Ui::MinWidth(model_.side_open), Ui::MinHeight(model_.side_open, false));
  if (!snapshot_) MakeTray();
  if (tray && !tray_) log_.Write("No tray on this desktop: open the window by starting Mbox Hub again");

  const std::wstring bundled = Widen(DataFolder() + "/mbox2-open.bin");
  std::wstring image = Widen(settings_.Get("firmware_image"));
  FirmwareImage chosen, newest;
  const bool usable = !image.empty() && LoadFirmwareImage(image, &chosen).empty();
  if (LoadFirmwareImage(bundled, &newest).empty() && (!usable || (!chosen.avid && chosen.version < newest.version))) image = bundled;
  if (Modified(image)) SetImage(image);

  link_.Start([this] { changed_ = true; }, [this](const std::string& line) { log_.Write(line); },
              [this](const DeviceLink::Dropout& dropout) {
                std::lock_guard lock(mutex_);
                dropouts_.push_back(dropout);
              });
  MetersVisible();

  const Uint64 begin = SDL_GetTicks();
  Uint64 second = 0;
  while (!quit_) {
    SDL_Event event;
    const bool seen = Seen();
    bool any = SDL_WaitEventTimeout(&event, seen ? 1 : 200);
    for (; any && !quit_; any = SDL_PollEvent(&event)) {
      switch (event.type) {
        case SDL_EVENT_QUIT: quit_ = true; break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: Hide(); break;
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_HIDDEN:
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_RESTORED: MetersVisible(); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: hover_ = Hit::None; break;
        case SDL_EVENT_MOUSE_MOTION:
          hover_ = ui_.HitTest(window_.ToDips(event.motion.x, event.motion.y));
          window_.SetHand(hover_ != Hit::None);
          break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if (event.button.button == SDL_BUTTON_LEFT) Click(ui_.HitTest(window_.ToDips(event.button.x, event.button.y)));
          break;
        default: break;
      }
    }
    const std::string word = instance_.Take();
    if (word == "show") Show();
    if (word == "quit") {
      if (status_.install.state != DeviceLink::Install::State::Running) quit_ = true;
    }
    std::wstring file;
    {
      std::lock_guard lock(mutex_);
      file.swap(chosen_);
    }
    if (!file.empty()) {
      SetImage(file);
      settings_.Set("firmware_image", Narrow(file));
      changed_ = true;
    }
    const Uint64 now = SDL_GetTicks();
    if (!second || now - second >= 1000) {
      second = now;
      Second();
    } else if (changed_.exchange(false)) {
      OnChanged();
    }
    if (!Seen()) continue;
    Frame();
    if (snapshot_) {
      if (now - begin >= delay * 1000) {
        const bool ok = window_.Snapshot([&](Canvas& c) { ui_.Draw(c, model_, Hit::None); }, width, kHeight, snapshot);
        log_.Write(std::string("snapshot: ") + (ok ? "saved" : SDL_GetError()));
        link_.Stop();
        return ok ? 0 : 1;
      }
    } else {
      window_.Paint([&](Canvas& c) { ui_.Draw(c, model_, hover_); });
    }
    const Uint64 spent = SDL_GetTicks() - now;
    if (spent < 32) SDL_Delay(static_cast<Uint32>(32 - spent));
  }
  if (status_.install.state == DeviceLink::Install::State::Running) {
    log_.Write("Waiting for the firmware install to finish before quitting");
  }
  link_.Stop();  // an install that runs is finished first
  log_.Write("---- Mbox Hub stopped");
  if (tray_) SDL_DestroyTray(tray_);
  return 0;
}

int Uninstall() {
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return 1;
  const SDL_MessageBoxButtonData buttons[] = {
      {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"}, {0, 1, "Remove"}};
  const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Mbox Hub",
                               "Remove Mbox Hub?\n\nThe Mbox keeps the open firmware and still works as a sound device.", 2, buttons, nullptr};
  int chosen = 0;
  if (!SDL_ShowMessageBox(&box, &chosen) || chosen != 1) return 1;
  if (!QuitRunningHub()) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Mbox Hub", "Mbox Hub is still running. Quit it from its tray icon first.", nullptr);
    return 1;
  }
  if (UdevRuleInstalled() && HaveProgram("pkexec")) {
    const std::string exe = ExePath();
    const char* const remove[] = {"pkexec", exe.c_str(), "--remove-rule", nullptr};
    if (SDL_Process* process = SDL_CreateProcess(remove, false)) {
      SDL_WaitProcess(process, true, nullptr);
      SDL_DestroyProcess(process);
    }
  }
  RemoveHubFiles();
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Mbox Hub", "Mbox Hub was removed.", nullptr);
  return 0;
}

}  // namespace

bool QuitRunningHub() {
  if (!Instance::Tell("quit")) return true;
  for (int i = 0; i < 50; ++i) {
    usleep(100000);
    if (!Instance::Tell("quit")) return true;
  }
  return false;
}

int RunHub(int argc, char** argv) {
  SDL_SetAppMetadata("Mbox Hub", MBOX2_VERSION, "mbox-hub");
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--uninstall")) return Uninstall();
  }
  int code;
  {
    HubApp app;
    code = app.Run(argc, argv);
  }
  SDL_Quit();
  return code;
}
