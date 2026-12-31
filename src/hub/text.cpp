#include "hub/text.h"

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <vector>

std::wstring Widen(const std::string& utf8) {
  std::wstring out;
  for (size_t i = 0; i < utf8.size();) {
    const unsigned char c = static_cast<unsigned char>(utf8[i]);
    const int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t code = extra == 3 ? c & 7 : extra == 2 ? c & 15 : extra == 1 ? c & 31 : c;
    for (int k = 1; k <= extra && i + k < utf8.size(); ++k) code = code << 6 | (utf8[i + k] & 63);
    if (sizeof(wchar_t) == 2 && code > 0xFFFF) {
      out += static_cast<wchar_t>(0xD7C0 + (code >> 10));
      code = 0xDC00 + (code & 0x3FF);
    }
    out += static_cast<wchar_t>(code);
    i += extra + 1;
  }
  return out;
}

std::string Narrow(const std::wstring& text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t c = static_cast<uint32_t>(text[i]);
    if (sizeof(wchar_t) == 2 && c >= 0xD800 && c < 0xDC00 && i + 1 < text.size()) {
      c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint32_t>(text[++i]) - 0xDC00);
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
      continue;
    }
    const int extra = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out += static_cast<char>((extra == 1 ? 0xC0 : extra == 2 ? 0xE0 : 0xF0) | c >> 6 * extra);
    for (int k = extra - 1; k >= 0; --k) out += static_cast<char>(0x80 | (c >> 6 * k & 63));
  }
  return out;
}

std::wstring Printf(const wchar_t* format, ...) {
  wchar_t buffer[512];
  va_list args;
  va_start(args, format);
  const int length = std::vswprintf(buffer, sizeof buffer / sizeof *buffer, format, args);
  va_end(args);
  return length < 0 ? L"" : buffer;
}

std::tm LocalTime(std::time_t time) {
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  return local;
}

std::wstring Clock(std::time_t time) {
  const std::tm t = LocalTime(time);
  return Printf(L"%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
}

std::wstring Grouped(unsigned value) {
  return value >= 1000 ? Printf(L"%u,%03u", value / 1000, value % 1000) : std::to_wstring(value);
}

std::wstring Version(unsigned version) { return Printf(L"v%u.%02u", version / 100, version % 100); }
std::wstring Bcd(unsigned bcd) { return Printf(L"v%x.%02x", bcd >> 8, bcd & 0xFF); }

std::wstring FileName(const std::wstring& path) {
#ifdef _WIN32
  const size_t slash = path.find_last_of(L"\\/");
#else
  const size_t slash = path.find_last_of(L'/');
#endif
  return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

int CompareVersions(const std::wstring& a, const std::wstring& b) {
  auto numbers = [](const std::wstring& text) {
    std::vector<unsigned long> parts;
    for (size_t i = 0; i < text.size();) {
      if (iswdigit(text[i])) {
        size_t end = i;
        while (end < text.size() && iswdigit(text[end])) ++end;
        parts.push_back(wcstoul(text.substr(i, end - i).c_str(), nullptr, 10));
        i = end;
      } else {
        ++i;
      }
    }
    return parts;
  };
  std::vector<unsigned long> x = numbers(a), y = numbers(b);
  for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
    unsigned long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
    if (p != q) return p < q ? -1 : 1;
  }
  return 0;
}
