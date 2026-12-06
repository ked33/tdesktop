/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Logs {

[[nodiscard]] bool MediaNavigationEnabled();
void WriteMediaNavigation(const QString &event, bool capture = false);
void ResetMediaNavigation();

} // namespace Logs

#define MEDIA_NAVIGATION_LOG(message) do { \
	if (::Logs::MediaNavigationEnabled()) { \
		::Logs::WriteMediaNavigation(QString message); \
	} \
} while (false)

#define MEDIA_NAVIGATION_CAPTURE(message) do { \
	if (::Logs::MediaNavigationEnabled()) { \
		::Logs::WriteMediaNavigation(QString message, true); \
	} \
} while (false)
