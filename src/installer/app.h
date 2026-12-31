// The graphical installer: finds the Mbox, puts the open firmware on it, and installs Mbox Hub. The window runs as
// the user; what needs administrator rights (or root) runs in a second copy of the program, the worker, which reports
// back in lines of text:
//   step STEP PERCENT          (flash.h's Step)
//   log TEXT
//   flash OUTCOME REVISION TEXT  (flash.h's Outcome)
//   system ok | system TEXT    the ASIO driver on Windows, the USB access rule on Linux
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "installer/flash.h"
#include "ui/window.h"

// What differs between systems (app_win.cpp, app_linux.cpp).
class Platform {
 public:
  virtual ~Platform() = default;
  virtual Found Scan() = 0;
  // Starts the worker, with the system's permission prompt. `flash`: write the firmware, not only the system part.
  virtual bool StartWorker(bool flash, std::string* error) = 0;
  // The worker's new lines. False once it has ended and everything was read.
  virtual bool ReadWorker(std::vector<std::string>* lines) = 0;
  // For the user, when it ended without saying how the job went.
  virtual bool Refused() const { return false; }  // it never ran: permission was refused
  virtual std::string StoppedText() const { return "The installer's helper stopped before it was done. Leave the Mbox plugged in and try again."; }
  virtual std::string InstallHub() = 0;  // for this user; empty when it worked
  virtual std::string LaunchHub() = 0;
  virtual void OpenLog() = 0;
  virtual void Log(const std::string& line) = 0;
  virtual const wchar_t* SystemStepName() const = 0;
};

// The worker's job. `system_part` returns an empty string when it worked.
int RunWorker(UsbSystem& usb, bool flash, bool system_part_first, const std::function<std::string()>& system_part,
              const std::function<void(const std::string&)>& send);

class InstallerApp : public WindowHost {
 public:
  static constexpr float kWidth = 560.0f, kHeight = 596.0f;

  InstallerApp(Platform& platform, std::string version);
  void Draw(Canvas& canvas) override;
  bool Hover(PointF at) override;
  void Click(PointF at) override;
  void Tick() override;
  bool MayClose() override { return page_ != Page::Working; }
  void Demo(const std::string& state);  // for snapshots

 private:
  enum class Page { Ready, Working, Done, Failed };
  enum class Mark { Waiting, Active, Done, Failed, Skipped };
  struct Row {
    std::wstring name, note;
    Mark mark = Mark::Waiting;
  };

  void Start();
  void Line(const std::string& line);
  void Finish();
  bool CanStart() const;
  void DrawRow(Canvas& c, const Row& row, float y);

  Platform& platform_;
  std::string version_;
  int bundled_ = 0;  // the built-in firmware's version
  Page page_ = Page::Ready;
  Found found_;
  bool confirmed_ = false;  // it's the Mini
  bool untouched_ = false;  // the install failed before it changed anything on the Mbox
  bool flash_ = false;
  Step step_ = Step::Checking;
  int percent_ = 0, ticks_ = 0;
  bool flash_ok_ = false, system_ok_ = false, have_flash_ = false, have_system_ = false;
  std::wstring title_, text_, error_;
  Row rows_[3];  // firmware, hub, system part
  PointF mouse_{-1, -1};
  RectF primary_, secondary_, check_;
};
