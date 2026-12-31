// Runs Flash (flash.h) against a simulated Mbox that answers as Avid's firmware 1.40 does, with faults injected at
// every kind of step. Returns 0 when every check passes.
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "installer/flash.h"

namespace {

int failures = 0;

void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

struct Faults {
  int fail_block = -1;         // this DNLOAD fails once
  int reset_block = -1;        // the bus is reset at this DNLOAD
  int lose_status = -1;        // the status reply after this block is lost
  int failed_detaches = 0;     // resets that come too late after DETACH
  bool no_driver = false;      // Prepare fails in normal mode
  bool ignores_reset = false;  // the final reset has no effect: it needs a replug
  bool dead = false;           // every DNLOAD fails
};

class SimMbox : public UsbSystem {
 public:
  explicit SimMbox(Faults faults, Mode mode = Mode::Avid) : faults_(faults), mode_(mode) {}

  std::vector<uint8_t> chip = std::vector<uint8_t>(8192, 0xEE);
  std::vector<uint8_t> want;
  int early_resets = 0;  // resets by the installer while the chip held part of an image
  uint64_t now = 0;

  Found Scan() override { return {mode_, static_cast<uint16_t>(mode_ == Mode::Open ? 0x0028 : 0x0140)}; }
  bool Prepare(Mode mode, std::string* error) override {
    *error = "no driver";
    return !(faults_.no_driver && mode == Mode::Avid);
  }
  std::unique_ptr<dfu::Transport> Open(Mode mode, std::string* error) override {
    *error = "gone";
    return mode == mode_ ? std::make_unique<Pipe>(*this) : nullptr;
  }
  bool Reset(Mode, std::string*) override {
    if (written_ > 0 && !finished_) ++early_resets;
    BusReset();
    return true;
  }
  void Sleep(uint32_t ms) override {
    now += ms;
    if (faults_.ignores_reset && finished_ && now > 60000) mode_ = Mode::Open;  // the user replugs it
  }

 private:
  void BusReset() {
    if (mode_ == Mode::Avid && state_ == dfu::kAppDetach) {
      state_ = dfu::kAppIdle;
      if (faults_.failed_detaches-- <= 0) mode_ = Mode::Update, state_ = dfu::kDfuIdle;
    } else if (mode_ == Mode::Update) {
      if (finished_ && !faults_.ignores_reset) {
        const bool good = std::equal(want.begin(), want.end(), chip.begin());
        mode_ = good ? Mode::Open : Mode::TiBoot;
      } else {
        state_ = written_ > 0 ? dfu::kDfuError : dfu::kDfuIdle;  // what 1.40 reports after a reset in mid-write
      }
    }
  }

  struct Pipe : dfu::Transport {
    explicit Pipe(SimMbox& m) : m(m) {}
    bool Out(uint8_t request, uint16_t, const uint8_t* data, uint16_t length, std::string* error) override {
      *error = "stall";
      uint8_t& s = m.state_;
      if (request == dfu::kDetach) return s = dfu::kAppDetach, true;
      if (request == dfu::kClrStatus) return s == dfu::kDfuError ? (s = dfu::kDfuIdle, true) : (s = dfu::kDfuError, false);
      if (request == dfu::kAbort) return s == dfu::kDnloadIdle || s == dfu::kDfuIdle ? (s = dfu::kDfuIdle, true) : (s = dfu::kDfuError, false);
      if (request != dfu::kDnload || (s != dfu::kDfuIdle && s != dfu::kDnloadIdle)) return s = dfu::kDfuError, false;
      if (length == 0) return m.finished_ = true, s = dfu::kAvidFinished, true;
      if (s == dfu::kDfuIdle) m.at_ = 0;  // a new download starts at the front of the chip
      const int block = m.blocks_++;
      if (m.faults_.dead || block == m.faults_.fail_block) return false;
      if (block == m.faults_.reset_block) return m.BusReset(), false;
      std::copy(data, data + length, m.chip.begin() + m.at_);
      m.at_ += length;
      m.written_ += length;
      s = dfu::kDnloadSync;
      return true;
    }
    bool In(uint8_t, uint16_t, uint8_t* data, uint16_t, uint16_t* got, std::string* error) override {
      if (m.blocks_ > 0 && m.blocks_ - 1 == m.faults_.lose_status) {
        m.faults_.lose_status = -1;
        *error = "lost";
        return false;
      }
      uint8_t reply[6] = {};
      reply[0] = m.state_ == dfu::kAvidFinished ? 14 : m.state_ == dfu::kDfuError ? 15 : 0;
      reply[4] = m.state_;
      if (m.state_ == dfu::kDnloadSync) m.state_ = dfu::kDnloadIdle;
      std::copy(reply, reply + 6, data);
      *got = 6;
      return true;
    }
    void Sleep(uint32_t ms) override { m.Sleep(ms); }
    SimMbox& m;
  };

  Faults faults_;
  Mode mode_;
  uint8_t state_ = dfu::kAppIdle;
  size_t at_ = 0;
  int blocks_ = 0, written_ = 0;
  bool finished_ = false;
};

std::vector<uint8_t> TestImage() {
  std::vector<uint8_t> b(7001);
  for (size_t i = 12; i < b.size(); ++i) b[i] = static_cast<uint8_t>(i * 37 + (i >> 8));
  const uint8_t id[] = {0x09, 0x12, 0x32, 0x4D};
  std::copy(id, id + 4, b.begin() + 100);
  uint16_t sum = 0;
  for (size_t i = 12; i < b.size(); ++i) sum = static_cast<uint16_t>(sum + b[i]);
  const size_t size = b.size() - 12;
  const uint8_t header[12] = {0x00, 0x32, 0x51, 0x04, 12, 28, 0x0A, 0x01, static_cast<uint8_t>(size),
                              static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(sum), static_cast<uint8_t>(sum >> 8)};
  std::copy(header, header + 12, b.begin());
  return b;
}

void Run(const std::string& name, const Image& image, Faults faults, Outcome want, bool written, Mode mode = Mode::Avid) {
  SimMbox mbox(faults, mode);
  mbox.want = image.bytes;
  bool replug = false;
  FlashEvents events;
  events.step = [&](Step step, int) { replug |= step == Step::Replug; };
  std::string log;
  events.log = [&](const std::string& line) { log += "        " + line + "\n"; };
  const FlashResult r = Flash(mbox, image, events);
  const bool chip = std::equal(image.bytes.begin(), image.bytes.end(), mbox.chip.begin());
  const bool ok = r.outcome == want && chip == written && mbox.early_resets == 0 && replug == faults.ignores_reset;
  Check(ok, name);
  if (!ok) std::printf("%s", log.c_str());
}

}  // namespace

int main() {
  Image image;
  const std::vector<uint8_t> good = TestImage();
  Check(CheckImage(good, &image).empty() && image.version == 28, "a good image passes");
  auto bad = good;
  bad[5000] ^= 1;
  Image other;
  Check(!CheckImage(bad, &other).empty(), "a damaged image doesn't");
  bad = good;
  bad.pop_back();
  Check(!CheckImage(bad, &other).empty(), "nor a cut one");

  Run("normal", image, {}, Outcome::Installed, true);
  for (int block : {0, 1, 437, 875}) {
    const std::string at = " at block " + std::to_string(block);
    Run("a block fails" + at, image, {.fail_block = block}, Outcome::Installed, true);
    Run("a bus reset" + at, image, {.reset_block = block}, Outcome::Installed, true);
    Run("a lost status reply" + at, image, {.lose_status = block}, Outcome::Installed, true);
  }
  Run("two detaches time out", image, {.failed_detaches = 2}, Outcome::Installed, true);
  Run("it never switches", image, {.failed_detaches = 9}, Outcome::Untouched, false);
  Run("no driver", image, {.no_driver = true}, Outcome::Untouched, false);
  Run("a replug is needed", image, {.ignores_reset = true}, Outcome::Installed, true);
  Run("every block fails", image, {.dead = true}, Outcome::Incomplete, false);
  Run("starts in update mode", image, {.no_driver = true}, Outcome::Untouched, false);
  Run("already open", image, {}, Outcome::AlreadyOpen, false, Mode::Open);
  Run("no Mbox", image, {}, Outcome::NoMbox, false, Mode::None);
  Run("two of them", image, {}, Outcome::SeveralMboxes, false, Mode::Several);
  Run("no firmware", image, {}, Outcome::TiBoot, false, Mode::TiBoot);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures != 0;
}
