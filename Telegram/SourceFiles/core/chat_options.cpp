#include "core/chat_options.h"
#include "rpl/event_stream.h"

#include "core/enhanced_settings.h"
#include "settings.h"

#include <QtCore/QJsonObject>
#include <array>

namespace EnhancedSettings {
namespace {

constexpr auto kCount = int(ChatOption::Count);
const auto Keys = std::array<QString, kCount>{
	u"local_extra_pins"_q,
	u"restore_reading_position"_q,
	u"sender_online_badge"_q,
	u"exact_message_counters"_q,
	u"show_forward_count"_q,
	u"show_profile_dc"_q,
};

struct State {
	bool enabled = false;
	rpl::event_stream<bool> changes;
};

bool ReadOption(const QString &key) {
	const auto value = gEnhancedOptions.value(key);
	return (value.typeId() == QMetaType::Bool) && value.toBool();
}

auto &Options() {
	static auto result = std::array<State, kCount>();
	return result;
}

rpl::event_stream<> &Counters() {
	static auto result = rpl::event_stream<>();
	return result;
}

} // namespace

bool Enabled(ChatOption option) {
	return Options()[int(option)].enabled;
}

rpl::producer<bool> ChatOptionValue(ChatOption option) {
	auto &state = Options()[int(option)];
	return rpl::single(state.enabled) | rpl::then(state.changes.events());
}

rpl::producer<> CounterChanges() {
	return Counters().events();
}

void SetChatOption(ChatOption option, bool enabled) {
	if (Enabled(option) != enabled) {
		SetEnhancedValue(Keys[int(option)], enabled);
		ReloadChatOptions();
		Write();
	}
}

void ExportChatOptions(QJsonObject &settings, bool defaults) {
	for (const auto &key : Keys) {
		settings.insert(key, !defaults && ReadOption(key));
	}
}

void ReloadChatOptions() {
	auto counters = false;
	for (auto i = 0; i != kCount; ++i) {
		const auto enabled = ReadOption(Keys[i]);
		auto &state = Options()[i];
		if (std::exchange(state.enabled, enabled) != enabled) {
			state.changes.fire_copy(enabled);
			if (i == int(ChatOption::Exact) || i == int(ChatOption::Forwards)) {
				counters = true;
			}
		}
	}
	if (counters) {
		Counters().fire({});
	}
}

} // namespace EnhancedSettings
