// Fills the window's model (hub/ui.h) from what the hub knows about the Mbox: the header, meters, tiles, the Firmware
// card, the dropout log and the analysis captions. What only one system has (updates, the ASIO card, autostart) is
// filled in by its app.
#pragma once

#include <ctime>
#include <string>

#include "hub/device_link.h"
#include "hub/eeprom.h"
#include "hub/ui.h"

struct ModelInput {
  const DeviceLink::Status& status;
  std::time_t started;  // when the hub did
  const FirmwareImage& image;
  const std::wstring& image_path;    // empty: none chosen
  const std::string& image_problem;  // empty: usable
  std::wstring log_name;             // the dropout log's file name
  bool inputs_live = false, outputs_found = false;
  std::wstring inputs_note = {}, output_note = {};  // why they're off, or empty
};

int FirmwareNumber(uint16_t bcd);  // 0x0028 is 28, as FirmwareImage::version counts
// model->view, source and smoothing are read, not written.
void FillModel(const ModelInput& input, UiModel* model);
// What to ask before installing `image` over the firmware `installed` (bcdDevice).
std::wstring InstallQuestion(const FirmwareImage& image, const std::wstring& path, uint16_t installed);
