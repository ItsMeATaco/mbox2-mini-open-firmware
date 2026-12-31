#include "hub/model.h"

#include <cmath>
#include <cstdlib>

#include "hub/text.h"

namespace {

constexpr int kLockedPhase = 100;  // MCLK cycles (8 us) of accumulated lock error

// What each system's hub says differently.
#ifdef _WIN32
constexpr wchar_t kOwnDriver[] =
    L" \x00B7 USB Audio Class on Windows' own driver";
constexpr wchar_t kNoAudioDriver[] =
    L"Firmware %ls, but Windows' audio driver isn't running on it (code %lu): replug the Mbox.";
constexpr wchar_t kNoLinkSubtitle[] =
    L" \x00B7 replug to load the maintenance link";
constexpr wchar_t kRatesDiffer[] =
    L"Windows plays at %.1f kHz but records at %.1f kHz: set both the same (Sound settings \x203A Mbox \x203A Advanced)";
constexpr wchar_t kNoLinkTile[] =
    L"replug to read it";
constexpr wchar_t kNoOutput[] =
    L"The Mbox's speakers endpoint isn't active.";
constexpr wchar_t kPausedBySystem[] =
    L"Windows paused it";
constexpr wchar_t kNoLinkInstall[] =
    L"Needs the maintenance interface, which Windows didn't load (code %lu): unplug and replug the Mbox.";
constexpr wchar_t kAvidNote[] =
    L"Avid's original firmware: afterwards the Mbox needs Avid's driver again, and this hub can't reach it.";
constexpr wchar_t kAvidQuestion[] =
    L". Afterwards the Mbox needs Avid's driver again (which needs Memory Integrity off), and this hub can't reach it any "
    L"more. The Mbox 2 Mini installer can put the open firmware back.";
constexpr wchar_t kInputsSource[] =
    L"Inputs 1 and 2 as Windows records them from \"Line (Mbox 2 Mini)\".";
constexpr wchar_t kOutputSource[] =
    L"Output: what Windows plays to the Mbox, by loopback. A DAW using exclusive mode or ASIO doesn't show here.";
#else
constexpr wchar_t kOwnDriver[] =
    L" \x00B7 USB Audio Class on Linux's own driver";
constexpr wchar_t kNoAudioDriver[] =
    L"Firmware %ls, but Linux's audio driver (snd-usb-audio) isn't running on it: replug the Mbox.";
constexpr wchar_t kNoLinkSubtitle[] =
    L" \x00B7 no permission for the maintenance link";
constexpr wchar_t kRatesDiffer[] =
    L"Playing at %.1f kHz but recording at %.1f kHz: the Mbox has one clock, so set both the same";
constexpr wchar_t kNoLinkTile[] =
    L"needs permission";
constexpr wchar_t kNoOutput[] =
    L"The sound server doesn't list the Mbox's output.";
constexpr wchar_t kPausedBySystem[] =
    L"the system paused it";
constexpr wchar_t kNoLinkInstall[] =
    L"This user may not change the Mbox's firmware yet: run the Mbox 2 Mini installer again to allow it.";
constexpr wchar_t kAvidNote[] =
    L"Avid's original firmware: afterwards this hub can't reach the Mbox.";
constexpr wchar_t kAvidQuestion[] =
    L". Afterwards this hub can't reach the Mbox any more. The Mbox 2 Mini installer can put the open firmware back.";
constexpr wchar_t kInputsSource[] =
    L"Inputs 1 and 2 as the sound server records them from the Mbox.";
constexpr wchar_t kOutputSource[] =
    L"Output: what the sound server plays to the Mbox. A program that opens the Mbox directly (ALSA) doesn't show here.";
#endif

}  // namespace

int FirmwareNumber(uint16_t bcd) { return (bcd >> 8) * 100 + (bcd >> 4 & 15) * 10 + (bcd & 15); }

void FillModel(const ModelInput& in, UiModel* model) {
  using Presence = DeviceLink::Presence;
  using Maintenance = DeviceLink::Maintenance;
  using State = DeviceLink::Install::State;
  UiModel& m = *model;
  const DeviceLink::Status& s = in.status;
  const bool open = s.presence == Presence::OpenFirmware;
  const bool ready = open && s.maintenance == Maintenance::Ready;

  // ---- Header
  m.rate.clear();
  m.rate_kind = 0;
  switch (s.presence) {
    case Presence::OpenFirmware:
      m.status = s.audio_ok ? L"Connected" : L"Needs attention";
      m.status_kind = s.audio_ok ? 1 : 2;
      m.subtitle = L"Open firmware " + Bcd(s.firmware) + kOwnDriver;
      if (!s.audio_ok) {
        m.subtitle = Printf(kNoAudioDriver, Bcd(s.firmware).c_str(), s.audio_problem);
      } else if (s.maintenance == Maintenance::NotLoaded) {
        m.subtitle += kNoLinkSubtitle;
      }
      if (s.audio_ok) {
        // The clock's rate (both directions); without the maintenance link, firmware before v0.24 or before the
        // first read, the rate the system plays at.
        const int rate = s.rate_reported ? s.rate : s.system_play_rate ? s.system_play_rate : s.rate;
        m.rate = rate == 44100 ? L"44.1 kHz" : rate ? Printf(L"%d kHz", rate / 1000) : L"";
        m.rate_kind = 0;
        if (s.system_play_rate && s.system_rec_rate && s.system_play_rate != s.system_rec_rate) {
          // One clock serves both directions: whichever starts second fails while the other runs.
          m.rate_kind = 2;
          m.subtitle = Printf(kRatesDiffer, s.system_play_rate / 1000.0, s.system_rec_rate / 1000.0);
        }
      }
      break;
    case Presence::AvidFirmware:
      m.status = L"Avid firmware";
      m.status_kind = 2;
      m.subtitle = L"The Mbox runs Avid's firmware. Run the installer again to put the open firmware on.";
      break;
    case Presence::BootRom:
      m.status = L"No firmware";
      m.status_kind = 2;
      m.subtitle = L"The Mbox started in TI's boot mode: its EEPROM has no valid image. Write one with the Pi.";
      break;
    default:
      m.status = L"Not connected";
      m.status_kind = 0;
      m.subtitle = L"Plug in the Mbox to start.";
      break;
  }

  // ---- Meters
  m.inputs_live = in.inputs_live;
  m.outputs_live = in.outputs_found;
  m.meters_note.clear();
  if (open && s.audio_ok) {
    if (!in.inputs_note.empty()) {
      m.meters_note = L"Inputs: " + in.inputs_note;
    } else if (!m.outputs_live) {
      m.meters_note = kNoOutput;
    }
  }

  // ---- Tiles
  for (auto& attention : m.tile_attention) attention = false;
  const wchar_t* no_link = L"";
  switch (s.maintenance) {
    case Maintenance::NotLoaded: no_link = kNoLinkTile; break;
    case Maintenance::InUse: no_link = L"maintenance link in use"; break;
    case Maintenance::Missing: no_link = L"needs firmware v0.19+"; break;
    default: no_link = L"maintenance link failed"; break;
  }
  if (!open) {
    m.tile_value[0] = L"\x2014";
    m.tile_sub[0] = L"not plugged in";
  } else if (s.clock_valid) {
    bool locked = std::abs(s.phase) <= kLockedPhase;
    m.tile_value[0] = locked ? L"Locked" : L"Settling";
    m.tile_attention[0] = !locked;
    m.tile_sub[0] = Printf(L"%+.1f ppm \x00B7 phase %+d", s.clock_ppm, s.phase);
  } else {
    m.tile_value[0] = L"\x2014";
    m.tile_sub[0] = ready ? L"reading\x2026" : no_link;
  }

  m.tile_value[1] = std::to_wstring(s.dropouts);
  if (!s.recent.empty()) {
    m.tile_sub[1] = L"last at " + Clock(s.recent.back().time);
    m.tile_attention[1] = std::time(nullptr) - s.recent.back().time < 60;
  } else {
    m.tile_sub[1] = L"none since " + Clock(in.started).substr(0, 5);
  }

  if (!open || !s.counters_valid) {
    m.tile_value[2] = L"\x2014";
    m.tile_sub[2] = !open ? L"" : s.counters_old ? L"needs firmware v0.23+" : L"counters unavailable";
  } else if (!s.streaming || s.paused) {
    m.tile_value[2] = L"\x2014";
    m.tile_sub[2] = s.overflows ? Printf(L"no playback \x00B7 %u ovf.", s.overflows) : L"no playback";
  } else {
    m.tile_value[2] = Printf(L"%.0f/s", s.missed_rate);
    m.tile_sub[2] = Printf(L"usually %.0f/s \x00B7 %u overflow%ls", s.missed_usual, s.overflows,
                                s.overflows == 1 ? L"" : L"s");
  }

  if (!open || !s.counters_valid) {
    m.tile_value[3] = L"\x2014";
    m.tile_sub[3] = open ? L"" : L"not plugged in";
  } else if (s.paused) {
    m.tile_value[3] = L"Paused";
    m.tile_sub[3] = s.playing ? L"open, but no packets" : kPausedBySystem;
    m.tile_attention[3] = s.playing;
  } else if (s.streaming) {
    m.tile_value[3] = L"Running";
    if (s.stream_seconds < 0) {
      m.tile_sub[3] = L"since before the hub looked";
    } else if (s.stream_seconds < 60) {
      m.tile_sub[3] = Printf(L"for %.0f s", s.stream_seconds);
    } else {
      m.tile_sub[3] = Printf(L"for %d min", static_cast<int>(s.stream_seconds / 60));
    }
  } else {
    m.tile_value[3] = L"Idle";
    m.tile_sub[3] = L"nothing playing to it";
  }

  // ---- Converter reset (firmware v0.27+): the DAC alone until the Mbox has been connected for 15 s
  m.reset_label.clear();
  if (open && s.firmware >= MaintenanceLink::kConvResetFirmware) {
    m.reset_label = s.reset_adc ? L"Reset converters" : L"Reset DAC";
  }
  m.reset_enabled = s.can_reset;

  // ---- Firmware
  m.fw_installed = open ? Bcd(s.firmware) + L" installed" : L"";
  m.fw_image = FileName(in.image_path);
  m.fw_image_ok = in.image_problem.empty() && !in.image_path.empty();
  if (in.image_path.empty()) {
    m.fw_image_info = L"Choose a firmware image (.bin)";
  } else if (!in.image_problem.empty()) {
    m.fw_image_info = L"Not usable: " + Widen(in.image_problem);
  } else {
    m.fw_image_info = (in.image.avid ? L"Avid's firmware " : L"") + Version(in.image.version) + L" \x00B7 " +
                           Grouped(in.image.size) + L" bytes of code \x00B7 sum " + Printf(L"%04X OK", in.image.checksum);
  }
  const int installed = open ? FirmwareNumber(s.firmware) : -1;
  m.fw_busy = s.install.state == State::Running;
  m.fw_can_install = ready && m.fw_image_ok && !m.fw_busy;
  m.fw_progress = s.install.total ? static_cast<float>(s.install.done) / s.install.total : 0.0f;
  m.fw_note_kind = 0;
  if (m.fw_busy) {
    m.fw_note = Widen(s.install.stage) + Printf(L" \x00B7 %d%%", s.install.total ? s.install.done * 100 / s.install.total : 0);
  } else if (s.install.state == State::Done && s.install.replug) {
    m.fw_note = L"Installed " + Version(s.install.version) + L". Unplug the Mbox and plug it back in before "
                     L"listening: a reboot can leave the DAC stuck.";
    m.fw_note_kind = 2;
  } else if (s.install.state == State::Done) {
    m.fw_note = L"Installed " + Version(s.install.version) + L". The Mbox restarts into it; no replug needed.";
  } else if (s.install.state == State::Failed) {
    m.fw_note = L"Failed: " + Widen(s.install.error) + L" Keep the Mbox plugged in and try again.";
    m.fw_note_kind = 3;
  } else if (!open) {
    m.fw_note = L"Plug in the Mbox with the open firmware to update it over USB.";
  } else if (s.maintenance == Maintenance::NotLoaded) {
    m.fw_note = Printf(kNoLinkInstall, s.maintenance_problem);
    m.fw_note_kind = 2;
  } else if (s.maintenance == Maintenance::InUse) {
    m.fw_note = L"Another program has the maintenance interface open.";
    m.fw_note_kind = 2;
  } else if (s.maintenance == Maintenance::Missing) {
    m.fw_note = L"This firmware has no maintenance interface (v0.19+): use the Raspberry Pi.";
    m.fw_note_kind = 2;
  } else if (m.fw_image_ok && in.image.avid) {
    m.fw_note = kAvidNote;
    m.fw_note_kind = 2;
  } else if (m.fw_image_ok && in.image.version == installed) {
    m.fw_note = in.image.NeedsReplug() ? L"Same version as installed. Takes about 30 s; replug the Mbox afterwards."
                                          : L"Same version as installed. Takes about 30 s.";
  } else if (m.fw_image_ok && in.image.version > installed) {
    m.fw_note = L"Newer than the Mbox's " + Bcd(s.firmware) + L". Takes about 30 s" +
                     (in.image.NeedsReplug() ? L"; replug the Mbox afterwards." : L".");
    m.fw_note_kind = 2;
  } else if (m.fw_image_ok && !in.image.NeedsReplug()) {
    m.fw_note = L"Takes about 30 s; sound stops for a few seconds while the Mbox reboots.";
  } else {
    m.fw_note = L"Takes about 30 s; sound stops when the Mbox reboots. Replug it afterwards.";
  }

  // ---- Dropout log
  m.log_times.clear();
  m.log_texts.clear();
  for (auto it = s.recent.rbegin(); it != s.recent.rend(); ++it) {
    m.log_times.push_back(Clock(it->time));
    m.log_texts.push_back(Widen(it->text));
  }
  m.log_empty = L"No dropouts since the hub started at " + Clock(in.started).substr(0, 5) + L".";
  if (open && s.counters_old) {
    m.log_empty += L" Watching for them needs firmware v0.23 or later.";
  }
  m.log_footer = L"Counters checked every second \x00B7 full log in " + in.log_name;

  // ---- Analysis captions
  if (m.view != View::Loudness && m.source == 1) {
    m.analysis_note = !in.inputs_note.empty()
                               ? L"Inputs: " + in.inputs_note
                               : kInputsSource;
  } else {
    m.analysis_note = !in.output_note.empty()
                               ? L"Output: " + in.output_note
                               : kOutputSource;
  }
}

std::wstring InstallQuestion(const FirmwareImage& image, const std::wstring& path, uint16_t installed) {
  std::wstring text = L"Install firmware " + Version(image.version) + L" on the Mbox?\n\n" + FileName(path) +
                      L", " + Grouped(image.size) + L" bytes of code, replacing " + Bcd(installed) +
                      L".\n\nIt takes about 30 seconds. Keep the Mbox plugged in until the hub says it's done. Sound "
                      L"may crackle while it writes and " +
                      (image.NeedsReplug() ? L"stops when the Mbox reboots; then unplug and replug it."
                                            : L"stops for a few seconds while the Mbox reboots.");
  if (image.avid) {
    text = L"Put Avid's firmware " + Version(image.version) + L" back on the Mbox?\n\n" + FileName(path) +
           L" replaces the open firmware " + Bcd(installed) +
           kAvidQuestion + L"\n\nIt takes about 30 seconds. Keep the Mbox plugged in until the hub says it's done, then unplug and replug it.";
  }
  return text;
}
