Mbox 2 Mini: open firmware and Mbox Hub for Linux

1. Unpack this folder and plug in the Mbox 2 Mini, straight into the computer.
2. Start mbox2-mini-setup: double-click it, or in a terminal in this folder:

       ./mbox2-mini-setup

3. Follow the window. It asks for your password once, to write the firmware and to allow Mbox Hub to use the Mbox.

Don't unplug the Mbox while the firmware is being written (about 15 seconds).
This is only for the Mbox 2 Mini, the small one without MIDI and S/PDIF ports.

Mbox Hub is installed for your user, in ~/.local/share/mbox-hub, and appears in the applications menu. Right-click it
there to uninstall it, or run ~/.local/share/mbox-hub/mbox-hub --uninstall. The Mbox keeps the open firmware and works
without the hub.
