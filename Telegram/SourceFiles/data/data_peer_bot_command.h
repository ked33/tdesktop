#pragma once

namespace Data {

struct BotCommand final {
	QString command;
	QString description;
	bool ephemeral = false;

	friend inline bool operator==(
		const BotCommand &,
		const BotCommand &) = default;
};

[[nodiscard]] BotCommand BotCommandFromTL(const MTPBotCommand &result);

} // namespace Data
