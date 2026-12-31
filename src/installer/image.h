// A TUSB3200 EEPROM image (TI SLES018B Table 2-2; firmware/mkimage.py): 12-byte header, then the code.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct Image {
  std::vector<uint8_t> bytes;  // header and code
  int version = 0;             // 28 for v0.28
};

// Checks `bytes` and fills *image. Returns an empty string, or what's wrong with it.
std::string CheckImage(std::vector<uint8_t> bytes, Image* image);
