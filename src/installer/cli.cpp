// mbox2-install: the command-line installer, on Windows, Linux and macOS.
//
//   mbox2-install             install the open firmware on a stock Mbox 2 Mini
//   mbox2-install --scan      say what's plugged in, and change nothing
//   --yes                     don't ask whether it's the Mini
//   --log FILE                also write everything to FILE
//
// Returns 0 when the open firmware runs, 1 when nothing was changed, 2 when the Mbox needs attention.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "installer/firmware.h"
#include "installer/flash.h"
#ifdef _WIN32
#include "installer/usb_win.h"
#else
#include "installer/usb_libusb.h"
#endif

namespace {

FILE* g_log = nullptr;

void Log(const std::string& line) {
  std::printf("  %s\n", line.c_str());
  std::fflush(stdout);
  if (!g_log) return;
  char stamp[32] = {};
  const std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof stamp, "%H:%M:%S", std::localtime(&now));
  std::fprintf(g_log, "%s %s\n", stamp, line.c_str());
  std::fflush(g_log);
}

const char* Describe(Mode mode) {
  switch (mode) {
    case Mode::None: return "no Mbox 2 Mini";
    case Mode::Avid: return "an Mbox 2 with Avid's firmware";
    case Mode::Update: return "an Mbox 2 in Avid's update mode";
    case Mode::Open: return "an Mbox 2 Mini with the open firmware";
    case Mode::TiBoot: return "a TUSB3200 with no firmware it can start";
    case Mode::Several: return "more than one Mbox";
  }
  return "";
}

std::unique_ptr<UsbSystem> MakeUsb(std::string* error) {
#ifdef _WIN32
  (void)error;
  return std::make_unique<fi::WindowsUsb>(Log);
#else
  return MakeLibusbSystem(Log, error);
#endif
}

int Usage() {
  std::fputs("usage: mbox2-install [--scan] [--yes] [--log FILE]\n", stderr);
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  bool scan = false, yes = false;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--scan")) {
      scan = true;
    } else if (!std::strcmp(argv[i], "--yes")) {
      yes = true;
    } else if (!std::strcmp(argv[i], "--log") && i + 1 < argc) {
      g_log = std::fopen(argv[++i], "w");
      if (!g_log) return std::fprintf(stderr, "can't write %s\n", argv[i]), 1;
    } else {
      return Usage();
    }
  }

  Image image;
  std::string error = CheckImage(std::vector<uint8_t>(kFirmware, kFirmware + kFirmwareSize), &image);
  if (!error.empty()) return std::fprintf(stderr, "the built-in firmware is damaged: %s\n", error.c_str()), 1;
  std::unique_ptr<UsbSystem> usb = MakeUsb(&error);
  if (!usb) return std::fprintf(stderr, "USB: %s\n", error.c_str()), 1;

  const Found found = usb->Scan();
  char release[16];
  std::snprintf(release, sizeof release, "%x.%02x", found.revision >> 8, found.revision & 0xFF);
  Log(std::string("found ") + Describe(found.mode) + (found.mode == Mode::None ? "" : std::string(", release ") + release));
  if (scan) return 0;

  if (found.mode == Mode::Avid && !yes) {
    // The full-size Mbox 2 runs the same Avid firmware with the same USB ID: only the user can tell.
    std::printf("\nThis firmware is only for the Mbox 2 Mini, the small one without MIDI and S/PDIF ports.\n"
                "Don't unplug the Mbox or turn off the computer while it writes (about 10 seconds).\n"
                "Type yes to install it: ");
    std::fflush(stdout);
    char answer[16] = {};
    if (!std::fgets(answer, sizeof answer, stdin) || std::strncmp(answer, "yes", 3) != 0) return 1;
  }

  FlashEvents events;
  events.log = Log;
  events.step = [](Step step, int percent) {
    switch (step) {
      case Step::Checking: break;
      case Step::Switching: std::puts("Switching the Mbox to its update mode..."); break;
      case Step::Writing: if (percent % 10 == 0) std::printf("Writing: %d%%. Don't unplug the Mbox.\n", percent); break;
      case Step::Starting: std::puts("Starting the new firmware..."); break;
      case Step::Replug: std::puts("Unplug the Mbox, wait 15 seconds and plug it back in."); break;
      case Step::Done: break;
    }
    std::fflush(stdout);
  };
  const FlashResult result = Flash(*usb, image, events);
  std::printf("\n%s\n", result.detail.c_str());
  if (g_log) std::fclose(g_log);
  switch (result.outcome) {
    case Outcome::Installed:
    case Outcome::AlreadyOpen: return 0;
    case Outcome::TiBoot:
    case Outcome::Incomplete:
    case Outcome::NotStarted: return 2;
    default: return 1;
  }
}
