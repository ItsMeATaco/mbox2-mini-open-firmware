// Small text helpers for the hub's messages.
#pragma once

#include <ctime>
#include <string>

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& text);  // to UTF-8
// swprintf into a string. For a wide string argument write %ls: %s means different things on different systems.
std::wstring Printf(const wchar_t* format, ...);
std::tm LocalTime(std::time_t time);
std::wstring Clock(std::time_t time);  // "03:21:07"
std::wstring Grouped(unsigned value);  // "6,989"
std::wstring Version(unsigned version);  // 28: "v0.28"
std::wstring Bcd(unsigned bcd);          // 0x0028: "v0.28"
std::wstring FileName(const std::wstring& path);
// <0, 0 or >0 as a is older, the same or newer, comparing the dotted numbers in "v1.2.3" or "1.2".
int CompareVersions(const std::wstring& a, const std::wstring& b);
