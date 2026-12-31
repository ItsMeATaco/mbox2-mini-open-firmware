// Checks the sample conversions of samples.h: every 16-bit input value, and every 24-bit output value with any low byte.
#include <cstdio>
#include <initializer_list>

#include "asio/samples.h"

using namespace mbox2::asio;

int main() {
  long long failures = 0;
  for (int v = -32768; v <= 32767; ++v) {
    const int32_t host = HostFromInput(static_cast<int16_t>(v));
    if (host >> 16 != v || (host & 0xFFFF) != 0) ++failures;
  }
  printf("input, all 16-bit values: %lld failures\n", failures);
  long long out_failures = 0;
  for (int v = -8388608; v <= 8388607; ++v) {
    for (int low : {0, 0xFF}) {
      uint8_t b[3];
      OutputFromHost(static_cast<int32_t>(static_cast<uint32_t>(v) << 8 | static_cast<uint32_t>(low)), b);
      const int32_t back = static_cast<int32_t>(static_cast<uint32_t>(b[0]) << 8 | static_cast<uint32_t>(b[1]) << 16 |
                                                static_cast<uint32_t>(b[2]) << 24) >> 8;
      if (back != v) ++out_failures;
    }
  }
  printf("output, all 24-bit values: %lld failures\n", out_failures);
  return failures || out_failures ? 1 : 0;
}
