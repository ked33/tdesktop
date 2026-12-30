#pragma once

#include "settings/settings_type.h"

namespace Core::DeepLinks {

struct PreviewHandlers {
	Fn<bool(::Settings::Type, const QString&)> showSettingsControl;
	Fn<void()> showVersion;
};

} // namespace Core::DeepLinks
