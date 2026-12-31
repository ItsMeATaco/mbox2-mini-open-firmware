#include "installer/usb_win.h"

#include <cfgmgr32.h>
#include <objbase.h>
#include <setupapi.h>
#include <newdev.h>
#include <winioctl.h>
#include <initguid.h>  // defines GUID_DEVINTERFACE_USB_HUB and the DEVPKEYs in this translation unit
#include <devpkey.h>
#include <usbiodef.h>
#undef LowSpeed  // winusbio.h's device-speed constant is a field name in usbioctl.h
#include <usbioctl.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace fi {

const GUID kDfuInterfaceGuid = {0xcf5d7360, 0xe4f5, 0x49e8, {0x88, 0xc3, 0xb6, 0xc1, 0x05, 0xdc, 0x73, 0x28}};

namespace {

constexpr uint8_t kClassOut = 0x21;  // class request, interface recipient, host to device
constexpr uint8_t kClassIn = 0xA1;
constexpr ULONG kTimeoutMs = 5000;

std::wstring FindInterface(const GUID& guid, const std::wstring& instance) {
  GUID copy = guid;
  for (int attempt = 0; attempt < 3; ++attempt) {
    ULONG size = 0;
    if (CM_Get_Device_Interface_List_SizeW(&size, &copy, const_cast<wchar_t*>(instance.c_str()),
                                           CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
        size <= 1) {
      return {};
    }
    std::wstring list(size, L'\0');
    CONFIGRET cr = CM_Get_Device_Interface_ListW(&copy, const_cast<wchar_t*>(instance.c_str()), list.data(), size,
                                                 CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (cr == CR_BUFFER_SMALL) continue;
    if (cr != CR_SUCCESS) return {};
    return list.c_str();
  }
  return {};
}

std::wstring MultiSz(HDEVINFO set, SP_DEVINFO_DATA* dev, DWORD property) {
  wchar_t buffer[2048] = {};
  if (!SetupDiGetDeviceRegistryPropertyW(set, dev, property, nullptr, reinterpret_cast<BYTE*>(buffer),
                                         sizeof buffer - 2 * sizeof(wchar_t), nullptr)) {
    return {};
  }
  return std::wstring(buffer, sizeof buffer / sizeof buffer[0]);
}

// Opens the parent hub of a USB device devnode; *port is the device's port on it.
HANDLE OpenHub(const std::wstring& device, ULONG* port, std::string* error) {
  DEVINST node = 0, hub = 0;
  if (CM_Locate_DevNodeW(&node, const_cast<wchar_t*>(device.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
      CM_Get_Parent(&hub, node, 0) != CR_SUCCESS) {
    *error = "device or its hub not found";
    return INVALID_HANDLE_VALUE;
  }
  ULONG size = sizeof *port;
  if (CM_Get_DevNode_Registry_PropertyW(node, CM_DRP_ADDRESS, nullptr, port, &size, 0) != CR_SUCCESS) {
    *error = "no port number for the device";
    return INVALID_HANDLE_VALUE;
  }
  wchar_t hub_id[MAX_DEVICE_ID_LEN] = {};
  if (CM_Get_Device_IDW(hub, hub_id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) {
    *error = "hub ID unreadable";
    return INVALID_HANDLE_VALUE;
  }
  std::wstring path = FindInterface(GUID_DEVINTERFACE_USB_HUB, hub_id);
  if (path.empty()) {
    *error = "the hub has no interface to open";
    return INVALID_HANDLE_VALUE;
  }
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) *error = "opening the hub: " + Win32Text(GetLastError());
  return file;
}

bool DescriptorThroughHub(const std::wstring& device, uint8_t type, std::vector<uint8_t>* out, std::string* error) {
  ULONG port = 0;
  HANDLE hub = OpenHub(device, &port, error);
  if (hub == INVALID_HANDLE_VALUE) return false;
  auto read = [&](uint16_t length, std::vector<uint8_t>* data) {
    std::vector<uint8_t> buffer(sizeof(USB_DESCRIPTOR_REQUEST) + length);
    auto* request = reinterpret_cast<USB_DESCRIPTOR_REQUEST*>(buffer.data());
    request->ConnectionIndex = port;
    request->SetupPacket.bmRequest = 0x80;
    request->SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    request->SetupPacket.wValue = static_cast<USHORT>(type << 8);
    request->SetupPacket.wLength = length;
    DWORD returned = 0;
    if (!DeviceIoControl(hub, IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION, buffer.data(),
                         static_cast<DWORD>(buffer.size()), buffer.data(), static_cast<DWORD>(buffer.size()),
                         &returned, nullptr)) {
      *error = "descriptor request: " + Win32Text(GetLastError());
      return false;
    }
    size_t got = returned > sizeof(USB_DESCRIPTOR_REQUEST) ? returned - sizeof(USB_DESCRIPTOR_REQUEST) : 0;
    data->assign(buffer.begin() + sizeof(USB_DESCRIPTOR_REQUEST), buffer.begin() + sizeof(USB_DESCRIPTOR_REQUEST) + got);
    return true;
  };
  bool ok;
  if (type == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
    ok = read(9, out) && out->size() >= 4;
    if (ok) {
      const uint16_t total = static_cast<uint16_t>((*out)[2] | (*out)[3] << 8);
      ok = read(std::min<uint16_t>(total, 4096), out);
    }
  } else {
    ok = read(18, out);
  }
  CloseHandle(hub);
  return ok;
}

}  // namespace

std::string Win32Text(DWORD error) {
  char* buffer = nullptr;
  DWORD length = FormatMessageA(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error,
      0, reinterpret_cast<char*>(&buffer), 0, nullptr);
  std::string text = length ? std::string(buffer, length) : "unknown error";
  if (buffer) LocalFree(buffer);
  while (!text.empty() && strchr("\r\n .", text.back())) text.pop_back();
  return text + " (" + std::to_string(error) + ")";
}

std::string Narrow(const std::wstring& text) {
  std::string out;
  for (wchar_t c : text) out += c < 128 ? static_cast<char>(c) : '?';
  return out;
}

bool IsMboxName(const std::wstring& instance) {
  DEVINST node = 0;
  wchar_t name[128] = {};
  DEVPROPTYPE type = 0;
  ULONG size = sizeof name - sizeof(wchar_t);
  return CM_Locate_DevNodeW(&node, const_cast<wchar_t*>(instance.c_str()), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
         CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_BusReportedDeviceDesc, &type, reinterpret_cast<BYTE*>(name),
                                  &size, 0) == CR_SUCCESS &&
         wcscmp(name, L"Mbox 2 Mini") == 0;
}

std::vector<UsbNode> FindNodes(const std::wstring& hardware_id) {
  std::vector<UsbNode> nodes;
  HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
  if (set == INVALID_HANDLE_VALUE) return nodes;
  SP_DEVINFO_DATA dev{sizeof dev};
  for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
    std::wstring ids = MultiSz(set, &dev, SPDRP_HARDWAREID);
    bool match = false;
    uint16_t revision = 0;
    for (const wchar_t* id = ids.c_str(); *id; id += wcslen(id) + 1) {
      if (_wcsicmp(id, hardware_id.c_str()) == 0) match = true;
      if (const wchar_t* rev = wcsstr(id, L"&REV_")) revision = static_cast<uint16_t>(wcstoul(rev + 5, nullptr, 16));
    }
    if (!match) continue;
    UsbNode node;
    wchar_t instance[MAX_DEVICE_ID_LEN] = {};
    SetupDiGetDeviceInstanceIdW(set, &dev, instance, MAX_DEVICE_ID_LEN, nullptr);
    node.instance = instance;
    node.service = MultiSz(set, &dev, SPDRP_SERVICE).c_str();
    node.revision = revision;
    ULONG status = 0;
    if (CM_Get_DevNode_Status(&status, &node.problem, dev.DevInst, 0) != CR_SUCCESS) node.problem = 0;
    node.has_interface = !FindInterface(kDfuInterfaceGuid, node.instance).empty();
    nodes.push_back(node);
  }
  SetupDiDestroyDeviceInfoList(set);
  return nodes;
}

std::wstring Parent(const std::wstring& instance) {
  DEVINST node = 0, parent = 0;
  wchar_t id[MAX_DEVICE_ID_LEN] = {};
  if (CM_Locate_DevNodeW(&node, const_cast<wchar_t*>(instance.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
      CM_Get_Parent(&parent, node, 0) != CR_SUCCESS || CM_Get_Device_IDW(parent, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) {
    return {};
  }
  return id;
}

bool ConfigDescriptorThroughHub(const std::wstring& device, std::vector<uint8_t>* config, std::string* error) {
  return DescriptorThroughHub(device, USB_CONFIGURATION_DESCRIPTOR_TYPE, config, error);
}

bool DeviceDescriptorThroughHub(const std::wstring& device, std::vector<uint8_t>* descriptor, std::string* error) {
  return DescriptorThroughHub(device, USB_DEVICE_DESCRIPTOR_TYPE, descriptor, error);
}

bool CyclePort(const std::wstring& device, std::string* error) {
  ULONG port = 0;
  HANDLE hub = OpenHub(device, &port, error);
  if (hub == INVALID_HANDLE_VALUE) return false;
  USB_CYCLE_PORT_PARAMS params{};
  params.ConnectionIndex = port;
  DWORD returned = 0;
  BOOL ok = DeviceIoControl(hub, IOCTL_USB_HUB_CYCLE_PORT, &params, sizeof params, &params, sizeof params, &returned,
                            nullptr);
  if (!ok) *error = "IOCTL_USB_HUB_CYCLE_PORT on port " + std::to_string(port) + ": " + Win32Text(GetLastError());
  CloseHandle(hub);
  return ok != FALSE;
}

bool SetInterfaceGuid(const std::wstring& instance, std::string* error) {
  HDEVINFO set = SetupDiCreateDeviceInfoList(nullptr, nullptr);
  if (set == INVALID_HANDLE_VALUE) {
    *error = Win32Text(GetLastError());
    return false;
  }
  SP_DEVINFO_DATA dev{sizeof dev};
  bool ok = false;
  if (!SetupDiOpenDeviceInfoW(set, instance.c_str(), nullptr, 0, &dev)) {
    *error = "opening the device: " + Win32Text(GetLastError());
  } else {
    HKEY key = SetupDiCreateDevRegKeyW(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, nullptr, nullptr);
    if (key == INVALID_HANDLE_VALUE) {
      *error = "opening its Device Parameters key: " + Win32Text(GetLastError());
    } else {
      const GUID& g = kDfuInterfaceGuid;
      wchar_t value[64] = {};
      swprintf(value, 64, L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g.Data1, g.Data2, g.Data3, g.Data4[0],
               g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
      const DWORD bytes = static_cast<DWORD>((wcslen(value) + 2) * sizeof(wchar_t));  // REG_MULTI_SZ: two NULs
      LSTATUS status = RegSetValueExW(key, L"DeviceInterfaceGUIDs", 0, REG_MULTI_SZ,
                                      reinterpret_cast<const BYTE*>(value), bytes);
      ok = status == ERROR_SUCCESS;
      if (!ok) *error = "writing DeviceInterfaceGUIDs: " + Win32Text(status);
      RegCloseKey(key);
    }
  }
  SetupDiDestroyDeviceInfoList(set);
  return ok;
}

bool RestartNode(const std::wstring& instance, std::string* error) {
  HDEVINFO set = SetupDiCreateDeviceInfoList(nullptr, nullptr);
  if (set == INVALID_HANDLE_VALUE) {
    *error = Win32Text(GetLastError());
    return false;
  }
  SP_DEVINFO_DATA dev{sizeof dev};
  SP_PROPCHANGE_PARAMS params{};
  params.ClassInstallHeader.cbSize = sizeof params.ClassInstallHeader;
  params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
  params.StateChange = DICS_PROPCHANGE;
  params.Scope = DICS_FLAG_CONFIGSPECIFIC;
  bool ok = SetupDiOpenDeviceInfoW(set, instance.c_str(), nullptr, 0, &dev) &&
            SetupDiSetClassInstallParamsW(set, &dev, &params.ClassInstallHeader, sizeof params) &&
            SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &dev);
  if (!ok) *error = Win32Text(GetLastError());
  SetupDiDestroyDeviceInfoList(set);
  return ok;
}

namespace {

// winusb.inf's "WinUsb Device" entry is found by its hardware ID, so it works in every display language.
constexpr wchar_t kWinUsbId[] = L"USB\\MS_COMP_WINUSB";
constexpr GUID kUsbDeviceClass = {0x88bae032, 0x5a81, 0x49f0, {0xbc, 0x3d, 0xa4, 0xff, 0x13, 0x82, 0x16, 0xd6}};

bool IsWinUsbEntry(HDEVINFO set, SP_DEVINFO_DATA* dev, SP_DRVINFO_DATA_W* driver) {
  DWORD size = 0;
  SetupDiGetDriverInfoDetailW(set, dev, driver, nullptr, 0, &size);
  if (size < sizeof(SP_DRVINFO_DETAIL_DATA_W)) size = sizeof(SP_DRVINFO_DETAIL_DATA_W);
  std::vector<uint8_t> buffer(size + 2 * sizeof(wchar_t));
  auto* detail = reinterpret_cast<SP_DRVINFO_DETAIL_DATA_W*>(buffer.data());
  detail->cbSize = sizeof(SP_DRVINFO_DETAIL_DATA_W);
  if (!SetupDiGetDriverInfoDetailW(set, dev, driver, detail, size, nullptr)) return false;
  for (const wchar_t* id = detail->HardwareID; *id; id += wcslen(id) + 1) {
    if (_wcsicmp(id, kWinUsbId) == 0) return true;
  }
  return false;
}

// Selects "WinUsb Device" from Windows' winusb.inf for the devnode and installs it.
bool InstallWinUsb(HDEVINFO set, SP_DEVINFO_DATA* dev, std::string* error) {
  // The class driver list holds the drivers of the device's own class, so it needs WinUSB's class first.
  wchar_t guid[64] = {};
  StringFromGUID2(kUsbDeviceClass, guid, 64);
  if (!SetupDiSetDeviceRegistryPropertyW(set, dev, SPDRP_CLASSGUID, reinterpret_cast<const BYTE*>(guid),
                                         static_cast<DWORD>((wcslen(guid) + 1) * sizeof(wchar_t)))) {
    *error = "setting its class: " + Win32Text(GetLastError());
    return false;
  }
  SP_DEVINSTALL_PARAMS_W params{sizeof params};
  if (!SetupDiGetDeviceInstallParamsW(set, dev, &params)) {
    *error = "install parameters: " + Win32Text(GetLastError());
    return false;
  }
  wchar_t windows[MAX_PATH] = {};
  GetWindowsDirectoryW(windows, MAX_PATH);
  swprintf(params.DriverPath, MAX_PATH, L"%ls\\INF\\winusb.inf", windows);
  params.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
  params.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
  if (!SetupDiSetDeviceInstallParamsW(set, dev, &params) || !SetupDiBuildDriverInfoList(set, dev, SPDIT_CLASSDRIVER)) {
    *error = "listing Windows' WinUSB driver: " + Win32Text(GetLastError());
    return false;
  }
  bool ok = false;
  SP_DRVINFO_DATA_W driver{sizeof driver};
  *error = "Windows' winusb.inf has no \"WinUsb Device\"";
  for (DWORD i = 0; SetupDiEnumDriverInfoW(set, dev, SPDIT_CLASSDRIVER, i, &driver); ++i) {
    if (!IsWinUsbEntry(set, dev, &driver)) continue;
    BOOL reboot = FALSE;
    ok = SetupDiSetSelectedDriverW(set, dev, &driver) && DiInstallDevice(nullptr, set, dev, &driver, 0, &reboot);
    if (!ok) *error = "installing WinUSB: " + Win32Text(GetLastError());
    break;
  }
  SetupDiDestroyDriverInfoList(set, dev, SPDIT_CLASSDRIVER);
  return ok;
}

bool WaitForInterface(const std::wstring& instance, int ms) {
  for (int waited = 0;; waited += 100) {
    if (!FindInterface(kDfuInterfaceGuid, instance).empty()) return true;
    if (waited >= ms) return false;
    ::Sleep(100);
  }
}

}  // namespace

bool BindWinUsb(const std::wstring& instance, std::string* error) {
  if (!FindInterface(kDfuInterfaceGuid, instance).empty()) return true;
  if (!SetInterfaceGuid(instance, error)) return false;
  HDEVINFO set = SetupDiCreateDeviceInfoList(nullptr, nullptr);
  if (set == INVALID_HANDLE_VALUE) {
    *error = Win32Text(GetLastError());
    return false;
  }
  SP_DEVINFO_DATA dev{sizeof dev};
  bool ok = SetupDiOpenDeviceInfoW(set, instance.c_str(), nullptr, 0, &dev) != FALSE;
  if (!ok) {
    *error = "opening the device: " + Win32Text(GetLastError());
  } else {
    ok = InstallWinUsb(set, &dev, error);
  }
  SetupDiDestroyDeviceInfoList(set);
  if (!ok) return false;
  if (WaitForInterface(instance, 5000)) return true;
  // The install may have reset the Device Parameters: write the interface GUID again and restart the device.
  if (!SetInterfaceGuid(instance, error) || !RestartNode(instance, error)) return false;
  if (WaitForInterface(instance, 5000)) return true;
  *error = "WinUSB is on, but Windows didn't open its interface";
  return false;
}

// ---- The install sequence's USB side ------------------------------------------------------------------------------

namespace {

constexpr wchar_t kAvidDevice[] = L"USB\\VID_0DBA&PID_3000";
constexpr wchar_t kUpdateDevice[] = L"USB\\VID_0DBA&PID_3001";
constexpr wchar_t kTiBootDevice[] = L"USB\\VID_0451&PID_3200";
constexpr const wchar_t* kOpenDevices[] = {L"USB\\VID_1209&PID_4D32", L"USB\\VID_1209&PID_0001"};

// The devnode that carries the DFU interface: interface 0 of the composite device in normal mode, the whole
// device in update mode (it has one interface).
std::wstring DfuNode(Mode mode) {
  if (mode == Mode::Avid) {
    auto nodes = FindNodes(std::wstring(kAvidDevice) + L"&MI_00");
    return nodes.empty() ? std::wstring() : nodes[0].instance;
  }
  auto nodes = FindNodes(std::wstring(kUpdateDevice) + L"&MI_00");
  if (nodes.empty()) nodes = FindNodes(kUpdateDevice);
  return nodes.empty() ? std::wstring() : nodes[0].instance;
}

}  // namespace

Found WindowsUsb::Scan() {
  Found found;
  int count = 0;
  auto add = [&](const wchar_t* id, Mode mode) {
    for (const UsbNode& node : FindNodes(id)) {
      ++count;
      found = {mode, node.revision};
    }
  };
  add(kAvidDevice, Mode::Avid);
  add(kUpdateDevice, Mode::Update);
  add(kTiBootDevice, Mode::TiBoot);
  // 1209:0001 is a test ID other gadgets carry too; alone it counts only with the firmware's product name.
  add(kOpenDevices[0], Mode::Open);
  for (const UsbNode& node : FindNodes(kOpenDevices[1])) {
    if (IsMboxName(node.instance)) ++count, found = {Mode::Open, node.revision};
  }
  if (count > 1) found.mode = Mode::Several;
  return found;
}

bool WindowsUsb::Prepare(Mode mode, std::string* error) {
  std::wstring node;
  for (int waited = 0; waited < 10000 && (node = DfuNode(mode)).empty(); waited += 250) ::Sleep(250);
  if (node.empty()) {
    *error = mode == Mode::Avid ? "Windows doesn't list it. If Avid's Mbox driver is installed, uninstall it and restart"
                                : "Windows doesn't list it";
    return false;
  }
  if (log_) log_("WinUSB for " + Narrow(node));
  return BindWinUsb(node, error);
}

std::unique_ptr<dfu::Transport> WindowsUsb::Open(Mode mode, std::string* error) {
  const std::wstring node = DfuNode(mode);
  if (node.empty()) {
    *error = "it's gone";
    return nullptr;
  }
  auto usb = std::make_unique<WinUsbDfu>();
  if (!usb->Open(node, 0, error)) return nullptr;
  return usb;
}

bool WindowsUsb::Reset(Mode mode, std::string* error) {
  auto nodes = FindNodes(mode == Mode::Avid ? kAvidDevice : kUpdateDevice);
  if (nodes.empty()) {
    *error = "it's gone";
    return false;
  }
  return CyclePort(nodes[0].instance, error);
}

bool WinUsbDfu::Open(const std::wstring& instance, uint8_t interface_number, std::string* error) {
  Close();
  std::wstring path = FindInterface(kDfuInterfaceGuid, instance);
  if (path.empty()) {
    *error = "WinUSB hasn't registered the device interface";
    return false;
  }
  file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
  if (file_ == INVALID_HANDLE_VALUE) {
    *error = "opening the device: " + Win32Text(GetLastError());
    return false;
  }
  if (!WinUsb_Initialize(file_, &usb_)) {
    *error = "WinUsb_Initialize: " + Win32Text(GetLastError());
    usb_ = nullptr;
    Close();
    return false;
  }
  ULONG timeout = kTimeoutMs;
  WinUsb_SetPipePolicy(usb_, 0, PIPE_TRANSFER_TIMEOUT, sizeof timeout, &timeout);
  interface_ = interface_number;
  return true;
}

void WinUsbDfu::Close() {
  if (usb_) {
    WinUsb_Free(usb_);
    usb_ = nullptr;
  }
  if (file_ != INVALID_HANDLE_VALUE) {
    CloseHandle(file_);
    file_ = INVALID_HANDLE_VALUE;
  }
}

bool WinUsbDfu::ConfigDescriptor(std::vector<uint8_t>* config, std::string* error) {
  uint8_t buffer[4096] = {};
  ULONG got = 0;
  if (!WinUsb_GetDescriptor(usb_, USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0, buffer, sizeof buffer, &got)) {
    *error = Win32Text(GetLastError());
    return false;
  }
  config->assign(buffer, buffer + got);
  return true;
}

bool WinUsbDfu::Out(uint8_t request, uint16_t value, const uint8_t* data, uint16_t length, std::string* error) {
  if (!usb_) {
    *error = "not open";
    return false;
  }
  WINUSB_SETUP_PACKET setup{kClassOut, request, value, interface_, length};
  ULONG done = 0;
  if (!WinUsb_ControlTransfer(usb_, setup, const_cast<uint8_t*>(data), length, &done, nullptr)) {
    *error = Win32Text(GetLastError());
    return false;
  }
  if (done != length) {
    *error = "sent " + std::to_string(done) + " of " + std::to_string(length) + " bytes";
    return false;
  }
  return true;
}

bool WinUsbDfu::In(uint8_t request, uint16_t value, uint8_t* data, uint16_t length, uint16_t* got,
                   std::string* error) {
  if (!usb_) {
    *error = "not open";
    return false;
  }
  WINUSB_SETUP_PACKET setup{kClassIn, request, value, interface_, length};
  ULONG done = 0;
  if (!WinUsb_ControlTransfer(usb_, setup, data, length, &done, nullptr)) {
    *error = Win32Text(GetLastError());
    return false;
  }
  *got = static_cast<uint16_t>(done);
  return true;
}

}  // namespace fi
