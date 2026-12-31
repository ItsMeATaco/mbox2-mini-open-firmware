#include "installer/image.h"

#include <algorithm>
#include <iterator>
#include <utility>

std::string CheckImage(std::vector<uint8_t> b, Image* image) {
  static constexpr uint8_t kStart[] = {0x00, 0x32, 0x51, 0x04, 12};  // signature 0x04513200, header size
  if (b.size() < 13 || !std::equal(std::begin(kStart), std::end(kStart), b.begin())) return "not a TUSB3200 image";
  if (b[6] != 0x0A || b[7] != 0x01) return "not an application image for the Mbox's 24C64 chip";
  const size_t size = b[8] | b[9] << 8;
  if (b.size() != size + 12) return "its size doesn't match its header";
  if (b.size() > 8192) return "larger than the Mbox's 8 KB chip";
  uint16_t sum = 0;
  for (size_t i = 12; i < b.size(); ++i) sum = static_cast<uint16_t>(sum + b[i]);
  if (sum != (b[10] | b[11] << 8)) return "its checksum doesn't match";
  // The open firmware's USB ID in its device descriptor: this installer writes nothing else.
  static constexpr uint8_t kOpenId[] = {0x09, 0x12, 0x32, 0x4D};
  if (std::search(b.begin(), b.end(), std::begin(kOpenId), std::end(kOpenId)) == b.end()) {
    return "not the Mbox 2 Mini open firmware";
  }
  image->version = b[5];
  image->bytes = std::move(b);
  return {};
}
