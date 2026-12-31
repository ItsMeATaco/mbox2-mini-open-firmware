# Mbox 2 Mini open firmware

<a href="https://buymeacoffee.com/itsmeataco"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="40"></a>

If this brought your Mbox back to life, you can [buy me a coffee](https://buymeacoffee.com/itsmeataco).

New firmware for the Digidesign / Avid **Mbox 2 Mini** that turns it into a standard USB audio device, so it
runs on Windows 11's own built-in driver. No Avid driver, no blue screens, and Secure Boot and Memory
Integrity stay on. It comes with:

- **Mbox Hub**, a small tray app for Windows and Linux with meters, analysis, health monitoring and firmware updates
- **an ASIO driver** for Windows DAWs such as Ableton Live, with low, accurately reported latency

**Installing takes about a minute over the Mbox's own USB cable.** Download the installer for Windows or Linux, open it
and click Install: no opening the Mbox, no soldering, no Raspberry Pi.

![Mbox Hub](docs/images/hub.png)

## Why

Avid's last Mbox 2 driver dates from 2010 and is no longer supported. On Windows 11 it:

- only loads with **Memory Integrity turned off**, weakening the security of the whole PC;
- causes **blue screens** (power and USB request errors in its kernel driver);
- **goes silent** now and then while Windows still shows the device as working, until you replug it.

The hardware itself is fine. It's built around TI's TUSB3200A USB audio chip, which loads its firmware from a
small memory chip on the board at power-up. Replace that firmware and the driver problem goes away.

## What you get

**Open firmware**
- A standard USB Audio Class device: Windows installs it by itself as "Speakers (Mbox 2 Mini)" and
  "Line (Mbox 2 Mini)". It also works with no setup on Linux (tested on Raspberry Pi OS) and on macOS
  ([reported on macOS 15 Sequoia](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/issues/5)). The installer
  and Mbox Hub are for Windows and Linux; the ASIO driver is for Windows.
- Nothing to install in the kernel, so Secure Boot, driver signature enforcement and Memory Integrity all
  stay on.
- 24-bit playback and 16-bit recording at 44.1 or 48 kHz, with the clock locked to USB.
- Glitch-tested on Windows playing and recording at the same time: zero dropouts.
- Input 1 is left and input 2 is right, and Windows' AI noise suppression stays off (it would otherwise mix
  both inputs into one).

**ASIO driver** (Windows)
- Lets DAWs that want ASIO (Ableton Live, Cubase, FL Studio, Reaper and others) use the Mbox directly.
- Offers all four channels as 32-bit samples, because some DAWs (Reaper) refuse a driver whose inputs and
  outputs differ. The audio itself stays 16-bit in and 24-bit out.
- Runs entirely in user mode on top of Windows' own driver: no kernel code and no test signing.
- 13.5 ms measured round trip at a 144 sample buffer (48 kHz). That includes a fixed input safety margin
  of one buffer plus 1 ms, like a hardware interface's safety buffer. `InputMargin` = 0 (DWORD under
  `HKCU\Software\Mbox2Asio`) drops it for the lowest latency (9.8 ms), with less protection against glitches.
- Reports its latency to within a few samples of the measured round trip, so recordings line up without
  manual offset tweaking.
- Keeps that latency fixed for the whole session, also through glitches, so overdubs stay aligned in DAWs
  that only read it when they open the device, such as Ableton Live.

**Mbox Hub**
- Live input and output meters with peak hold and clip lights.
- Loudness (EBU R128 / LUFS, true peak, loudness range), spectrum and stereo phase analysis.
- Health at a glance: clock lock, dropouts and USB packet gaps, with a dropout log and tray notifications.
- **Reset converters** (firmware v0.27 and later, in the window and the tray menu): restarts the Mbox's DAC
  and ADC in about 40 ms, a first thing to try before replugging when the sound or the inputs go wrong.
- Checks GitHub for new releases and installs new firmware over USB. On Windows it also updates itself in one click.
- On Windows, installs, updates and removes the ASIO driver, and sets its buffer size.
- Starts in the tray when you log in, if you want it to. Uses about 0.5 % CPU there on Windows.

## Install

![The installer](docs/images/installer.png)

This is for the **Mbox 2 Mini** only: the small one, without MIDI and S/PDIF ports. The full-size Mbox 2 and the Mbox 2
Pro are different hardware, and the full-size one looks the same to the computer, so the installer asks you to confirm
which one you have. For the **full-size Mbox 2** on Windows, see [mgrant0/mbox2](https://github.com/mgrant0/mbox2), a
separate, experimental driver project that leaves the Mbox's firmware alone.

**Before you start:**

- The installer replaces Avid's firmware and **can't make a backup of it**: Avid's firmware doesn't let itself be read
  over USB. If you may want to go back one day, [make a backup with a Raspberry Pi](#wired-install) first.
- Plug the Mbox straight into the computer, not through a USB hub, and don't unplug it while the firmware is being
  written (about 20 seconds). If it loses power in that moment, it needs the [wired install](#wired-install).

### Windows

1. **If Avid's driver is installed**, uninstall "Avid Mbox 2 USB Drivers" in Settings > Apps and restart.
2. Plug in the Mbox, download **`Mbox2MiniSetup-Windows.exe`** from the
   [latest release](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/releases/latest) and open it. It isn't
   code-signed, so Windows may show "Windows protected your PC": click **More info > Run anyway**.
3. Tick the box to confirm that it's the Mini, click **Install** and say Yes to the administrator prompt. It installs the
   firmware, Mbox Hub and the ASIO driver.
4. Windows sets up the Mbox by itself as "Speakers (Mbox 2 Mini)" and "Line (Mbox 2 Mini)". It may start the two at
   different sample rates: set both to 48 kHz (Sound settings > the device > Format), because the Mbox has one clock
   for both.

**If you had Avid's driver**, its uninstaller leaves services, files and an ASIO entry behind that can keep Memory
Integrity off. Download `remove-avid-leftovers.ps1` from the same release and right-click it > Run with PowerShell to
remove them. Restart, then turn on Windows Security > Device security > Core isolation > **Memory integrity**.

### Linux

For 64-bit PCs (x86_64) with a distribution from about 2020 or later.

1. Plug in the Mbox, download **`Mbox2MiniSetup-Linux-x86_64.tar.gz`** from the
   [latest release](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/releases/latest) and unpack it.
2. Start `mbox2-mini-setup` in the unpacked folder: double-click it, or run `./mbox2-mini-setup` in a terminal.
3. Tick the box to confirm that it's the Mini, click **Install** and enter your password. It installs the firmware, Mbox
   Hub for your user, and a rule that lets the hub reach the Mbox over USB.

Mbox Hub is then in the applications menu. Its meters need PulseAudio, or PipeWire with its PulseAudio part, which
desktop distributions come with.

The Linux version is new. It was tested on Debian 11 against a simulated Mbox, not yet with a real one or on every
desktop, so please [open an issue](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/issues) if something is off.

### Mac

There's no installer for macOS. Run the one for Windows or Linux on another computer once; after that the Mbox plays and
records on a Mac without any software.

### If something goes wrong

- **The installer stops with an error:** leave the Mbox plugged in and click **Try again**. As long as it keeps its
  power, an unfinished install can still be completed. **Open log** shows the details.
- **"This Mbox has no working firmware":** it lost power while it was being written. The chip can't be written over USB
  any more, so use the wired install below.

It accepts any Avid firmware version we could find (1.30, 1.33, 1.38, 1.40 and 1.43, tested in a simulation; 1.40 also
on a real Mbox).

To uninstall Mbox Hub, use Settings > Apps on Windows. On Linux, right-click it in the applications menu, or run
`~/.local/share/mbox-hub/mbox-hub --uninstall`. The Mbox keeps the open firmware and works without the hub.

## Wired install

You only need this to repair an Mbox that shows up as TI's boot mode (USB ID 0451:3200), or to back up Avid's firmware
before replacing it. A Raspberry Pi reads and writes the firmware chip directly through two wires. It takes about 30
minutes, most of it soldering.

### What you need

- An Mbox 2 Mini
- A Raspberry Pi with a 40-pin header (tested on a Pi 4B), a microSD card and the Pi's own power supply
- Two thin wires about 20 cm long (30 AWG wire-wrap wire is ideal), ideally with a female jumper plug on the
  Pi end
- A soldering iron with a fine tip, and a little flux
- A small Phillips screwdriver
- A computer to log in to the Pi from

### 1. Set up the Pi

1. Put the microSD card in your PC and open [Raspberry Pi Imager](https://www.raspberrypi.com/software/).
2. Choose your Pi model, **Raspberry Pi OS Lite (64-bit)** (under Raspberry Pi OS (other)) and the card.
3. In the customisation steps, set a hostname (for example `mboxpi`), a username and password, your Wi-Fi,
   and turn on **SSH** with password login.
4. Write the card, put it in the Pi and leave the Pi off for now.

You don't need a screen or keyboard on the Pi: you'll run one command on it over SSH from your PC.

### 2. Open the Mbox

Unplug the Mbox. Take the screws out of the back panel and slide the board out of the case.

The firmware chip is **U24**, the small 8-pin chip right next to the big square TI chip:

![Where U24 is](docs/images/board-overview.jpg)

### 3. Solder two wires to U24

With the board turned as in the photos (back panel at the top), solder one wire to **SDA** and one to
**SCL**: the two bottom pins of U24's right-hand row.

![U24 pins](docs/images/u24-pins.jpg)

- Keep clear of the top pin of that row: it carries 3.3 V.
- The other row, next to the TI chip, is all ground, so a stray touch of solder there does no harm.
- The pins are 0.65 mm apart. Tin the wire first, touch it to the outer end of the pin's foot, and add almost
  no extra solder. Check for bridges with your phone camera zoomed in.
- Tape the wires to the board so a tug can't pull a pin.

**Easier to solder:** the same two signals are on two small resistors next to U24, which are bigger than its
pins ([tip and photo](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/issues/2) from penfold42).
Solder to the right end only, since the other end of each resistor is 3.3 V:

- **SDA:** R126, below U24, at the end closest to the "6" of its label.
- **SCL:** R127, above U24, at the end closest to U24.

### 4. Connect the Pi

With the Pi still off:

1. Connect the **SDA** wire to the Pi's **pin 3** and the **SCL** wire to **pin 5**. Nothing else goes on the
   header: no ground wire and never the Pi's 3.3 V or 5 V pins.
2. Plug the Mbox's own USB cable into one of the **Pi's USB ports**. That powers the Mbox and joins the two
   grounds.
3. Power the Pi on and give it a few minutes for its first boot.

![Raspberry Pi pins 3 and 5](docs/images/pi-header.svg)

### 5. Run the Pi's installer

From a terminal on your PC (Windows Terminal or PowerShell), log in to the Pi with the username and hostname
you chose:

```bash
ssh mbox@mboxpi.local
```

Then run this on the Pi:

```bash
curl -fsSL https://raw.githubusercontent.com/ItsMeATaco/mbox2-mini-open-firmware/main/pi/flash.sh | sudo bash
```

It takes about a minute and does everything for you:

1. Turns on the Pi's I2C bus and checks that the chip answers. If it doesn't, it tells you what to check.
2. **Backs up the chip** into your home folder on the Pi. It reads the whole chip twice, by majority vote,
   and only carries on if both copies match.
3. Downloads the latest firmware, writes it and verifies the whole chip. (Only want the backup? Restore it straight away
   with `--restore`, see [Going back to Avid's firmware](#going-back-to-avids-firmware).)
4. Asks you to unplug and replug the Mbox's USB cable, then confirms that it starts the new firmware.

At the end it prints an `scp` command to copy your backup to your PC. **Keep that file**: it's Avid's original
firmware, and your only way back to it.

Only want to test the wiring? Add `-s -- --scan` after `sudo bash`.

**No Raspberry Pi?** Any Linux computer with a 3.3 V I2C adapter can do it too.
[penfold42 used](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/issues/1) a CP2112 USB adapter on a
laptop. Wire SDA and SCL to the adapter, plug the Mbox into the same computer, and find the adapter's bus number
with `sudo i2cdetect -l`. Then, in a clone of this repository, with `mbox2-open.bin` from the
[latest release](https://github.com/ItsMeATaco/mbox2-mini-open-firmware/releases/latest) and that number in
place of `11`:

```bash
sudo python3 pi/eeprom_dump.py --bus 11 --out mbox2-backup.bin
sudo python3 pi/eeprom_write.py --bus 11 mbox2-open.bin
```

Keep `mbox2-backup.bin`, then unplug the Mbox and plug it back in.

### 6. Put it back together

Shut the Pi down with `sudo poweroff` and unplug everything. Remove the two wires (or cut them short and tape
them down), slide the board back into the case and screw the back panel on.

### 7. Set up the computer

Plug the Mbox into your computer and run the [installer for Windows or Linux](#install). It sees that the open firmware is
already there and installs the rest.

## Updates

Mbox Hub checks GitHub once a day for a new release. When there is one, a button appears at the top of its
window:

- **A new hub:** on Windows, click it and the hub downloads the new version, swaps it in and restarts itself. If the
  release brings a newer ASIO driver, the DAW (ASIO) card then shows **Update**. On Linux, the button opens the release
  page: download the new installer and run it over the old version.
- **New firmware:** it's ready on the Firmware card (cog > Firmware). Click **Install**: it goes in over USB
  in about 30 seconds. From firmware v0.27 on, the Mbox restarts into it ready to
  play. Installing anything older, **unplug and replug the Mbox afterwards**: before v0.27 a restart of the
  Mbox's chip left its converter with one channel silent or distorted until it lost power once.

**Coming from firmware v0.27 or older:** update the hub first, then the firmware. Firmware v0.28 moved to its own
USB ID ([1209:4D32](https://pid.codes/1209/4D32/)), which hubs before v1.0.3 don't recognize: they show the Mbox
as not connected until you update them, though it plays and records as usual. Windows also sees the new ID as a
new sound device ("Line (2- Mbox 2 Mini)" for the inputs), so choose your default devices and volume again, and
set both the speakers and the input to the same sample rate: Windows may start them at different ones.

The firmware update is written so that an interruption can't leave a half-written firmware that starts: the
chip only becomes bootable again after the whole image is written and checked.

On Windows, the tray icon's menu has **Check for updates now**, and **Check for updates daily** to turn the automatic check
off. The check is one request to GitHub's API for the latest release; the hub sends nothing else.

## Using it with a DAW

### Windows

In your DAW's audio settings, pick the **ASIO** driver type and **Mbox 2 Mini (open firmware)**. In Ableton
Live:

- Sample rate 48000 with a buffer of 144 or 192 samples, or 44100 with 441. If the sound crackles, try 288 or
  more: the DAW has to finish its work within one buffer, which at 192 samples is 4 ms.
- Driver Error Compensation **0.00 ms**: the driver reports its true latency.
- Set recording tracks' Monitor to **Off** and listen through the Mbox's **Mix** knob for zero-latency
  monitoring.

While a DAW uses the ASIO driver it has the Mbox to itself, so other programs can't play through it. Close
Mbox Hub's window to the tray first: its input meters hold the inputs open.

To remove the driver, click **Remove** on Mbox Hub's DAW (ASIO) card.

### Linux

Linux needs no ASIO driver: DAWs such as Reaper, Ardour and Bitwig use the Mbox through the system's own low-latency
audio.

- **Audio system:** choose JACK or PipeWire if your DAW offers it, so other programs can keep playing. ALSA talks to the
  Mbox directly, but usually takes it over completely; close Mbox Hub's window first then, because its meters hold the
  Mbox open.
- **Device:** Mbox 2 Mini.
- **Sample rate:** the same for input and output, for example 48000, because the Mbox has one clock for both.
- **Buffer:** start at 128 or 256 samples, and go lower if it stays free of crackles.
- Turn software monitoring off and listen through the Mbox's **Mix** knob for zero-latency monitoring.

The latency figures above are for the ASIO driver on Windows; it hasn't been measured on Linux.

## Going back to Avid's firmware

This needs a backup that was made with the [wired install](#wired-install) before Avid's firmware was replaced. It's a
complete copy of the original chip. Either:

- in Mbox Hub, click the cog, then **Choose image...** under Firmware, pick your backup and click
  **Install**, or
- wire the Pi up again and run the installer with `--restore`:

  ```bash
  curl -fsSL https://raw.githubusercontent.com/ItsMeATaco/mbox2-mini-open-firmware/main/pi/flash.sh | sudo bash -s -- --restore mbox2-backup-XXXXXXXX-XXXXXX.bin
  ```

Then reinstall Avid's driver, which needs Memory Integrity turned off.

## Good to know

- **Recording is 16-bit.** The TUSB3200A garbles 3- and 4-byte capture samples, so the firmware records the
  top 16 bits of the converter's output. Playback is full 24-bit.
- **One clock for both directions.** Set the speakers and microphone to the same sample rate in Windows'
  sound settings; Mbox Hub warns you if they differ.
- **On Linux with PulseAudio** (used by older distributions such as Ubuntu 22.04), a program that records at one rate
  while another plays at the other can fail to start, because of that one clock. PipeWire runs both at one rate.
- **If the Mbox ever won't start** (for example after an install that lost power), it shows up on USB as TI's boot
  mode (USB ID 0451:3200) instead of the Mbox. The [wired install](#wired-install) repairs it.

## Building from source

**Windows installer, Mbox Hub and ASIO driver:** Visual Studio 2022 (C++ workload) and CMake.

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DMBOX2_FIRMWARE=path/to/mbox2-open.bin
cmake --build build --config Release
```

The installer contains the firmware image; without `MBOX2_FIRMWARE` pointing to one, only the hub and driver are built.

**Linux installer and Mbox Hub:** `tools/release/package-linux.sh path/to/mbox2-open.bin` builds the package. The script
lists what it needs. Build on an old distribution (the releases use Debian 11) if others should run it.

**Firmware:** [SDCC](https://sdcc.sourceforge.net/) 4.5.0 and Python. On Windows,
`tools\firmware\build.ps1` builds `build\firmware\mbox2-open.bin`, and `-Install` also installs it over USB.
On Linux, `firmware/build.sh` does the same build.

**A release:** `tools\release\package.ps1` builds everything for Windows, adds the Linux package from `dist\` and puts
the release files in `dist\v<version>\`. The
version comes from `project(... VERSION ...)` in `CMakeLists.txt`. A fork that publishes its own releases sets
`-DMBOX2_REPOSITORY=owner/name`, so its hub updates from them.

| Folder | What's in it |
|---|---|
| `firmware/` | The firmware: C for the TUSB3200A's 8052 core, written from TI's documentation |
| `src/hub/` | Mbox Hub |
| `src/installer/` | The installer: Avid's USB update protocol, the shared window, and the Windows and Linux parts |
| `src/ui/` | Drawing and windows for both (Direct2D on Windows; SDL and NanoVG on Linux) |
| `src/linux/` | The Linux build, one program for installer and hub |
| `src/asio/` | The ASIO driver (a user-mode COM DLL on WASAPI exclusive mode) and its test host |
| `pi/` | The wired install with a Raspberry Pi, and its I2C tools |
| `tools/` | Firmware build and USB install scripts, ASIO install scripts, Avid driver cleanup, release packaging |
| `third_party/asiosdk/` | The three ASIO interface headers from Steinberg's ASIO SDK |

## License

[GPL-3.0](LICENSE). The ASIO interface headers come from Steinberg's ASIO SDK under its GPLv3 option; ASIO is
a trademark of Steinberg Media Technologies GmbH. The Linux package contains SDL, NanoVG, libusb and the Inter and
JetBrains Mono fonts, with their licenses in `THIRD-PARTY.txt`. This project isn't affiliated with Avid or Digidesign. Mbox
is a trademark of Avid Technology. Opening your Mbox and rewriting its firmware is at your own risk.
