// Conversion between the DAW's sample format and the Mbox's.
//
// The driver offers every channel as ASIOSTInt32LSB. The Mbox records 16 bits and plays 24, but some hosts refuse a
// driver whose inputs and outputs differ in type (REAPER: "Different ASIO sample types per stream"). Input samples go
// in the top 16 bits of the 32, and the output takes the top 24, so both keep the Mbox's full resolution.
#pragma once

#include <cstdint>

namespace mbox2::asio {

inline constexpr int kHostSampleBytes = 4;  // ASIOSTInt32LSB

inline int32_t HostFromInput(int16_t sample) { return static_cast<int32_t>(sample) * 65536; }

// Writes the 3 little-endian bytes of a 24-bit sample.
inline void OutputFromHost(int32_t sample, uint8_t* out) {
  const uint32_t bits = static_cast<uint32_t>(sample);
  out[0] = static_cast<uint8_t>(bits >> 8);
  out[1] = static_cast<uint8_t>(bits >> 16);
  out[2] = static_cast<uint8_t>(bits >> 24);
}

}  // namespace mbox2::asio
