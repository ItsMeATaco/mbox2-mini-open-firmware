#include "installer/app.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "installer/firmware.h"

namespace {

std::wstring Wide(const std::string& utf8) {
  std::wstring out;
  for (size_t i = 0; i < utf8.size();) {
    const unsigned char c = static_cast<unsigned char>(utf8[i]);
    const int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t code = extra == 3 ? c & 7 : extra == 2 ? c & 15 : extra == 1 ? c & 31 : c;
    for (int k = 1; k <= extra && i + k < utf8.size(); ++k) code = code << 6 | (utf8[i + k] & 63);
    out += static_cast<wchar_t>(code);
    i += extra + 1;
  }
  return out;
}

std::wstring Release(uint16_t bcd) {
  wchar_t text[16];
  Print(text, L"%x.%02x", bcd >> 8, bcd & 0xFF);
  return text;
}

int Number(uint16_t bcd) { return (bcd >> 12) * 1000 + (bcd >> 8 & 15) * 100 + (bcd >> 4 & 15) * 10 + (bcd & 15); }

}  // namespace

int RunWorker(UsbSystem& usb, bool flash, bool system_part_first, const std::function<std::string()>& system_part,
              const std::function<void(const std::string&)>& send) {
  auto system = [&] {
    const std::string error = system_part();
    send("system " + (error.empty() ? "ok" : error));
    return error.empty();
  };
  bool ok = !system_part_first || system();
  if (flash) {
    Image image;
    FlashResult result;
    const std::string bad = CheckImage(std::vector<uint8_t>(kFirmware, kFirmware + kFirmwareSize), &image);
    if (!bad.empty()) {
      result.detail = "The installer's firmware is damaged (" + bad + "). Download the installer again.";
    } else {
      FlashEvents events;
      events.step = [&](Step step, int percent) {
        send("step " + std::to_string(static_cast<int>(step)) + " " + std::to_string(percent));
      };
      events.log = [&](const std::string& line) { send("log " + line); };
      result = Flash(usb, image, events);
    }
    send("flash " + std::to_string(static_cast<int>(result.outcome)) + " " + std::to_string(result.revision) + " " +
         result.detail);
    ok = ok && (result.outcome == Outcome::Installed || result.outcome == Outcome::AlreadyOpen);
  }
  if (!system_part_first && (ok || !flash)) ok = system() && ok;  // the Mbox comes first
  return ok ? 0 : 1;
}

InstallerApp::InstallerApp(Platform& platform, std::string version) : platform_(platform), version_(std::move(version)) {
  Image image;
  if (CheckImage(std::vector<uint8_t>(kFirmware, kFirmware + kFirmwareSize), &image).empty()) bundled_ = image.version;
  rows_[0].name = L"Open firmware on the Mbox";
  rows_[1].name = L"Mbox Hub on this computer";
  rows_[2].name = platform_.SystemStepName();
  Tick();
}

bool InstallerApp::CanStart() const {
  switch (found_.mode) {
    case Mode::Avid: return confirmed_;
    case Mode::Update:
    case Mode::Open: return true;
    default: return false;
  }
}

void InstallerApp::Tick() {
  if (page_ == Page::Ready) {
    if (ticks_++ % 30 == 0) {
      const Mode before = found_.mode;
      found_ = platform_.Scan();
      if (found_.mode != before) confirmed_ = false;
    }
    rows_[0].note.clear();
    switch (found_.mode) {
      case Mode::None:
        title_ = L"Plug in your Mbox 2 Mini";
        text_ = L"Connect it straight to the computer, not through a USB hub. It shows up here by itself.";
        break;
      case Mode::Avid:
        title_ = L"Mbox 2 found";
        text_ = L"It runs the original firmware " + Release(found_.revision) +
                L". Installing replaces that, with no wires and no soldering, and takes about a minute.";
        break;
      case Mode::Update:
        title_ = L"An unfinished install was found";
        text_ = L"The Mbox is still waiting for its firmware. Leave it plugged in and finish installing now: if it "
                L"loses power first, only the wired install can bring it back.";
        break;
      case Mode::Open:
        title_ = L"Your Mbox already runs the open firmware";
        text_ = L"Version " + Release(found_.revision) + L". This installs Mbox Hub on the computer" +
                (Number(found_.revision) < bundled_ ? L", which can then update the firmware." : L".");
        rows_[0].note = L"already there";
        break;
      case Mode::TiBoot:
        title_ = L"This Mbox has no working firmware";
        text_ = L"Its chip didn't find firmware it can start, and that can't be repaired over USB. The project's page "
                L"on GitHub explains the wired install, which can.";
        break;
      case Mode::Several:
        title_ = L"More than one Mbox is plugged in";
        text_ = L"Leave only the one you want to install on.";
        break;
    }
    rows_[0].mark = found_.mode == Mode::Open ? Mark::Done : Mark::Waiting;
    return;
  }
  if (page_ != Page::Working) return;
  ++ticks_;
  std::vector<std::string> lines;
  const bool running = platform_.ReadWorker(&lines);
  for (const std::string& line : lines) Line(line);
  if (!running) Finish();
}

void InstallerApp::Start() {
  flash_ = found_.mode != Mode::Open;
  have_flash_ = have_system_ = flash_ok_ = system_ok_ = false;
  untouched_ = false;
  error_.clear();
  percent_ = 0;
  step_ = Step::Checking;
  for (Row& row : rows_) row.mark = Mark::Waiting, row.note.clear();
  if (!flash_) rows_[0].mark = Mark::Done, rows_[0].note = L"already there";
  std::string error;
  if (!platform_.StartWorker(flash_, &error)) {
    page_ = Page::Failed;
    title_ = L"Nothing was changed";
    text_ = Wide(error);
    return;
  }
  page_ = Page::Working;
  title_ = flash_ ? L"Getting the Mbox ready" : L"Installing";
  text_ = flash_ ? L"Leave the Mbox plugged in and the computer on until this is done." : L"";
  if (flash_) rows_[0].mark = Mark::Active;
}

void InstallerApp::Line(const std::string& line) {
  platform_.Log(line);
  if (line.rfind("step ", 0) == 0) {
    int step = 0;
    if (std::sscanf(line.c_str() + 5, "%d %d", &step, &percent_) != 2) return;
    step_ = static_cast<Step>(step);
    rows_[0].mark = Mark::Active;
    switch (step_) {
      case Step::Checking:
      case Step::Switching: title_ = L"Switching the Mbox to its update mode"; break;
      case Step::Writing:
        title_ = L"Writing the firmware";
        text_ = L"Don't unplug the Mbox or turn off the computer. If it loses power now, it needs the wired install.";
        break;
      case Step::Starting:
        title_ = L"Starting the new firmware";
        text_ = L"Almost there.";
        percent_ = 100;
        break;
      case Step::Replug:
        title_ = L"Unplug the Mbox, wait 15 seconds, and plug it back in";
        text_ = L"The new firmware is written. The Mbox starts it when it gets power again.";
        break;
      case Step::Done: break;
    }
  } else if (line.rfind("flash ", 0) == 0) {
    int outcome = 0, revision = 0, used = 0;
    if (std::sscanf(line.c_str() + 6, "%d %d %n", &outcome, &revision, &used) < 2) return;
    have_flash_ = true;
    const Outcome o = static_cast<Outcome>(outcome);
    flash_ok_ = o == Outcome::Installed || o == Outcome::AlreadyOpen;
    rows_[0].mark = flash_ok_ ? Mark::Done : Mark::Failed;
    if (flash_ok_) {
      rows_[0].note = L"v" + Release(static_cast<uint16_t>(revision));
      title_ = L"Installing on this computer";
      text_.clear();
    } else {
      error_ = Wide(line.substr(6 + used));
      untouched_ = o == Outcome::Untouched;
      rows_[0].note = untouched_ ? L"not changed" : L"not finished";
    }
  } else if (line.rfind("system ", 0) == 0) {
    have_system_ = true;
    system_ok_ = line == "system ok";
    rows_[2].mark = system_ok_ ? Mark::Done : Mark::Failed;
    if (!system_ok_ && error_.empty()) error_ = std::wstring(rows_[2].name) + L": " + Wide(line.substr(7));
  }
}

void InstallerApp::Finish() {
  if (flash_ && !have_flash_) {
    rows_[0].mark = Mark::Failed;
    error_ = Wide(platform_.StoppedText());
    untouched_ = platform_.Refused();
  }
  if (!have_system_ && flash_ && !flash_ok_) {
    rows_[2].mark = Mark::Skipped;
  } else if (!have_system_) {
    rows_[2].mark = Mark::Failed;
    if (error_.empty()) error_ = Wide(platform_.StoppedText());
  }
  if (flash_ && !flash_ok_) {  // the Mbox comes first: no hub for one it can't use yet
    rows_[1].mark = Mark::Skipped;
    page_ = Page::Failed;
    title_ = untouched_ ? L"The Mbox wasn't changed" : L"The Mbox isn't done yet";
    text_ = error_;
    return;
  }
  const std::string hub = platform_.InstallHub();
  platform_.Log(hub.empty() ? "hub installed" : "hub: " + hub);
  rows_[1].mark = hub.empty() ? Mark::Done : Mark::Failed;
  if (!hub.empty() && error_.empty()) error_ = L"Mbox Hub: " + Wide(hub);
  if (hub.empty() && system_ok_) {
    page_ = Page::Done;
    title_ = L"All done";
    text_ = L"Your Mbox is ready to use, and the computer sees it as a normal sound device. Mbox Hub shows its levels and "
            L"keeps its firmware up to date.";
  } else {
    page_ = Page::Failed;
    title_ = flash_ ? L"The Mbox is done, but not everything installed" : L"Not everything installed";
    text_ = error_;
  }
}

void InstallerApp::DrawRow(Canvas& c, const Row& row, float y) {
  const float x = 44.0f, right = kWidth - 44.0f;
  const PointF at{x + 9.0f, y + 10.0f};
  switch (row.mark) {
    case Mark::Done:
      c.Circle(at, 9.0f, kAccent);
      c.Polyline({{at.x - 4.0f, at.y + 0.3f}, {at.x - 1.2f, at.y + 3.2f}, {at.x + 4.2f, at.y - 3.0f}}, kBg, 1.8f);
      break;
    case Mark::Failed:
      c.Circle(at, 9.0f, kRed);
      c.Line({at.x - 3.2f, at.y - 3.2f}, {at.x + 3.2f, at.y + 3.2f}, kBg, 1.8f);
      c.Line({at.x + 3.2f, at.y - 3.2f}, {at.x - 3.2f, at.y + 3.2f}, kBg, 1.8f);
      break;
    case Mark::Active: {
      c.Ring(at, 8.2f, kControl, 1.6f);
      const float a = ticks_ * 0.18f;
      std::vector<PointF> arc;
      for (int i = 0; i <= 12; ++i) {
        const float t = a + i * 0.13f;
        arc.push_back({at.x + 8.2f * std::cos(t), at.y + 8.2f * std::sin(t)});
      }
      c.Polyline(arc, kAccent, 2.0f);
      break;
    }
    default: c.Ring(at, 8.2f, kControl, 1.6f); break;
  }
  const bool dim = row.mark == Mark::Waiting || row.mark == Mark::Skipped;
  c.Text(row.name, Font::Body, {x + 30.0f, y + 1.0f, right - 120.0f, y + 20.0f}, dim ? kSecondary : kText);
  c.Text(row.note, Font::Small, {right - 120.0f, y + 2.0f, right, y + 20.0f}, kTertiary, Align::Right);
}

void InstallerApp::Draw(Canvas& c) {
  c.Clear(kBg);
  primary_ = secondary_ = check_ = {};
  DrawMbox(c, 24.0f, 20.0f);
  c.Text(L"Mbox 2 Mini", Font::Title, {78.0f, 22.0f, kWidth - 24.0f, 52.0f}, kText);
  c.Text(L"Open firmware and Mbox Hub installer \x00B7 " + Wide(version_), Font::Trimmed,
         {78.0f, 53.0f, kWidth - 24.0f, 72.0f}, kSecondary);

  const RectF card{24.0f, 96.0f, kWidth - 24.0f, kHeight - 82.0f};
  DrawCard(c, card);
  const float x = 44.0f, right = kWidth - 44.0f;
  const bool warn = page_ == Page::Failed || (page_ == Page::Working && step_ == Step::Replug) ||
                    (page_ == Page::Ready && (found_.mode == Mode::Update || found_.mode == Mode::TiBoot));
  c.Text(title_, Font::Heading, {x, 118.0f, right, 140.0f}, warn ? kAmber : kText);
  c.Text(text_, Font::Body, {x, 146.0f, right, 220.0f}, kSecondary);

  // Progress, while the firmware goes in
  if (page_ == Page::Working && flash_ && !have_flash_ && step_ != Step::Replug) {
    const RectF bar{x, 226.0f, right, 234.0f};
    c.Fill(bar, kTrack, 4.0f);
    if (percent_ > 0) c.Fill({bar.left, bar.top, bar.left + (right - x) * percent_ / 100.0f, bar.bottom}, kAccent, 4.0f);
    wchar_t percent[8];
    Print(percent, L"%d%%", percent_);
    if (step_ == Step::Writing) c.Text(percent, Font::Mono, {x, 240.0f, right, 258.0f}, kSecondary, Align::Right);
  }

  // Which Mbox it is: only the user can tell
  if (page_ == Page::Ready && found_.mode == Mode::Avid) {
    check_ = {x, 226.0f, right, 270.0f};
    const bool hover = check_.Contains(mouse_.x, mouse_.y);
    c.Fill(check_, kTile, 8.0f);
    c.Stroke(check_, hover || confirmed_ ? kControl : kBorder, 8.0f);
    const RectF box{x + 14.0f, 239.0f, x + 32.0f, 257.0f};
    if (confirmed_) {
      c.Fill(box, kAccent, 5.0f);
      c.Polyline({{box.left + 4.5f, 248.3f}, {box.left + 7.8f, 251.6f}, {box.left + 13.6f, 244.8f}}, kBg, 2.0f);
    } else {
      c.Stroke(box, hover ? kSecondary : kTertiary, 5.0f, 1.4f);
    }
    c.Text(L"It's the Mbox 2 Mini: the small one, without MIDI and S/PDIF ports", Font::Body,
           {x + 44.0f, 239.0f, right - 8.0f, 260.0f}, kText);
  }

  c.Line({x, 292.0f}, {right, 292.0f}, kBorder);
  c.Text(page_ == Page::Ready ? L"WHAT GETS INSTALLED" : L"PROGRESS", Font::Caps, {x, 308.0f, right, 326.0f}, kTertiary);
  for (int i = 0; i < 3; ++i) DrawRow(c, rows_[i], 338.0f + i * 34.0f);
  if (page_ == Page::Ready) {
    c.Text(found_.mode == Mode::Open ? L"You'll be asked for permission once."
                                     : L"You'll be asked for permission once. The original firmware is replaced. A full-size "
                                       L"Mbox 2 needs its own firmware: don't use this on one.",
           Font::Small, {x, 450.0f, right, card.bottom - 10.0f}, kTertiary);
  }

  // Buttons
  const float top = kHeight - 62.0f, bottom = kHeight - 24.0f;
  auto button = [&](RectF* slot, float r, const std::wstring& label, bool primary, bool enabled) {
    const RectF rect{r - c.TextWidth(label, Font::Body) - 40.0f, top, r, bottom};
    DrawButton(c, rect, label, rect.Contains(mouse_.x, mouse_.y), enabled, primary);
    if (enabled) *slot = rect;
    return rect.left - 10.0f;
  };
  const float edge = kWidth - 24.0f;
  switch (page_) {
    case Page::Ready:
      button(&primary_, edge,
             found_.mode == Mode::Open     ? L"Install Mbox Hub"
             : found_.mode == Mode::Update ? L"Finish installing"
                                           : L"Install",
             true, CanStart());
      break;
    case Page::Working: button(&primary_, edge, L"Installing\x2026", true, false); break;
    case Page::Done: button(&secondary_, button(&primary_, edge, L"Open Mbox Hub", true, true), L"Close", false, true); break;
    case Page::Failed: button(&secondary_, button(&primary_, edge, L"Try again", true, true), L"Open log", false, true); break;
  }
}

bool InstallerApp::Hover(PointF at) {
  mouse_ = at;
  return primary_.Contains(at.x, at.y) || secondary_.Contains(at.x, at.y) || check_.Contains(at.x, at.y);
}

void InstallerApp::Click(PointF at) {
  if (check_.Contains(at.x, at.y)) {
    confirmed_ = !confirmed_;
  } else if (primary_.Contains(at.x, at.y)) {
    if (page_ == Page::Ready) {
      if (CanStart()) Start();
    } else if (page_ == Page::Failed) {
      page_ = Page::Ready;
      ticks_ = 0;
      for (Row& row : rows_) row.mark = Mark::Waiting, row.note.clear();
      Tick();
    } else if (page_ == Page::Done) {
      const std::string error = platform_.LaunchHub();
      if (error.empty()) {
        CloseWindow();
      } else {
        text_ = Wide(error);
      }
    }
  } else if (secondary_.Contains(at.x, at.y)) {
    if (page_ == Page::Done) CloseWindow();
    if (page_ == Page::Failed) platform_.OpenLog();
  }
}

void InstallerApp::Demo(const std::string& state) {
  auto show = [&](Mode mode, uint16_t revision) {
    found_ = {mode, revision};
    page_ = Page::Ready;
    ticks_ = 1;
    Tick();
  };
  show(Mode::None, 0);
  if (state == "avid" || state == "confirmed") show(Mode::Avid, 0x0140), confirmed_ = state == "confirmed";
  if (state == "open") show(Mode::Open, 0x0027);
  if (state == "update") show(Mode::Update, 0x0140);
  if (state == "boot") show(Mode::TiBoot, 0);
  if (state == "writing" || state == "replug" || state == "done" || state == "failed") {
    flash_ = true;
    page_ = Page::Working;
    Line("step 2 64");
    if (state == "replug") Line("step 4 0");
    if (state == "failed") {
      Line("flash 6 0 Writing the firmware didn't finish (block 412: no answer). Leave the Mbox plugged in and try again: it can "
           "still be completed.");
      Line("system ok");
      Finish();
    }
    if (state == "done") {
      Line("flash 0 40 The Mbox runs the open firmware v0.28.");
      Line("system ok");
      rows_[1].mark = Mark::Done;
      page_ = Page::Done;
      title_ = L"All done";
      text_ = L"Your Mbox is ready to use, and the computer sees it as a normal sound device. Mbox Hub shows its levels and "
              L"keeps its firmware up to date.";
    }
  }
}
