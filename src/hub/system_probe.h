// What the device link needs from the system: which Mbox is plugged in and whether the system's audio driver runs on it,
// and what the system plays to it. system_probe_win.cpp, system_probe_linux.cpp. Used on the link's thread only.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "hub/device_link.h"

class SystemProbe {
 public:
  struct Device {
    DeviceLink::Presence presence = DeviceLink::Presence::Absent;
    std::wstring instance;  // tells one connection from the next
    uint16_t firmware = 0;  // bcdDevice
    bool audio_ok = false;
    unsigned long audio_problem = 0;
    DeviceLink::Maintenance maintenance = DeviceLink::Maintenance::Missing;
    unsigned long maintenance_problem = 0;
    double connected_seconds = -1.0;  // how long it has been connected, -1 if the system doesn't say
  };

  SystemProbe();
  ~SystemProbe();
  Device Scan();
  bool Playing();                      // a program plays to the Mbox
  void Rates(int* play, int* record);  // DeviceLink::Status::system_play_rate and system_rec_rate
  // A string descriptor without the maintenance interface; an error where there is no such way.
  UsbError ReadString(const std::wstring& instance, uint8_t index, std::wstring* text);

 private:
  struct State;
  std::unique_ptr<State> state_;
};
