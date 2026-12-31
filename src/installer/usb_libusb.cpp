#include "installer/usb_libusb.h"

#include <chrono>
#include <thread>
#include <utility>

#include <libusb.h>

namespace {

constexpr unsigned kTimeoutMs = 5000;
constexpr uint8_t kClassOut = 0x21, kClassIn = 0xA1;  // class request, interface recipient

struct Id {
  uint16_t vendor, product;
  Mode mode;
};
constexpr Id kIds[] = {{0x0DBA, 0x3000, Mode::Avid},   {0x0DBA, 0x3001, Mode::Update}, {0x0451, 0x3200, Mode::TiBoot},
                       {0x1209, 0x4D32, Mode::Open},   {0x1209, 0x0001, Mode::Open}};
constexpr uint16_t kTestProduct = 0x0001;  // pid.codes' shared test ID: counts only with the firmware's product name

void SleepMs(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

class LibusbDfu : public dfu::Transport {
 public:
  explicit LibusbDfu(libusb_device_handle* handle) : handle_(handle) {}
  ~LibusbDfu() override {
    libusb_release_interface(handle_, 0);
    libusb_close(handle_);
  }
  bool Out(uint8_t request, uint16_t value, const uint8_t* data, uint16_t length, std::string* error) override {
    int n = libusb_control_transfer(handle_, kClassOut, request, value, 0, const_cast<uint8_t*>(data), length, kTimeoutMs);
    if (n == length) return true;
    *error = n < 0 ? libusb_error_name(n) : "sent " + std::to_string(n) + " of " + std::to_string(length) + " bytes";
    return false;
  }
  bool In(uint8_t request, uint16_t value, uint8_t* data, uint16_t length, uint16_t* got, std::string* error) override {
    int n = libusb_control_transfer(handle_, kClassIn, request, value, 0, data, length, kTimeoutMs);
    if (n < 0) {
      *error = libusb_error_name(n);
      return false;
    }
    *got = static_cast<uint16_t>(n);
    return true;
  }
  void Sleep(uint32_t ms) override { SleepMs(ms); }

 private:
  libusb_device_handle* handle_;
};

class LibusbSystem : public UsbSystem {
 public:
  LibusbSystem(libusb_context* context, std::function<void(const std::string&)> log)
      : context_(context), log_(std::move(log)) {}
  ~LibusbSystem() override { libusb_exit(context_); }

  Found Scan() override {
    Found found;
    int count = 0;
    Each([&](libusb_device*, const libusb_device_descriptor& d, Mode mode) {
      ++count;
      found = {mode, d.bcdDevice};
      return true;
    });
    if (count > 1) found.mode = Mode::Several;
    return found;
  }

  bool Prepare(Mode mode, std::string* error) override {
    libusb_device_handle* handle = OpenDevice(mode, error);
    if (!handle) return false;
    libusb_close(handle);
    return true;
  }

  std::unique_ptr<dfu::Transport> Open(Mode mode, std::string* error) override {
    libusb_device_handle* handle = OpenDevice(mode, error);
    if (!handle) return nullptr;
    int configuration = 0;
    int r = libusb_get_configuration(handle, &configuration);
    if (r == 0 && configuration == 0) r = libusb_set_configuration(handle, 1);
#ifdef __linux__
    // snd-usb-audio knows Avid's Mbox 2 and claims all its interfaces, the update interface too.
    libusb_set_auto_detach_kernel_driver(handle, 1);
#endif
    if (r == 0) r = libusb_claim_interface(handle, 0);
    if (r != 0) {
      *error = std::string("claiming its interface: ") + libusb_error_name(r);
      libusb_close(handle);
      return nullptr;
    }
    return std::make_unique<LibusbDfu>(handle);
  }

  bool Reset(Mode mode, std::string* error) override {
    libusb_device_handle* handle = OpenDevice(mode, error);
    if (!handle) return false;
    int r = libusb_reset_device(handle);
    libusb_close(handle);
    if (r == 0 || r == LIBUSB_ERROR_NOT_FOUND || r == LIBUSB_ERROR_NO_DEVICE) return true;  // it came back as another
    *error = libusb_error_name(r);
    return false;
  }

  void Sleep(uint32_t ms) override { SleepMs(ms); }

 private:
  // Calls f(device, descriptor, mode) for every Mbox, until it returns false.
  template <typename F>
  void Each(F f) {
    libusb_device** list = nullptr;
    ssize_t n = libusb_get_device_list(context_, &list);
    bool more = true;
    for (ssize_t i = 0; i < n && more; ++i) {
      libusb_device_descriptor d;
      if (libusb_get_device_descriptor(list[i], &d) != 0) continue;
      for (const Id& id : kIds) {
        if (d.idVendor != id.vendor || d.idProduct != id.product) continue;
        if (id.vendor == 0x1209 && id.product == kTestProduct && !HasMboxName(list[i], d)) continue;
        more = f(list[i], d, id.mode);
      }
    }
    if (n >= 0) libusb_free_device_list(list, 1);
  }

  static bool HasMboxName(libusb_device* device, const libusb_device_descriptor& d) {
    libusb_device_handle* handle = nullptr;
    if (libusb_open(device, &handle) != 0) return false;
    unsigned char name[64] = {};
    libusb_get_string_descriptor_ascii(handle, d.iProduct, name, sizeof name);
    libusb_close(handle);
    return std::string(reinterpret_cast<char*>(name)) == "Mbox 2 Mini";
  }

  libusb_device_handle* OpenDevice(Mode mode, std::string* error) {
    libusb_device_handle* handle = nullptr;
    int r = LIBUSB_ERROR_NO_DEVICE;
    Each([&](libusb_device* device, const libusb_device_descriptor&, Mode m) {
      if (m != mode) return true;
      r = libusb_open(device, &handle);
      return false;
    });
    if (r == 0) return handle;
    *error = r == LIBUSB_ERROR_ACCESS ? "no permission to use it" : libusb_error_name(r);
    return nullptr;
  }

  libusb_context* context_;
  std::function<void(const std::string&)> log_;
};

}  // namespace

std::unique_ptr<UsbSystem> MakeLibusbSystem(std::function<void(const std::string&)> log, std::string* error) {
  libusb_context* context = nullptr;
  int r = libusb_init(&context);
  if (r != 0) {
    *error = libusb_error_name(r);
    return nullptr;
  }
  return std::make_unique<LibusbSystem>(context, std::move(log));
}
