#pragma once

[[nodiscard]] QString FormatUnreadCounter(
	int unreadCounter,
	bool hasMentionOrReaction,
	bool narrow = false);

[[nodiscard]] QString FormatUnreadCounterShort(int unreadCounter);