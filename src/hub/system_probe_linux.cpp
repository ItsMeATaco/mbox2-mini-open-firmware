#include "hub/system_probe.h"

#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <fstream>

#include "hub/sysfs.h"
#include "hub/text.h"

struct SystemProbe::State {
  int card = -1;  // of the Mbox at the last Scan()
};

SystemProbe::SystemProbe() : state_(std::make_unique<State>()) {}
SystemProbe::~SystemProbe() = default;

SystemProbe::Device SystemProbe::Scan() {
  Device result;
  state_->card = -1;
  for (const UsbDevice& d : FindMboxes()) {
    if (!IsOpenFirmware(d)) {
      if (result.presence == DeviceLink::Presence::Absent) {
        result.presence = d.vendor == 0x0451 ? DeviceLink::Presence::BootRom : DeviceLink::Presence::AvidFirmware;
      }
      continue;
    }
    result.presence = DeviceLink::Presence::OpenFirmware;
    result.instance = Widen(d.node);  // the device number changes with every connection
    result.firmware = d.release;
    result.audio_ok = AudioDriver(d) == "snd-usb-audio";
    result.maintenance = d.release < 0x0019                  ? DeviceLink::Maintenance::Missing
                         : access(d.node.c_str(), W_OK) == 0 ? DeviceLink::Maintenance::Ready
                                                             : DeviceLink::Maintenance::NotLoaded;
    const std::string connected = ReadLine(d.path + "/power/connected_duration");  // ms
    if (!connected.empty()) result.connected_seconds = std::atof(connected.c_str()) / 1000.0;
    state_->card = SoundCard(d);
    break;
  }
  return result;
}

// The kernel's own word, whatever plays: a sound server or a program that opened the Mbox directly.
bool SystemProbe::Playing() {
  return state_->card >= 0 &&
         ReadLine("/proc/asound/card" + std::to_string(state_->card) + "/pcm0p/sub0/status") == "state: RUNNING";
}

void SystemProbe::Rates(int* play, int* record) {
  *play = *record = 0;
  if (state_->card < 0) return;
  auto rate = [&](const char* stream) {
    std::ifstream file("/proc/asound/card" + std::to_string(state_->card) + "/" + stream + "/sub0/hw_params");
    for (std::string line; std::getline(file, line);) {
      if (line.rfind("rate: ", 0) == 0) return std::atoi(line.c_str() + 6);
    }
    return 0;
  };
  *play = rate("pcm0p");
  *record = rate("pcm0c");
}

UsbError SystemProbe::ReadString(const std::wstring&, uint8_t, std::wstring*) { return EACCES; }
