#include "media/streaming/media_streaming_boost.h"

#include "logs.h"
#include "mtproto/core_types.h"
#include "settings.h"

#include <QtCore/QJsonArray>
#include <QtCore/QStringList>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

#include <algorithm>

namespace Media::Streaming {
namespace {

constexpr auto kProfilesKey = "net_download_speed_boost_profiles";
constexpr auto kHighBitrateBytesPerSecond = 1024 * 1024;
constexpr auto kPlaybackRateMaximum = 64 * 1024 * 1024;
constexpr auto kSmartBufferMinimumMs = int64(6000);
constexpr auto kSmartBufferMaximumMs = int64(12000);
constexpr auto kSmartBufferBitrateStart = 512 * 1024;
constexpr auto kSmartBufferBitrateFull = 2 * 1024 * 1024;
constexpr auto kSmartBufferBitrateExtraMs = int64(2000);
constexpr auto kSmartBufferThroughputRiskStart = 650;
constexpr auto kSmartBufferThroughputRiskFull = 1100;
constexpr auto kSmartBufferThroughputExtraMs = int64(4000);
constexpr auto kSmartBufferNetworkExtraMaximumMs = int64(3000);
constexpr auto kSmartSeekUrgentTargetMs = int64(2000);
constexpr auto kSmartSeekHighBitrateBootstrapWaitMs = int64(4000);

[[nodiscard]] int ReadInt(
		const QJsonObject &object,
		const char *key,
		int fallback,
		int minimum,
		int maximum) {
	const auto value = object.value(QString::fromLatin1(key));
	return value.isDouble()
		? std::clamp(value.toInt(), minimum, maximum)
		: fallback;
}

[[nodiscard]] bool ReadBool(
		const QJsonObject &object,
		const char *key,
		bool fallback) {
	const auto value = object.value(QString::fromLatin1(key));
	return value.isBool() ? value.toBool() : fallback;
}

void WriteProfile(QJsonObject &object, const BoostProfile &profile) {
	object.insert("requestsLimit", profile.requestsLimit);
	object.insert("preloadPartsAhead", profile.preloadPartsAhead);
	object.insert("tailPrefetchParts", profile.tailPrefetchParts);
	object.insert("seekCancelEnabled", profile.seekCancelEnabled);
	object.insert("seekCancelJumpParts", profile.seekCancelJumpParts);
	object.insert("seekCancelGuardParts", profile.seekCancelGuardParts);
	object.insert("loadInAdvanceMs", profile.loadInAdvanceMs);
	object.insert("waitingBufferMs", profile.waitingBufferMs);
	object.insert("startWaitedParts", profile.startWaitedParts);
	object.insert("maxWaitedParts", profile.maxWaitedParts);
	object.insert("startSessions", profile.startSessions);
	object.insert("maxSessions", profile.maxSessions);
	object.insert("mpvTailPrefetchParts", profile.mpvTailPrefetchParts);
	object.insert("mpvCacheMaxMb", profile.mpvCacheMaxMb);
	object.insert("mpvCacheBackMb", profile.mpvCacheBackMb);
	object.insert("nonPremiumPreloadLimit", profile.nonPremiumPreloadLimit);
	object.insert("smartMinimumPreload", profile.smartMinimumPreload);
	object.insert("smartMinimumRequests", profile.smartMinimumRequests);
	object.insert("smartMaximumPreload", profile.smartMaximumPreload);
	object.insert("smartInitialRequestLimit", profile.smartInitialRequestLimit);
	object.insert("smartMinimumRequestLimit", profile.smartMinimumRequestLimit);
	object.insert("smartMaximumRequestLimit", profile.smartMaximumRequestLimit);
	object.insert("smartDownloadMaxKiBps", profile.smartDownloadMaxKiBps);
	object.insert("smartDownloadBurstParts", profile.smartDownloadBurstParts);
	object.insert("smartDownloadTargetPercent", profile.smartDownloadTargetPercent);
	object.insert("smartAdaptivePacing", profile.smartAdaptivePacing);
	object.insert("smartManualPacing", profile.smartManualPacing);
	object.insert("smartGradualRecovery", profile.smartGradualRecovery);
	object.insert(
		"smartCapacityMinimumRequestLimit",
		profile.smartCapacityMinimumRequestLimit);
}

} // namespace

const BoostProfiles &DefaultBoostProfiles() {
	static const auto result = [] {
		return BoostProfiles{
			BoostProfile{
				.requestsLimit = 8,
				.preloadPartsAhead = 8,
				.tailPrefetchParts = 0,
				.seekCancelEnabled = false,
				.seekCancelJumpParts = 32,
				.seekCancelGuardParts = 4,
				.loadInAdvanceMs = 32000,
				.waitingBufferMs = 3000,
				.startWaitedParts = 4,
				.maxWaitedParts = 16,
				.startSessions = 1,
				.maxSessions = 8,
				.mpvTailPrefetchParts = 0,
				.mpvCacheMaxMb = 0,
				.mpvCacheBackMb = 0,
				.nonPremiumPreloadLimit = 12,
				.smartMinimumPreload = 8,
				.smartMinimumRequests = 4,
				.smartMaximumPreload = 20,
				.smartInitialRequestLimit = 8,
				.smartMinimumRequestLimit = 2,
				.smartMaximumRequestLimit = 10,
				.smartCapacityMinimumRequestLimit = 4,
			},
			BoostProfile{
				.requestsLimit = 12,
				.preloadPartsAhead = 12,
				.tailPrefetchParts = 2,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 40000,
				.waitingBufferMs = 2600,
				.startWaitedParts = 8,
				.maxWaitedParts = 24,
				.startSessions = 2,
				.maxSessions = 8,
				.mpvTailPrefetchParts = 2,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
			},
			BoostProfile{
				.requestsLimit = 16,
				.preloadPartsAhead = 16,
				.tailPrefetchParts = 2,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 48000,
				.waitingBufferMs = 2300,
				.startWaitedParts = 10,
				.maxWaitedParts = 32,
				.startSessions = 2,
				.maxSessions = 10,
				.mpvTailPrefetchParts = 2,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
			},
			BoostProfile{
				.requestsLimit = 20,
				.preloadPartsAhead = 24,
				.tailPrefetchParts = 3,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 56000,
				.waitingBufferMs = 2100,
				.startWaitedParts = 12,
				.maxWaitedParts = 40,
				.startSessions = 3,
				.maxSessions = 12,
				.mpvTailPrefetchParts = 3,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
			},
			BoostProfile{
				.requestsLimit = 24,
				.preloadPartsAhead = 32,
				.tailPrefetchParts = 3,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 64000,
				.waitingBufferMs = 1900,
				.startWaitedParts = 14,
				.maxWaitedParts = 48,
				.startSessions = 4,
				.maxSessions = 14,
				.mpvTailPrefetchParts = 3,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
			},
			BoostProfile{
				.requestsLimit = 32,
				.preloadPartsAhead = 48,
				.tailPrefetchParts = 4,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 80000,
				.waitingBufferMs = 1700,
				.startWaitedParts = 16,
				.maxWaitedParts = 64,
				.startSessions = 5,
				.maxSessions = 16,
				.mpvTailPrefetchParts = 4,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
			},
			BoostProfile{
				.requestsLimit = 12,
				.preloadPartsAhead = 16,
				.tailPrefetchParts = 2,
				.seekCancelEnabled = true,
				.loadInAdvanceMs = 40000,
				.waitingBufferMs = 2600,
				.startWaitedParts = 8,
				.maxWaitedParts = 24,
				.startSessions = 2,
				.maxSessions = 8,
				.mpvTailPrefetchParts = 2,
				.mpvCacheMaxMb = 512,
				.mpvCacheBackMb = 128,
				.smartMinimumPreload = 8,
				.smartMinimumRequests = 4,
				.smartMaximumPreload = 20,
				.smartInitialRequestLimit = 8,
				.smartMinimumRequestLimit = 2,
				.smartMaximumRequestLimit = 10,
				.smartCapacityMinimumRequestLimit = 4,
			},
		};
	}();
	return result;
}

BoostProfiles LoadBoostProfiles() {
	auto result = DefaultBoostProfiles();
	const auto document = QJsonDocument::fromJson(
		GetEnhancedString(QString::fromLatin1(kProfilesKey)).toUtf8());
	if (!document.isArray()) {
		return result;
	}
	const auto array = document.array();
	const auto count = std::min(int(result.size()), int(array.size()));
	for (auto i = 0; i != count; ++i) {
		if (!array.at(i).isObject()) {
			continue;
		}
		const auto object = array.at(i).toObject();
		auto &profile = result[i];
		const auto &defaults = DefaultBoostProfiles()[i];
		profile.requestsLimit = ReadInt(
			object,
			"requestsLimit",
			defaults.requestsLimit,
			1,
			32);
		profile.preloadPartsAhead = ReadInt(
			object,
			"preloadPartsAhead",
			defaults.preloadPartsAhead,
			1,
			64);
		profile.tailPrefetchParts = ReadInt(
			object,
			"tailPrefetchParts",
			defaults.tailPrefetchParts,
			0,
			16);
		profile.seekCancelEnabled = ReadBool(object, "seekCancelEnabled", defaults.seekCancelEnabled);
		profile.seekCancelJumpParts = ReadInt(
			object,
			"seekCancelJumpParts",
			defaults.seekCancelJumpParts,
			1,
			256);
		profile.seekCancelGuardParts = ReadInt(
			object,
			"seekCancelGuardParts",
			defaults.seekCancelGuardParts,
			0,
			64);
		profile.loadInAdvanceMs = ReadInt(
			object,
			"loadInAdvanceMs",
			defaults.loadInAdvanceMs,
			0,
			300000);
		profile.waitingBufferMs = ReadInt(
			object,
			"waitingBufferMs",
			defaults.waitingBufferMs,
			0,
			30000);
		profile.startWaitedParts = ReadInt(
			object,
			"startWaitedParts",
			defaults.startWaitedParts,
			1,
			128);
		profile.maxWaitedParts = ReadInt(
			object,
			"maxWaitedParts",
			defaults.maxWaitedParts,
			1,
			256);
		profile.startSessions = ReadInt(
			object,
			"startSessions",
			defaults.startSessions,
			1,
			MTP::kMaxMediaDcCount);
		profile.maxSessions = ReadInt(
			object,
			"maxSessions",
			defaults.maxSessions,
			1,
			MTP::kMaxMediaDcCount);
		profile.mpvTailPrefetchParts = ReadInt(
			object,
			"mpvTailPrefetchParts",
			defaults.mpvTailPrefetchParts,
			0,
			16);
		profile.mpvCacheMaxMb = ReadInt(
			object,
			"mpvCacheMaxMb",
			defaults.mpvCacheMaxMb,
			0,
			4096);
		profile.mpvCacheBackMb = ReadInt(
			object,
			"mpvCacheBackMb",
			defaults.mpvCacheBackMb,
			0,
			1024);
		profile.nonPremiumPreloadLimit = ReadInt(
			object,
			"nonPremiumPreloadLimit",
			defaults.nonPremiumPreloadLimit,
			1,
			128);
		profile.smartMinimumPreload = ReadInt(
			object,
			"smartMinimumPreload",
			defaults.smartMinimumPreload,
			1,
			64);
		profile.smartMinimumRequests = ReadInt(
			object,
			"smartMinimumRequests",
			defaults.smartMinimumRequests,
			1,
			32);
		profile.smartMaximumPreload = ReadInt(
			object,
			"smartMaximumPreload",
			defaults.smartMaximumPreload,
			1,
			64);
		profile.smartInitialRequestLimit = ReadInt(
			object,
			"smartInitialRequestLimit",
			defaults.smartInitialRequestLimit,
			1,
			32);
		profile.smartMinimumRequestLimit = ReadInt(
			object,
			"smartMinimumRequestLimit",
			defaults.smartMinimumRequestLimit,
			1,
			32);
		profile.smartMaximumRequestLimit = ReadInt(
			object,
			"smartMaximumRequestLimit",
			defaults.smartMaximumRequestLimit,
			1,
			32);
		profile.smartCapacityMinimumRequestLimit = ReadInt(
			object,
			"smartCapacityMinimumRequestLimit",
			defaults.smartCapacityMinimumRequestLimit,
			1,
			32);
		profile.smartDownloadMaxKiBps = ReadInt(
			object,
			"smartDownloadMaxKiBps",
			defaults.smartDownloadMaxKiBps,
			0,
			65536);
		profile.smartDownloadBurstParts = ReadInt(
			object,
			"smartDownloadBurstParts",
			defaults.smartDownloadBurstParts,
			0,
			50000);
		profile.smartDownloadTargetPercent = ReadInt(
			object,
			"smartDownloadTargetPercent",
			defaults.smartDownloadTargetPercent,
			100,
			1000);
		profile.smartManualPacing = ReadBool(
			object,
			"smartManualPacing",
			defaults.smartManualPacing);
		profile.smartAdaptivePacing = ReadBool(
			object,
			"smartAdaptivePacing",
			defaults.smartAdaptivePacing);
		profile.smartGradualRecovery = ReadBool(
			object,
			"smartGradualRecovery",
			defaults.smartGradualRecovery);
		profile.maxWaitedParts = std::max(profile.maxWaitedParts, profile.startWaitedParts);
		profile.maxSessions = std::max(profile.maxSessions, profile.startSessions);
		profile.mpvCacheBackMb = std::min(
			profile.mpvCacheBackMb,
			profile.mpvCacheMaxMb);
		profile.smartMaximumPreload = std::max(
			profile.smartMaximumPreload,
			profile.smartMinimumPreload);
		profile.smartMaximumRequestLimit = std::max(
			profile.smartMaximumRequestLimit,
			profile.smartMinimumRequestLimit);
		profile.smartInitialRequestLimit = std::clamp(
			profile.smartInitialRequestLimit,
			profile.smartMinimumRequestLimit,
			profile.smartMaximumRequestLimit);
		profile.smartCapacityMinimumRequestLimit = std::clamp(
			profile.smartCapacityMinimumRequestLimit,
			profile.smartMinimumRequestLimit,
			profile.smartMaximumRequestLimit);
	}
	return result;
}

QString SerializeBoostProfiles(const BoostProfiles &profiles) {
	auto array = QJsonArray();
	for (const auto &profile : profiles) {
		auto object = QJsonObject();
		WriteProfile(object, profile);
		array.append(object);
	}
	return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

const BoostProfile &BoostProfileFor(int level) {
	static const auto profiles = LoadBoostProfiles();
	return profiles[std::clamp(level, 0, int(profiles.size() - 1))];
}

FileDownloadMode FileDownloadSetting() {
	const auto mode = GetEnhancedInt(u"net_file_download_boost"_q);
	return (mode >= 0 && mode <= int(FileDownloadMode::Extreme))
		? FileDownloadMode(mode)
		: FileDownloadMode::FollowPlayback;
}

const DownloadProfile &DownloadProfileFor(bool file) {
	static const auto playback = [] {
		const auto &p = BoostProfileFor(GetEnhancedInt(u"net_download_speed_boost"_q));
		return DownloadProfile{
			.startSessions = p.startSessions,
			.maxSessions = p.maxSessions,
			.startWaitedParts = p.startWaitedParts,
			.maxWaitedParts = p.maxWaitedParts,
			.requestsLimit = p.requestsLimit,
		};
	}();
	static const auto downloads = [] {
		switch (FileDownloadSetting()) {
		case FileDownloadMode::Standard: return DownloadProfile{ 1, 8, 4, 16, 4 };
		case FileDownloadMode::Balanced: return DownloadProfile{ 2, 8, 8, 16, 16 };
		case FileDownloadMode::Fast: return DownloadProfile{ 4, 12, 16, 16, 32 };
		case FileDownloadMode::Extreme: return DownloadProfile{ 5, 16, 16, 64, 32 };
		case FileDownloadMode::FollowPlayback: return playback;
		}
		Unexpected("Bad file download mode.");
	}();
	return file ? downloads : playback;
}

void LogOnlinePlaybackProfile() {
	if (!GetEnhancedBool("online_playback_debug_logs")) {
		return;
	}
	const auto profiles = LoadBoostProfiles();
	const auto level = std::clamp(
		GetEnhancedInt("net_download_speed_boost"),
		0,
		int(profiles.size()) - 1);
	const auto &profile = profiles[level];
	constexpr auto kLevelNames = std::array<const char*, 7>{
		"disabled",
		"slight",
		"medium",
		"big",
		"aggressive",
		"extreme",
		"smart",
	};
	static_assert(kLevelNames.size() == 7);
	const auto name = (level < int(kLevelNames.size()))
		? QString::fromLatin1(kLevelNames[level])
		: QString::number(level);
	const auto flag = [](bool value) {
		return value ? u"true"_q : u"false"_q;
	};
	const auto fields = QStringList{
		u"requestsLimit=%1"_q.arg(profile.requestsLimit),
		u"preloadPartsAhead=%1"_q.arg(profile.preloadPartsAhead),
		u"tailPrefetchParts=%1"_q.arg(profile.tailPrefetchParts),
		u"seekCancelEnabled=%1"_q.arg(flag(profile.seekCancelEnabled)),
		u"seekCancelJumpParts=%1"_q.arg(profile.seekCancelJumpParts),
		u"seekCancelGuardParts=%1"_q.arg(profile.seekCancelGuardParts),
		u"loadInAdvanceMs=%1"_q.arg(profile.loadInAdvanceMs),
		u"waitingBufferMs=%1"_q.arg(profile.waitingBufferMs),
		u"startWaitedParts=%1"_q.arg(profile.startWaitedParts),
		u"maxWaitedParts=%1"_q.arg(profile.maxWaitedParts),
		u"startSessions=%1"_q.arg(profile.startSessions),
		u"maxSessions=%1"_q.arg(profile.maxSessions),
		u"mpvTailPrefetchParts=%1"_q.arg(profile.mpvTailPrefetchParts),
		u"mpvCacheMaxMb=%1"_q.arg(profile.mpvCacheMaxMb),
		u"mpvCacheBackMb=%1"_q.arg(profile.mpvCacheBackMb),
		u"nonPremiumPreloadLimit=%1"_q.arg(profile.nonPremiumPreloadLimit),
		u"smartMinimumPreload=%1"_q.arg(profile.smartMinimumPreload),
		u"smartMinimumRequests=%1"_q.arg(profile.smartMinimumRequests),
		u"smartMaximumPreload=%1"_q.arg(profile.smartMaximumPreload),
		u"smartInitialRequestLimit=%1"_q.arg(
			profile.smartInitialRequestLimit),
		u"smartMinimumRequestLimit=%1"_q.arg(
			profile.smartMinimumRequestLimit),
		u"smartMaximumRequestLimit=%1"_q.arg(
			profile.smartMaximumRequestLimit),
		u"smartCapacityMinimumRequestLimit=%1"_q.arg(
			profile.smartCapacityMinimumRequestLimit),
		u"smartDownloadMaxKiBps=%1"_q.arg(profile.smartDownloadMaxKiBps),
		u"smartDownloadBurstParts=%1"_q.arg(profile.smartDownloadBurstParts),
		u"smartAdaptivePacing=%1"_q.arg(profile.smartAdaptivePacing),
		u"smartManualPacing=%1"_q.arg(profile.smartManualPacing),
		u"smartGradualRecovery=%1"_q.arg(profile.smartGradualRecovery),
		u"smartDownloadTargetPercent=%1"_q.arg(profile.smartDownloadTargetPercent),
	};
	LOG(("Online playback profile: level=%1 (%2); %3").arg(
		level).arg(
		name).arg(
		fields.join(u", "_q)));
}

int AveragePlaybackBytesPerSecond(int64 size, int64 duration) {
	if (size <= 0 || duration <= 1) {
		return 0;
	}
	return int(std::clamp(
		double(size) * 1000. / double(duration),
		0.,
		double(kPlaybackRateMaximum)));
}

bool IsHighBitratePlaybackRate(int bytesPerSecond) {
	return bytesPerSecond >= kHighBitrateBytesPerSecond;
}

bool IsHighBitrateVideo(int64 size, int64 duration) {
	return IsHighBitratePlaybackRate(
		AveragePlaybackBytesPerSecond(size, duration));
}

int64 SmartAdaptiveBufferMs(
		int playbackBytesPerSecond,
		int throughputBytesPerSecond,
		int latencyMs,
		int jitterMs) {
	auto result = kSmartBufferMinimumMs;
	if (playbackBytesPerSecond > kSmartBufferBitrateStart) {
		const auto range = kSmartBufferBitrateFull
			- kSmartBufferBitrateStart;
		const auto above = std::clamp(
			playbackBytesPerSecond - kSmartBufferBitrateStart,
			0,
			range);
		result += (int64(above) * kSmartBufferBitrateExtraMs) / range;
	}
	if (throughputBytesPerSecond > 0) {
		const auto risk = int(std::clamp<int64>(
			int64(playbackBytesPerSecond) * 1000
				/ throughputBytesPerSecond,
			0,
			2000));
		const auto range = kSmartBufferThroughputRiskFull
			- kSmartBufferThroughputRiskStart;
		const auto above = std::clamp(
			risk - kSmartBufferThroughputRiskStart,
			0,
			range);
		result += (int64(above) * kSmartBufferThroughputExtraMs) / range;
	} else {
		result += int64(1000);
	}
	const auto networkExtra = std::clamp<int64>(
		int64(std::max(latencyMs, 0))
			+ 3 * int64(std::max(jitterMs, 0)),
		0,
		kSmartBufferNetworkExtraMaximumMs);
	result += networkExtra;
	return std::clamp(result, kSmartBufferMinimumMs, kSmartBufferMaximumMs);
}

int SmartPreloadPartsForBufferMs(
		int playbackBytesPerSecond,
		int64 bufferMs,
		int partSize,
		int minimumParts,
		int maximumParts) {
	if (playbackBytesPerSecond <= 0
		|| bufferMs <= 0
		|| partSize <= 0
		|| maximumParts <= 0) {
		return std::max(0, minimumParts);
	}
	const auto bytes = (int64(playbackBytesPerSecond) * bufferMs + 999)
		/ 1000;
	const auto parts = int((bytes + partSize - 1) / partSize);
	return std::clamp(
		parts,
		std::max(0, minimumParts),
		maximumParts);
}

bool SmartSeekUrgentWindowReady(
		int urgentHits,
		int urgentParts,
		int64 readOffset,
		int64 urgentWindowTill) {
	if (urgentParts <= 0) {
		return true;
	}
	if (urgentHits >= urgentParts) {
		return true;
	}
	return (readOffset >= 0)
		&& (urgentWindowTill > 0)
		&& (readOffset >= urgentWindowTill);
}

int64 SmartSeekBootstrapWaitMs(
		int playbackBytesPerSecond,
		int64 backgroundBufferMs) {
	if (backgroundBufferMs <= 0) {
		return 0;
	}
	const auto bootstrap = IsHighBitratePlaybackRate(playbackBytesPerSecond)
		? kSmartSeekHighBitrateBootstrapWaitMs
		: kSmartSeekUrgentTargetMs;
	return std::min(backgroundBufferMs, bootstrap);
}

bool SmartIsUnderPlayback(
		int playbackBytesPerSecond,
		int throughputBytesPerSecond) {
	return (playbackBytesPerSecond > 0)
		&& (throughputBytesPerSecond > 0)
		&& (throughputBytesPerSecond < playbackBytesPerSecond);
}

int64 SmartKeepWindowTill(
		int64 readOffset,
		int64 existingTill,
		int preloadParts,
		int partSize,
		int64 fileSize) {
	if (readOffset < 0 || partSize <= 0 || fileSize <= 0) {
		return existingTill;
	}
	const auto parts = std::max(preloadParts, 0);
	const auto wantTill = readOffset + int64(parts) * int64(partSize);
	const auto clamped = std::min(fileSize, std::max(existingTill, wantTill));
	return clamped;
}

namespace {

[[nodiscard]] bool RangesOverlapOrNear(
		int64 a0,
		int64 a1,
		int64 b0,
		int64 b1,
		int64 nearGap) {
	if (a0 < 0 || a1 <= a0 || b0 < 0 || b1 <= b0) {
		return false;
	}
	return (a0 <= b1 + nearGap) && (b0 <= a1 + nearGap);
}

void ExpandRange(int64 &start, int64 &till, int64 add0, int64 add1) {
	if (start < 0 || till <= start) {
		start = add0;
		till = add1;
		return;
	}
	start = std::min(start, add0);
	till = std::max(till, add1);
}

} // namespace

bool SmartOffsetInDualKeep(int64 offset, const SmartDualKeep &keep) {
	if (offset < 0) {
		return false;
	}
	if (keep.start0 >= 0
		&& keep.till0 > keep.start0
		&& offset >= keep.start0
		&& offset < keep.till0) {
		return true;
	}
	if (keep.start1 >= 0
		&& keep.till1 > keep.start1
		&& offset >= keep.start1
		&& offset < keep.till1) {
		return true;
	}
	return false;
}

void SmartClearDualKeep(SmartDualKeep &keep) {
	keep = SmartDualKeep();
}

void SmartNoteDualKeepOffset(
		SmartDualKeep &keep,
		int64 offset,
		int64 guard,
		int64 span,
		int64 fileSize) {
	if (offset < 0 || fileSize <= 0 || guard < 0 || span < 0) {
		return;
	}
	const auto add0 = std::max<int64>(0, offset - guard);
	const auto add1 = std::min(fileSize, offset + std::max(span, int64(1)) + guard);
	if (add0 >= add1) {
		return;
	}
	constexpr auto kNearGap = int64(1024) * 1024;
	if (RangesOverlapOrNear(
			keep.start0,
			keep.till0,
			add0,
			add1,
			kNearGap)) {
		ExpandRange(keep.start0, keep.till0, add0, add1);
		keep.lastSlot = 0;
		return;
	}
	if (RangesOverlapOrNear(
			keep.start1,
			keep.till1,
			add0,
			add1,
			kNearGap)) {
		ExpandRange(keep.start1, keep.till1, add0, add1);
		keep.lastSlot = 1;
		return;
	}
	// Replace the slot not touched last (LRU-ish for two streams).
	if (keep.lastSlot == 0) {
		keep.start1 = add0;
		keep.till1 = add1;
		keep.lastSlot = 1;
	} else {
		keep.start0 = add0;
		keep.till0 = add1;
		keep.lastSlot = 0;
	}
}

QString SmartPolicySelfCheck() {
	const auto rate = AveragePlaybackBytesPerSecond(773795309, 636934);
	if (rate < 1'100'000 || rate > 1'300'000) {
		return QStringLiteral("playback-rate-range");
	}
	if (!IsHighBitratePlaybackRate(rate)) {
		return QStringLiteral("high-bitrate-flag");
	}
	const auto buffer = SmartAdaptiveBufferMs(rate, 900000, 500, 50);
	if (buffer < 6000 || buffer > 12000) {
		return QStringLiteral("adaptive-buffer-range");
	}
	const auto parts = SmartPreloadPartsForBufferMs(
		rate,
		buffer,
		128 * 1024,
		8,
		128);
	if (parts < 16 || parts > 128) {
		return QStringLiteral("preload-parts-range");
	}
	if (parts < 64) {
		return QStringLiteral("high-bitrate-depth");
	}
	if (SmartSeekUrgentWindowReady(0, 20, 0, 1000)) {
		return QStringLiteral("urgent-not-ready");
	}
	if (!SmartSeekUrgentWindowReady(20, 20, 0, 1000)) {
		return QStringLiteral("urgent-hits-ready");
	}
	if (!SmartSeekUrgentWindowReady(5, 20, 1000, 1000)) {
		return QStringLiteral("urgent-offset-ready");
	}
	if (SmartSeekBootstrapWaitMs(rate, buffer) != 4000) {
		return QStringLiteral("bootstrap-wait-high");
	}
	if (SmartSeekBootstrapWaitMs(400 * 1024, buffer) != 2000) {
		return QStringLiteral("bootstrap-wait-normal");
	}
	if (!SmartIsUnderPlayback(rate, rate / 2)) {
		return QStringLiteral("under-playback-true");
	}
	if (SmartIsUnderPlayback(rate, rate + 1)) {
		return QStringLiteral("under-playback-false");
	}
	if (SmartIsUnderPlayback(rate, 0)) {
		return QStringLiteral("under-playback-zero-thr");
	}
	const auto keep = SmartKeepWindowTill(1000, 2000, 10, 128 * 1024, 1 << 30);
	if (keep < 1000 + 10 * 128 * 1024) {
		return QStringLiteral("keep-window-expand");
	}
	SmartDualKeep dual;
	SmartNoteDualKeepOffset(dual, 100 * 1024 * 1024, 2 * 1024 * 1024, 128 * 1024, 1 << 30);
	SmartNoteDualKeepOffset(dual, 150 * 1024 * 1024, 2 * 1024 * 1024, 128 * 1024, 1 << 30);
	if (!SmartOffsetInDualKeep(100 * 1024 * 1024, dual)
		|| !SmartOffsetInDualKeep(150 * 1024 * 1024, dual)) {
		return QStringLiteral("dual-keep-two-streams");
	}
	if (SmartOffsetInDualKeep(125 * 1024 * 1024, dual)) {
		return QStringLiteral("dual-keep-gap-not-covered");
	}
	SmartClearDualKeep(dual);
	if (SmartOffsetInDualKeep(100 * 1024 * 1024, dual)) {
		return QStringLiteral("dual-keep-clear");
	}
	return QString();
}

} // namespace Media::Streaming
