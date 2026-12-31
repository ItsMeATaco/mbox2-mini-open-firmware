#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

// Reads a string descriptor of the USB device `device_instance` (e.g. USB\VID_1209&PID_4D32\5&...) through its parent
// hub, as USBView does. That needs no driver on the Mbox, so the counters stay readable when Windows didn't load the
// maintenance interface.
DWORD ReadStringThroughHub(const std::wstring& device_instance, uint8_t index, std::wstring* text);
