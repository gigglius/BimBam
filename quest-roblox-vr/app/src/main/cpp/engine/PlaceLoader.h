#pragma once
#include <string>
#include "Instance.h"

namespace bb {

// Loads a Roblox XML place/model (.rbxlx / .rbxmx, or XML-format .rbxl) into the DataModel.
// Top-level services merge into existing services; other top-level items go into Workspace.
bool loadPlaceXml(DataModel& dm, const std::string& xml, std::string& error, bool disableScripts = true);

}  // namespace bb
