// The open firmware's maintenance channel (firmware/src/main.c, diag.c): vendor requests and diagnostic
// string descriptors.
//
// Interface 3 of the Mbox is a vendor interface with Microsoft OS descriptors, so Windows binds its own WinUSB driver
// to it with no INF (tools/firmware/winusb.py does the same from Python; maintenance_win.cpp here). Linux needs no
// driver for requests to the device itself, only permission to use it, which the installer's udev rule gives
// (maintenance_linux.cpp).
#pragma once

#include <cstdint>
#include <memory>
#include <string>

using UsbError = unsigned long;  // 0 when it worked, else Windows' error code or errno
std::string ErrorText(UsbError error);
bool IsInUse(UsbError error);  // another program has the channel open

class MaintenanceLink {
 public:
  // Firmware vendor requests (device recipient).
  static constexpr uint8_t kPeek = 0x01;       // IN: wLength bytes of external data memory from wValue
  static constexpr uint8_t kPoke = 0x02;       // no data: low byte of wIndex to external data address wValue
  static constexpr uint8_t kClockStat = 0x09;  // IN, 12 bytes: frame number, MCLK capture, N trim, lock phase,
                                               // sample rate (24 bits), streams; all LE (up to v0.23: the first 8)
  static constexpr uint8_t kConvReset = 0x0C;  // no data, v0.27+: resets the converters in wValue (kConvDac,
                                               // kConvAdc), outputs off meanwhile; sound returns about 40 ms later
  static constexpr uint16_t kConvDac = 1, kConvAdc = 2;
  static constexpr uint16_t kConvResetFirmware = 0x0027;  // bcdDevice of the first firmware that takes kConvReset

  MaintenanceLink();
  MaintenanceLink(const MaintenanceLink&) = delete;
  MaintenanceLink& operator=(const MaintenanceLink&) = delete;
  ~MaintenanceLink();

  // Fails with IsInUse() when another program (such as usbeeprom.py) has it open on Windows.
  UsbError Open(unsigned timeout_ms = 1000);
  void Close();

  UsbError ControlIn(uint8_t request, uint16_t value, uint16_t index, void* data, uint16_t length, unsigned* got);
  UsbError ControlOut(uint8_t request, uint16_t value, uint16_t index);  // no data stage
  UsbError Peek(uint16_t address, uint8_t* data, uint16_t length = 1);
  UsbError Poke(uint16_t address, uint8_t value) { return ControlOut(kPoke, address, value); }
  UsbError ReadString(uint8_t index, std::wstring* text);  // US English string descriptor
  UsbError SetTimeout(unsigned timeout_ms);

 private:
  struct Handles;
  std::unique_ptr<Handles> handles_;
};
