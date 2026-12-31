#include "hub/system_probe.h"

#include <windows.h>
#include <audiopolicy.h>
#include <cfgmgr32.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>

#include "hub/maintenance_win.h"
#include "hub/meters.h"
#include "hub/usb_ids.h"

namespace {

// Each endpoint's shared-mode format (Sound settings > Advanced): PKEY_AudioEngine_DeviceFormat, a WAVEFORMATEX.
const PROPERTYKEY kDeviceFormatKey = {{0xf19f064d, 0x082c, 0x4e27, {0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c}}, 0};
// Windows' arrival time of a device: DEVPKEY_Device_LastArrivalDate, a FILETIME.
const DEVPROPKEY kLastArrivalKey = {{0x83da6326, 0x97a6, 0x4088, {0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29}}, 102};

std::wstring Upper(std::wstring s) {
  for (auto& c : s) c = static_cast<wchar_t>(std::towupper(c));
  return s;
}

std::wstring DeviceId(DEVINST devinst) {
  wchar_t id[MAX_DEVICE_ID_LEN] = {};
  return CM_Get_Device_IDW(devinst, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS ? id : L"";
}

// Started without a problem: problem stays 0. Otherwise problem gets the Device Manager code, or
// CM_PROB_NOT_CONFIGURED when there is none.
bool DevnodeOk(DEVINST devinst, ULONG* problem) {
  ULONG status = 0;
  *problem = 0;
  if (CM_Get_DevNode_Status(&status, problem, devinst, 0) != CR_SUCCESS) {
    *problem = CM_PROB_NOT_CONFIGURED;
    return false;
  }
  if (status & DN_HAS_PROBLEM) return false;
  *problem = 0;
  if (!(status & DN_STARTED)) {
    *problem = CM_PROB_NOT_CONFIGURED;
    return false;
  }
  return true;
}

uint64_t SystemNow() {
  FILETIME now;
  GetSystemTimeAsFileTime(&now);
  return static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime;
}

uint64_t LastArrival(DEVINST devinst) {
  DEVPROPTYPE type = 0;
  FILETIME time{};
  ULONG size = sizeof time;
  if (CM_Get_DevNode_PropertyW(devinst, &kLastArrivalKey, &type, reinterpret_cast<PBYTE>(&time), &size, 0) !=
          CR_SUCCESS ||
      type != DEVPROP_TYPE_FILETIME) {
    return 0;
  }
  return static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

// bcdDevice from the hardware IDs' REV_xxxx.
uint16_t FirmwareRevision(DEVINST devinst) {
  ULONG size = 0;
  CM_Get_DevNode_Registry_PropertyW(devinst, CM_DRP_HARDWAREID, nullptr, nullptr, &size, 0);
  if (!size) return 0;
  std::wstring ids(size / sizeof(wchar_t) + 1, L'\0');
  if (CM_Get_DevNode_Registry_PropertyW(devinst, CM_DRP_HARDWAREID, nullptr, ids.data(), &size, 0) != CR_SUCCESS) {
    return 0;
  }
  for (const wchar_t* id = ids.c_str(); *id; id += wcslen(id) + 1) {
    std::wstring upper = Upper(id);
    size_t at = upper.find(L"&REV_");
    if (at != std::wstring::npos) return static_cast<uint16_t>(wcstoul(upper.c_str() + at + 5, nullptr, 16));
  }
  return 0;
}

// This hub or another copy of it, such as a --snapshot run next to the one in the tray. Windows reports a
// running exe's current name, so a hub moved aside for a rebuild (mbox2hub.exe.old) counts too.
bool IsHubProcess(DWORD process) {
  if (process == GetCurrentProcessId()) return true;
  HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
  if (!handle) return false;
  wchar_t path[1024];
  DWORD size = ARRAYSIZE(path);
  bool hub = false;
  if (QueryFullProcessImageNameW(handle, 0, path, &size)) {
    const wchar_t* slash = wcsrchr(path, L'\\');
    hub = _wcsnicmp(slash ? slash + 1 : path, L"mbox2hub.exe", 12) == 0;
  }
  CloseHandle(handle);
  return hub;
}

}  // namespace

struct SystemProbe::State {
  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
  Microsoft::WRL::ComPtr<IAudioSessionManager2> sessions;
  uint64_t service = 0;  // AudioServiceInstance() when the two above were made
};

SystemProbe::SystemProbe() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  state_ = std::make_unique<State>();
}

SystemProbe::~SystemProbe() {
  state_.reset();
  CoUninitialize();
}

UsbError SystemProbe::ReadString(const std::wstring& instance, uint8_t index, std::wstring* text) {
  return ReadStringThroughHub(instance, index, text);
}

SystemProbe::Device SystemProbe::Scan() {
  using Presence = DeviceLink::Presence;
  using Maintenance = DeviceLink::Maintenance;
  Device result, *s = &result;

  const ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
  ULONG length = 0;
  if (CM_Get_Device_ID_List_SizeW(&length, L"USB", flags) != CR_SUCCESS || length <= 1) return result;
  std::wstring list(length, L'\0');
  if (CM_Get_Device_ID_ListW(L"USB", list.data(), length, flags) != CR_SUCCESS) return result;
  DEVINST device = 0;
  for (const wchar_t* id = list.c_str(); *id; id += wcslen(id) + 1) {
    std::wstring upper = Upper(id);
    if (upper.rfind(L"USB\\VID_0DBA&PID_3000\\", 0) == 0 && s->presence == Presence::Absent) {
      s->presence = Presence::AvidFirmware;
    } else if (upper.rfind(L"USB\\VID_0451&PID_3200\\", 0) == 0 && s->presence == Presence::Absent) {
      s->presence = Presence::BootRom;
    } else if (HasOpenFirmwareId(upper) &&
               CM_Locate_DevNodeW(&device, const_cast<wchar_t*>(id), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
               IsOpenFirmwareMbox(device)) {  // not another gadget on pid.codes' shared test ID
      s->presence = Presence::OpenFirmware;
      s->instance = id;
      break;
    }
  }
  if (s->presence != Presence::OpenFirmware) return result;

  s->firmware = FirmwareRevision(device);
  if (const uint64_t arrival = LastArrival(device)) {
    s->connected_seconds = std::max(0.0, static_cast<double>(static_cast<int64_t>(SystemNow() - arrival)) / 1e7);
  }
  bool found_audio = false;
  DEVINST child = 0;
  for (CONFIGRET cr = CM_Get_Child(&child, device, 0); cr == CR_SUCCESS; cr = CM_Get_Sibling(&child, child, 0)) {
    std::wstring id = Upper(DeviceId(child));
    if (id.find(L"&MI_00\\") != std::wstring::npos) {
      found_audio = true;
      s->audio_ok = DevnodeOk(child, &s->audio_problem);
    } else if (id.find(L"&MI_03\\") != std::wstring::npos) {
      ULONG problem = 0;
      s->maintenance = DevnodeOk(child, &problem) ? Maintenance::Ready : Maintenance::NotLoaded;
      s->maintenance_problem = problem;
    }
  }
  if (!found_audio) s->audio_problem = CM_PROB_NOT_CONFIGURED;
  return result;
}

// The rate of each Mbox endpoint's shared-mode format, as Windows' audio engine will open it.
void SystemProbe::Rates(int* play, int* record) {
  int rates[2] = {};
  if (state_->enumerator) {
    for (int i = 0; i < 2; ++i) {
      Microsoft::WRL::ComPtr<IMMDevice> device = FindMboxEndpoint(state_->enumerator.Get(), i ? eCapture : eRender);
      Microsoft::WRL::ComPtr<IPropertyStore> store;
      PROPVARIANT value;
      PropVariantInit(&value);
      if (device && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) &&
          SUCCEEDED(store->GetValue(kDeviceFormatKey, &value)) && value.vt == VT_BLOB &&
          value.blob.cbSize >= sizeof(WAVEFORMATEX)) {
        rates[i] = static_cast<int>(reinterpret_cast<const WAVEFORMATEX*>(value.blob.pBlobData)->nSamplesPerSec);
      }
      PropVariantClear(&value);
    }
  }
  *play = rates[0];
  *record = rates[1];
}

// Whether any program has an active audio session on the Mbox's speakers. When the last one stops,
// Windows keeps the Mbox's playback interface on for a few seconds with no packets (it pauses the stream
// before closing it), and does the same for several seconds after the Mbox is plugged in: that's not a
// dropout.
bool SystemProbe::Playing() {
  uint64_t service = AudioServiceInstance();
  if (service != state_->service) {
    state_->sessions.Reset();
    state_->enumerator.Reset();
    state_->service = service;
  }
  if (!state_->enumerator &&
      FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&state_->enumerator)))) {
    return false;
  }
  if (!state_->sessions) {
    Microsoft::WRL::ComPtr<IMMDevice> speakers = FindMboxEndpoint(state_->enumerator.Get(), eRender);
    if (!speakers ||
        FAILED(speakers->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, &state_->sessions))) {
      state_->sessions.Reset();
      return false;
    }
  }
  Microsoft::WRL::ComPtr<IAudioSessionEnumerator> list;
  if (FAILED(state_->sessions->GetSessionEnumerator(&list))) {
    state_->sessions.Reset();  // the endpoint went away; find it again next time
    return false;
  }
  int count = 0;
  list->GetCount(&count);
  for (int i = 0; i < count; ++i) {
    Microsoft::WRL::ComPtr<IAudioSessionControl> session;
    Microsoft::WRL::ComPtr<IAudioSessionControl2> session2;
    AudioSessionState state = AudioSessionStateInactive;
    DWORD process = 0;
    if (FAILED(list->GetSession(i, &session)) || FAILED(session->GetState(&state)) || state != AudioSessionStateActive) {
      continue;
    }
    // A hub's loopback capture of the speakers (analysis views, a --snapshot run) plays nothing, though it
    // starts the playback stream without packets.
    if (SUCCEEDED(session.As(&session2)) && SUCCEEDED(session2->GetProcessId(&process)) && process &&
        IsHubProcess(process)) {
      continue;
    }
    return true;
  }
  return false;
}
