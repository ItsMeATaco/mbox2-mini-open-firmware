// The Windows side of the first install: finding the Mbox in each of its states, getting Microsoft's WinUSB
// driver onto its DFU interfaces, DFU requests through WinUSB, and the hub requests (descriptors, port cycle).
//
// WinUSB is part of Windows, in its own winusb.inf. BindWinUsb does what Device Manager does for "Let me pick >
// Universal Serial Bus devices > WinUsb Device" (learn.microsoft.com, "WinUSB (Winusb.sys) Installation for
// Developers"), and writes a DeviceInterfaceGUIDs value under the device's Device Parameters key first, which gives
// programs a device interface to open. No certificate and no INF of our own are involved.
#pragma once

#include <windows.h>
#include <winusb.h>

#include <cstdint>
#include <string>
#include <vector>

#include "installer/dfu.h"
#include "installer/flash.h"

namespace fi {

extern const GUID kDfuInterfaceGuid;  // {CF5D7360-E4F5-49E8-88C3-B6C105DC7328}

struct UsbNode {
  std::wstring instance;     // device instance ID
  std::wstring service;      // the driver bound to it ("WINUSB", "usbaudio", ...), empty if none
  ULONG problem = 0;         // CM_PROB_* (28 = no driver), 0 if none
  uint16_t revision = 0;     // REV_xxxx from its hardware IDs (bcdDevice)
  bool has_interface = false;  // WinUSB has registered kDfuInterfaceGuid on it
};

// Present devnodes with this exact hardware ID (e.g. L"USB\\VID_0DBA&PID_3000&MI_00"), case-insensitive.
std::vector<UsbNode> FindNodes(const std::wstring& hardware_id);
std::wstring Parent(const std::wstring& instance);

// Hub requests for a USB device devnode (not an interface child): no driver needed on the device.
bool ConfigDescriptorThroughHub(const std::wstring& device, std::vector<uint8_t>* config, std::string* error);
bool DeviceDescriptorThroughHub(const std::wstring& device, std::vector<uint8_t>* descriptor, std::string* error);
bool CyclePort(const std::wstring& device, std::string* error);  // IOCTL_USB_HUB_CYCLE_PORT (administrator)

// DeviceInterfaceGUIDs = kDfuInterfaceGuid under the devnode's Device Parameters key (administrator).
bool SetInterfaceGuid(const std::wstring& instance, std::string* error);
// Stops and starts the devnode's driver stack, so a WinUSB already bound re-reads that value.
bool RestartNode(const std::wstring& instance, std::string* error);
// Puts Windows' own WinUSB driver on the devnode, whatever driver it has, and waits until kDfuInterfaceGuid can be
// opened on it. Needs administrator rights.
bool BindWinUsb(const std::wstring& instance, std::string* error);

class WinUsbDfu : public dfu::Transport {
 public:
  WinUsbDfu() = default;
  WinUsbDfu(const WinUsbDfu&) = delete;
  WinUsbDfu& operator=(const WinUsbDfu&) = delete;
  ~WinUsbDfu() override { Close(); }

  bool Open(const std::wstring& instance, uint8_t interface_number, std::string* error);
  void Close();
  bool ConfigDescriptor(std::vector<uint8_t>* config, std::string* error);

  bool Out(uint8_t request, uint16_t value, const uint8_t* data, uint16_t length, std::string* error) override;
  bool In(uint8_t request, uint16_t value, uint8_t* data, uint16_t length, uint16_t* got,
          std::string* error) override;
  void Sleep(uint32_t ms) override { ::Sleep(ms); }

 private:
  HANDLE file_ = INVALID_HANDLE_VALUE;
  WINUSB_INTERFACE_HANDLE usb_ = nullptr;
  uint8_t interface_ = 0;
};

// The install sequence's USB side on Windows (flash.h).
class WindowsUsb : public UsbSystem {
 public:
  explicit WindowsUsb(std::function<void(const std::string&)> log) : log_(std::move(log)) {}
  Found Scan() override;
  bool Prepare(Mode mode, std::string* error) override;
  std::unique_ptr<dfu::Transport> Open(Mode mode, std::string* error) override;
  bool Reset(Mode mode, std::string* error) override;
  void Sleep(uint32_t ms) override { ::Sleep(ms); }

 private:
  std::function<void(const std::string&)> log_;
};

std::string Win32Text(DWORD error);
std::string Narrow(const std::wstring& text);

}  // namespace fi
