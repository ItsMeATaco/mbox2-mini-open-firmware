// The first install of the open firmware on a stock Mbox 2 Mini over USB, through the update (DFU) mode of Avid's
// own firmware: no wires, no soldering. The sequence is the same on every system; UsbSystem is what differs
// (usb_win.cpp for Windows, usb_libusb.cpp for Linux and macOS, a simulation in flash_test.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "installer/dfu.h"
#include "installer/image.h"

enum class Mode {
  None,    // no Mbox on USB
  Avid,    // Avid's firmware, 0DBA:3000 (the full-size Mbox 2 looks the same)
  Update,  // Avid's update mode, 0DBA:3001
  Open,    // the open firmware
  TiBoot,  // 0451:3200: the chip found no firmware it can start
  Several  // more than one of these
};

struct Found {
  Mode mode = Mode::None;
  uint16_t revision = 0;  // bcdDevice
};

class UsbSystem {
 public:
  virtual ~UsbSystem() = default;
  virtual Found Scan() = 0;
  // Makes the DFU interface of the Mbox in this mode usable: on Windows, puts Microsoft's WinUSB driver on it.
  virtual bool Prepare(Mode mode, std::string* error) = 0;
  virtual std::unique_ptr<dfu::Transport> Open(Mode mode, std::string* error) = 0;
  // A USB reset of the Mbox in this mode. No Transport may be open.
  virtual bool Reset(Mode mode, std::string* error) = 0;
  virtual void Sleep(uint32_t ms) = 0;
};

enum class Step { Checking, Switching, Writing, Starting, Replug, Done };

enum class Outcome {
  Installed,
  AlreadyOpen,    // it already runs the open firmware
  NoMbox,
  SeveralMboxes,
  TiBoot,
  Untouched,      // failed before anything was written: a replug brings Avid's firmware back
  Incomplete,     // the chip holds part of the firmware, and update mode still runs: don't unplug, try again
  NotStarted,     // written completely, but the open firmware hasn't shown up
};

struct FlashEvents {
  std::function<void(Step step, int percent)> step;      // percent: only Step::Writing
  std::function<void(const std::string& line)> log;
};

struct FlashResult {
  Outcome outcome = Outcome::Untouched;
  std::string detail;     // for the user, one or two sentences
  uint16_t revision = 0;  // of the open firmware that started
};

// Waits up to `replug_seconds` for a replug when the Mbox doesn't restart into the new firmware by itself.
FlashResult Flash(UsbSystem& usb, const Image& image, const FlashEvents& events, int replug_seconds = 300);
