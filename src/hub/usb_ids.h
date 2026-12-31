// How the hub recognizes the Mbox with the open firmware on USB.
//
// From v0.28 the firmware has a USB ID of its own, 1209:4D32 from pid.codes (firmware/src/descriptors.c). Up to
// v0.27 it used pid.codes' shared test ID 1209:0001, which other people's test gadgets carry too, so a match also
// needs the product name the firmware reports. The list keeps every ID a release has used, so the hub finds the
// Mbox before and after the USB update that switches it from one to the other.
#pragma once

#include <windows.h>
#include <cfgmgr32.h>

#include <cstdint>
#include <string>

struct UsbId {
  uint16_t vendor, product;
};

inline constexpr UsbId kOpenFirmwareIds[] = {
    {0x1209, 0x4D32},  // this project's own (pid.codes/1209/4D32): firmware v0.28 and later
    {0x1209, 0x0001},  // pid.codes' test PID: firmware up to v0.27
};

// The firmware's product string (iProduct), which Windows keeps as the device's bus-reported description.
inline constexpr wchar_t kOpenFirmwareProduct[] = L"Mbox 2 Mini";

// Whether the device instance ID `device_id` (any case) carries one of kOpenFirmwareIds: the USB device
// itself (USB\VID_1209&PID_0001\...), or with `interface_number` that interface of it (...&MI_00\...).
bool HasOpenFirmwareId(const std::wstring& device_id, int interface_number = -1);

// Whether the USB device node `device`, the composite device rather than one of its interfaces, is the Mbox
// with the open firmware: one of its IDs, and its product name.
bool IsOpenFirmwareMbox(DEVINST device);
