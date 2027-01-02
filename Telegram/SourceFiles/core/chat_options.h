#pragma once

#include "rpl/producer.h"

class QJsonObject;

namespace EnhancedSettings {

enum class ChatOption {
	LocalPins,
	Reading,
	Online,
	Exact,
	Forwards,
	ProfileDc,
	Count,
};

[[nodiscard]] bool Enabled(ChatOption option);
[[nodiscard]] rpl::producer<bool> ChatOptionValue(ChatOption option);
[[nodiscard]] rpl::producer<> CounterChanges();
void SetChatOption(ChatOption option, bool enabled);
void ExportChatOptions(QJsonObject &settings, bool defaults);
void ReloadChatOptions();

} // namespace EnhancedSettings
