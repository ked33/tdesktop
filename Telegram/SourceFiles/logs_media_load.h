/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.
For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/enhanced_settings.h"
#include "logs.h"

#define MEDIA_LOAD_DEBUG_LOG(message) do { \
	if (::EnhancedSettings::MediaLoadDebugLogsEnabled()) { \
		LOG(message); \
	} \
} while (false)
