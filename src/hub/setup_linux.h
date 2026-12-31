// Mbox Hub as an installed program on Linux, for this user only: its folder, menu entry and autostart entry, and the
// udev rule (system-wide) that lets the desktop's user reach the Mbox's maintenance channel. The installer and the hub
// are the same program; the installed copy is called mbox-hub.
#pragma once

#include <string>

std::string DataFolder();    // ~/.local/share/mbox-hub: the program, the firmware image
std::string ConfigFolder();  // ~/.config/mbox-hub
std::string StateFolder();   // ~/.local/state/mbox-hub: the logs
bool MakeFolders(const std::string& path);
std::string ExePath();
std::string HubPath();  // the installed hub

// These return an empty string when they worked.
std::string InstallHubFiles();
std::string InstallUdevRule();  // as root
std::string RemoveUdevRule();   // as root
bool UdevRuleInstalled();
void RemoveHubFiles();

bool Autostart();
void SetAutostart(bool on, const std::string& program = ExePath());

// Starts a program without waiting for it. False if it isn't there.
bool Spawn(const char* const arguments[]);
bool HaveProgram(const char* name);
