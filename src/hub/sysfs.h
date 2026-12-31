// The Mbox as Linux's /sys lists it, readable by any user.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct UsbDevice {
  std::string path;  // /sys/bus/usb/devices/1-2
  std::string node;  // /dev/bus/usb/001/004
  uint16_t vendor = 0, product = 0, release = 0;
};

// Every Mbox: Avid's IDs, TI's boot ROM and the open firmware (on pid.codes' shared test ID only with its name).
std::vector<UsbDevice> FindMboxes();
bool IsOpenFirmware(const UsbDevice& device);
std::string ReadLine(const std::string& path);  // a file's first line, or empty
std::string AudioDriver(const UsbDevice& device);  // the driver on interface 0, or empty
int SoundCard(const UsbDevice& device);            // the ALSA card number, or -1
