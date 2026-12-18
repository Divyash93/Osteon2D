// Root motion settings in the project file (the "rootMotion" key of the editor state).
#pragma once
#include "Document.h"
#include "json.hpp"

namespace osteon {

nlohmann::json rootMotionToJson(const std::map<std::string, Document::RootMotionSetting>& settings);
std::map<std::string, Document::RootMotionSetting> rootMotionFromJson(const nlohmann::json& j);

} // namespace osteon
