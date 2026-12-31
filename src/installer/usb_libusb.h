// The install sequence's USB side on Linux and macOS, through libusb. Linux needs root (or the hub's udev rule);
// macOS lets any program use an interface no driver has claimed, which Avid's update interface is.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "installer/flash.h"

// Null, with *error filled, when libusb can't start.
std::unique_ptr<UsbSystem> MakeLibusbSystem(std::function<void(const std::string&)> log, std::string* error);
