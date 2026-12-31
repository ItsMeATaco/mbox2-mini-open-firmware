#include "hub/sysfs.h"

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {

constexpr char kUsb[] = "/sys/bus/usb/devices";

std::vector<std::string> Entries(const std::string& folder) {
  std::vector<std::string> names;
  if (DIR* dir = opendir(folder.c_str())) {
    while (dirent* entry = readdir(dir)) names.push_back(entry->d_name);
    closedir(dir);
  }
  std::sort(names.begin(), names.end());
  return names;
}

uint16_t Hex(const std::string& path) { return static_cast<uint16_t>(std::strtoul(ReadLine(path).c_str(), nullptr, 16)); }

std::string FirstInterface(const UsbDevice& device) { return device.path + device.path.substr(device.path.rfind('/')) + ":1.0"; }

}  // namespace

std::string ReadLine(const std::string& path) {
  std::ifstream file(path);
  std::string line;
  std::getline(file, line);
  return line;
}

bool IsOpenFirmware(const UsbDevice& d) { return d.vendor == 0x1209; }

std::vector<UsbDevice> FindMboxes() {
  std::vector<UsbDevice> found;
  for (const std::string& name : Entries(kUsb)) {
    if (name.empty() || name[0] == '.' || name.find(':') != std::string::npos) continue;
    UsbDevice d;
    d.path = std::string(kUsb) + "/" + name;
    d.vendor = Hex(d.path + "/idVendor");
    d.product = Hex(d.path + "/idProduct");
    const bool known = (d.vendor == 0x0DBA && (d.product == 0x3000 || d.product == 0x3001)) ||
                       (d.vendor == 0x0451 && d.product == 0x3200) || (d.vendor == 0x1209 && d.product == 0x4D32) ||
                       (d.vendor == 0x1209 && d.product == 0x0001 && ReadLine(d.path + "/product") == "Mbox 2 Mini");
    if (!known) continue;
    d.release = Hex(d.path + "/bcdDevice");
    char node[64];
    std::snprintf(node, sizeof node, "/dev/bus/usb/%03d/%03d", std::atoi(ReadLine(d.path + "/busnum").c_str()),
                  std::atoi(ReadLine(d.path + "/devnum").c_str()));
    d.node = node;
    found.push_back(d);
  }
  return found;
}

std::string AudioDriver(const UsbDevice& device) {
  char target[PATH_MAX];
  const ssize_t n = readlink((FirstInterface(device) + "/driver").c_str(), target, sizeof target);
  if (n <= 0) return "";
  const std::string driver(target, static_cast<size_t>(n));
  return driver.substr(driver.rfind('/') + 1);
}

int SoundCard(const UsbDevice& device) {
  for (const std::string& name : Entries(FirstInterface(device) + "/sound")) {
    if (name.rfind("card", 0) == 0) return std::atoi(name.c_str() + 4);
  }
  return -1;
}
