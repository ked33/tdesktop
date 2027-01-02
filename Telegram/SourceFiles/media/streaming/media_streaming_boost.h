#pragma once

#include "base/basic_types.h"

#include <array>

#include <QtCore/QString>

namespace Media::Streaming {

struct BoostProfile {
	int requestsLimit = 8;
	int preloadPartsAhead = 8;
	int tailPrefetchParts = 0;
	bool seekCancelEnabled = false;
	int seekCancelJumpParts = 32;
	int seekCancelGuardParts = 4;
	int loadInAdvanceMs = 32000;
	int waitingBufferMs = 3000;
	int startWaitedParts = 4;
	int maxWaitedParts = 16;
	int startSessions = 1;
	int maxSessions = 8;
	int mpvTailPrefetchParts = 0;
	int mpvCacheMaxMb = 0;
	int mpvCacheBackMb = 0;
	int nonPremiumPreloadLimit = 12;
	int smartMinimumPreload = 8;
	int smartMinimumRequests = 4;
	int smartMaximumPreload = 20;
	int smartInitialRequestLimit = 8;
	int smartMinimumRequestLimit = 2;
	int smartMaximumRequestLimit = 10;
	int smartCapacityMinimumRequestLimit = 4;
	int smartDownloadMaxKiBps = 0;
	int smartDownloadBurstParts = 2;
	int smartDownloadTargetPercent = 125;
	bool smartAdaptivePacing = false;
	bool smartManualPacing = false;
	bool smartGradualRecovery = true;

	[[nodiscard]] bool manualPacingEnabled() const {
		return smartDownloadBurstParts > 0
			&& smartManualPacing
			&& smartDownloadMaxKiBps > 0;
	}
	[[nodiscard]] bool adaptivePacingEnabled() const {
		return smartDownloadBurstParts > 0
			&& !manualPacingEnabled()
			&& smartAdaptivePacing;
	}
};

using BoostProfiles = std::array<BoostProfile, 7>;

enum class FileDownloadMode {
	FollowPlayback,
	Standard,
	Balanced,
	Fast,
	Extreme,
};

struct DownloadProfile {
	int startSessions = 0;
	int maxSessions = 0;
	int startWaitedParts = 0;
	int maxWaitedParts = 0;
	int requestsLimit = 0;
};

[[nodiscard]] FileDownloadMode FileDownloadSetting();
[[nodiscard]] const DownloadProfile &DownloadProfileFor(bool file);

[[nodiscard]] const BoostProfiles &DefaultBoostProfiles();
[[nodiscard]] BoostProfiles LoadBoostProfiles();
[[nodiscard]] QString SerializeBoostProfiles(const BoostProfiles &profiles);
[[nodiscard]] const BoostProfile &BoostProfileFor(int level);
void LogOnlinePlaybackProfile();
[[nodiscard]] int AveragePlaybackBytesPerSecond(
	int64 size,
	int64 duration);
[[nodiscard]] bool IsHighBitratePlaybackRate(int bytesPerSecond);
[[nodiscard]] bool IsHighBitrateVideo(int64 size, int64 duration);

// Pure Smart policy helpers (ms / part counts). Safe for unit tests and
// Reader; no session or settings dependency.
[[nodiscard]] int64 SmartAdaptiveBufferMs(
	int playbackBytesPerSecond,
	int throughputBytesPerSecond,
	int latencyMs,
	int jitterMs);
[[nodiscard]] int SmartPreloadPartsForBufferMs(
	int playbackBytesPerSecond,
	int64 bufferMs,
	int partSize,
	int minimumParts,
	int maximumParts);
[[nodiscard]] bool SmartSeekUrgentWindowReady(
	int urgentHits,
	int urgentParts,
	int64 readOffset,
	int64 urgentWindowTill);
[[nodiscard]] int64 SmartSeekBootstrapWaitMs(
	int playbackBytesPerSecond,
	int64 backgroundBufferMs);
// True when measured throughput cannot sustain playback (catch-up mode).
[[nodiscard]] bool SmartIsUnderPlayback(
	int playbackBytesPerSecond,
	int throughputBytesPerSecond);
// Expand a seek/cancel keep-window so steady preload is not cancelled.
[[nodiscard]] int64 SmartKeepWindowTill(
	int64 readOffset,
	int64 existingTill,
	int preloadParts,
	int partSize,
	int64 fileSize);
// Dual A/V read envelopes: two ranges so streams do not cancel each other.
struct SmartDualKeep {
	int64 start0 = -1;
	int64 till0 = -1;
	int64 start1 = -1;
	int64 till1 = -1;
	int lastSlot = 0;
};
[[nodiscard]] bool SmartOffsetInDualKeep(
	int64 offset,
	const SmartDualKeep &keep);
// Expand/replace a dual-keep slot with [offset-guard, offset+guard+span].
void SmartNoteDualKeepOffset(
	SmartDualKeep &keep,
	int64 offset,
	int64 guard,
	int64 span,
	int64 fileSize);
void SmartClearDualKeep(SmartDualKeep &keep);
[[nodiscard]] QString SmartPolicySelfCheck();

} // namespace Media::Streaming
