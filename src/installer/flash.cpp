#include "installer/flash.h"

#include <cstdio>

namespace {

constexpr int kPollMs = 250;
constexpr int kSwitchTries = 3;
constexpr int kWriteTries = 5;
constexpr uint16_t kDetachMs = 10000;  // the Mbox leaves update mode for good if the reset comes later than this

const char* ModeName(Mode m) {
  static const char* const names[] = {"no Mbox", "Avid's firmware", "Avid's update mode", "the open firmware",
                                      "TI's boot mode", "several Mboxes"};
  return names[static_cast<int>(m)];
}

class Flasher {
 public:
  Flasher(UsbSystem& usb, const Image& image, const FlashEvents& events) : usb_(usb), image_(image), events_(events) {}

  FlashResult Run(int replug_seconds) {
    Report(Step::Checking);
    Found found = usb_.Scan();
    Log(std::string("found: ") + ModeName(found.mode) + ", release " + Hex(found.revision));
    switch (found.mode) {
      case Mode::None: return End(Outcome::NoMbox, "No Mbox 2 Mini found on USB.");
      case Mode::Several: return End(Outcome::SeveralMboxes, "More than one Mbox is plugged in. Leave only one.");
      case Mode::TiBoot:
        return End(Outcome::TiBoot, "The Mbox has no firmware it can start. Only the wired install can repair that.");
      case Mode::Open: {
        FlashResult r = End(Outcome::AlreadyOpen, "The Mbox already runs the open firmware.");
        r.revision = found.revision;
        return r;
      }
      case Mode::Avid: {
        FlashResult r;
        if (!Switch(&r)) return r;
        break;
      }
      case Mode::Update: Log("going on from update mode"); break;
    }
    FlashResult r;
    if (!Write(&r)) return r;
    return Start(replug_seconds);
  }

 private:
  void Report(Step step, int percent = 0) {
    if (events_.step) events_.step(step, percent);
  }
  void Log(const std::string& line) {
    if (events_.log) events_.log(line);
  }
  static std::string Hex(uint16_t bcd) {
    char text[16];
    snprintf(text, sizeof text, "%x.%02x", bcd >> 8, bcd & 0xFF);
    return text;
  }
  FlashResult End(Outcome outcome, std::string detail) {
    Log("result: " + detail);
    FlashResult r;
    r.outcome = outcome;
    r.detail = std::move(detail);
    return r;
  }

  // Waits until the Mbox shows up in `mode`; returns whether it did, and what was there last in *last.
  bool WaitFor(Mode mode, int ms, Found* last) {
    for (int waited = 0;; waited += kPollMs) {
      *last = usb_.Scan();
      if (last->mode == mode) return true;
      if (waited >= ms) return false;
      usb_.Sleep(kPollMs);
    }
  }

  // Avid's firmware -> its update mode. Nothing is written here.
  bool Switch(FlashResult* result) {
    static const char kSafe[] = " Nothing was changed: unplug the Mbox and plug it back in, and it works as before.";
    Report(Step::Switching);
    std::string error;
    for (int attempt = 1; attempt <= kSwitchTries; ++attempt) {
      if (!usb_.Prepare(Mode::Avid, &error)) {
        Log("preparing the update interface: " + error);
        *result = End(Outcome::Untouched, "Couldn't reach the Mbox's update interface (" + error + ")." + kSafe);
        return false;
      }
      {
        auto runtime = usb_.Open(Mode::Avid, &error);
        dfu::Status s;
        if (!runtime) {
          Log("opening the update interface: " + error);
        } else {
          if (dfu::GetStatus(*runtime, &s, &error)) Log(std::string("normal mode reports ") + dfu::StateName(s.state));
          if (!dfu::Detach(*runtime, kDetachMs, &error)) Log("DFU_DETACH: " + error);
        }
      }
      if (!usb_.Reset(Mode::Avid, &error)) Log("USB reset: " + error);
      Found last;
      if (WaitFor(Mode::Update, 15000, &last)) return true;
      Log(std::string("attempt ") + std::to_string(attempt) + ": still " + ModeName(last.mode));
      if (last.mode != Mode::Avid) break;
    }
    *result = End(Outcome::Untouched, std::string("The Mbox didn't switch to its update mode.") + kSafe);
    return false;
  }

  // Update mode. From the first block to the last, only power loss can hurt: after an error or a USB reset the
  // update mode is still there, and takes the image again from the start.
  bool Write(FlashResult* result) {
    bool written = false;  // whether any block may have reached the chip
    std::string error = "no answer";
    Report(Step::Writing, 0);
    for (int attempt = 1; attempt <= kWriteTries; ++attempt) {
      if (attempt > 1) {
        Log("trying again (" + std::to_string(attempt) + " of " + std::to_string(kWriteTries) + ")");
        usb_.Sleep(1000);
      }
      Found last;
      if (!WaitFor(Mode::Update, 10000, &last)) {
        error = std::string("update mode is gone: ") + ModeName(last.mode);
        if (last.mode == Mode::Open) return true;  // it restarted into the new firmware already
        if (last.mode == Mode::Avid && !written) break;
        continue;
      }
      if (!usb_.Prepare(Mode::Update, &error)) {
        Log("preparing update mode: " + error);
        continue;
      }
      auto usb = usb_.Open(Mode::Update, &error);
      if (!usb) {
        Log("opening update mode: " + error);
        continue;
      }
      int shown = -1;
      dfu::DownloadResult r = dfu::Download(
          *usb, image_.bytes, kTransferSize,
          [&](size_t done, size_t total) {
            int percent = static_cast<int>(done * 100 / total);
            if (percent != shown) Report(Step::Writing, shown = percent);
          },
          [&](const std::string& line) { Log(line); });
      if (r.sent_any) written = true;
      if (r.ok) return true;
      error = r.error;
      Log("the write stopped: " + error);
    }
    if (written) {
      *result = End(Outcome::Incomplete, "Writing the firmware didn't finish (" + error +
                                             "). Leave the Mbox plugged in and try again: it can still be completed.");
    } else {
      *result = End(Outcome::Untouched, "The Mbox didn't take the firmware (" + error +
                                            "). Nothing was changed: unplug it and plug it back in, and it works as "
                                            "before.");
    }
    return false;
  }

  FlashResult Start(int replug_seconds) {
    Report(Step::Starting);
    std::string error;
    Found last = usb_.Scan();
    if (last.mode == Mode::Update && !usb_.Reset(Mode::Update, &error)) Log("USB reset: " + error);
    if (!WaitFor(Mode::Open, 15000, &last)) {
      Log(std::string("after the reset: ") + ModeName(last.mode));
      Report(Step::Replug);
      if (!WaitFor(Mode::Open, replug_seconds * 1000, &last)) {
        if (last.mode == Mode::TiBoot) {
          return End(Outcome::TiBoot, "The Mbox has no firmware it can start. Only the wired install can repair that.");
        }
        return End(Outcome::NotStarted, std::string("The firmware was written, but the Mbox hasn't started it (it shows ") +
                                            ModeName(last.mode) + "). Unplug it, wait 15 seconds and plug it back in.");
      }
    }
    FlashResult r = End(Outcome::Installed, "The Mbox runs the open firmware v" + Hex(last.revision) + ".");
    r.revision = last.revision;
    Report(Step::Done);
    return r;
  }

  static constexpr uint16_t kTransferSize = 8;  // wTransferSize in both of Avid's DFU functional descriptors

  UsbSystem& usb_;
  const Image& image_;
  const FlashEvents& events_;
};

}  // namespace

FlashResult Flash(UsbSystem& usb, const Image& image, const FlashEvents& events, int replug_seconds) {
  return Flasher(usb, image, events).Run(replug_seconds);
}
