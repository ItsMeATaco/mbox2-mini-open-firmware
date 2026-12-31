// Requests to the device itself (not to an interface) need no driver and no claim: usbfs passes them on next to
// snd-usb-audio's stream. Writing to the device node needs permission, which the installer's udev rule gives.
#include "hub/maintenance.h"

#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "hub/sysfs.h"

struct MaintenanceLink::Handles {
  int file = -1;
  unsigned timeout_ms = 1000;
  UsbError Control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, void* data, uint16_t length, unsigned* got) {
    if (file < 0) return EBADF;
    usbdevfs_ctrltransfer transfer{type, request, value, index, length, timeout_ms, data};
    const int n = ioctl(file, USBDEVFS_CONTROL, &transfer);
    if (n < 0) return static_cast<UsbError>(errno);
    if (got) *got = static_cast<unsigned>(n);
    return 0;
  }
};

MaintenanceLink::MaintenanceLink() : handles_(std::make_unique<Handles>()) {}
MaintenanceLink::~MaintenanceLink() { Close(); }

std::string ErrorText(UsbError error) { return std::string(std::strerror(static_cast<int>(error))) + " (" + std::to_string(error) + ")"; }
bool IsInUse(UsbError error) { return error == EBUSY; }

UsbError MaintenanceLink::Open(unsigned timeout_ms) {
  Close();
  handles_->timeout_ms = timeout_ms;
  for (const UsbDevice& device : FindMboxes()) {
    if (!IsOpenFirmware(device)) continue;
    handles_->file = open(device.node.c_str(), O_RDWR | O_CLOEXEC);
    return handles_->file < 0 ? static_cast<UsbError>(errno) : 0;
  }
  return ENODEV;
}

void MaintenanceLink::Close() {
  if (handles_->file >= 0) close(handles_->file);
  handles_->file = -1;
}

UsbError MaintenanceLink::SetTimeout(unsigned timeout_ms) {
  handles_->timeout_ms = timeout_ms;
  return 0;
}

UsbError MaintenanceLink::ControlIn(uint8_t request, uint16_t value, uint16_t index, void* data, uint16_t length, unsigned* got) {
  return handles_->Control(0xC0, request, value, index, data, length, got);
}

UsbError MaintenanceLink::ControlOut(uint8_t request, uint16_t value, uint16_t index) {
  return handles_->Control(0x40, request, value, index, nullptr, 0, nullptr);
}

UsbError MaintenanceLink::Peek(uint16_t address, uint8_t* data, uint16_t length) {
  unsigned got = 0;
  const UsbError error = ControlIn(kPeek, address, 0, data, length, &got);
  return error ? error : got == length ? 0 : EIO;
}

UsbError MaintenanceLink::ReadString(uint8_t index, std::wstring* text) {
  uint8_t data[255] = {};
  unsigned got = 0;
  if (const UsbError error = handles_->Control(0x80, 6, static_cast<uint16_t>(3 << 8 | index), 0x0409, data, sizeof data, &got)) return error;
  text->clear();
  if (got < 2 || data[1] != 3) return EIO;
  for (unsigned i = 2; i + 1 < std::min<unsigned>(data[0], got); i += 2) *text += static_cast<wchar_t>(data[i] | data[i + 1] << 8);
  return 0;
}
