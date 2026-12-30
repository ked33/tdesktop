#pragma once

#include "core/enhanced_settings.h"
#include "logs.h"

#define MEDIA_LOAD_DEBUG_LOG(message) do { \
	if (::EnhancedSettings::MediaLoadDebugLogsEnabled()) { \
		LOG(message); \
	} \
} while (false)
