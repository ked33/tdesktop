#pragma once

#include "base/flat_set.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "data/data_file_origin.h"
#include "storage/avatar_retry_policy.h"
#include "storage/download_diagnostics.h"
#include "storage/download_rate_limiter.h"
#include "storage/media_preview_limits.h"
#include "storage/storage_non_premium_delay.h"

#include <optional>
#include <utility>

class ApiWrap;

namespace MTP {
class Error;
struct RequestRetryInfo;
struct TransferLimitInfo;
} // namespace MTP

namespace Storage {

// Different part sizes are not supported for now :(
// Because we start downloading with some part size
// and then we get a CDN-redirect where we support only
// fixed part size download for hash checking.
constexpr auto kDownloadPartSize = 128 * 1024;

class DownloadMtprotoTask;

enum class DownloadKind {
	Other,
	Playback,
	File,
};

enum class AvatarLimitToast {
	Foreground,
	Notify,
	Silent,
};

struct ThumbnailRetryInfo {
	DownloadMtprotoTask *task = nullptr;
	crl::time retryAt = 0;
	int attempt = 0;
	int total = 0;
};

class DownloadManagerMtproto final : public base::has_weak_ptr {
public:
	using Task = DownloadMtprotoTask;

	explicit DownloadManagerMtproto(not_null<ApiWrap*> api);
	~DownloadManagerMtproto();

	[[nodiscard]] ApiWrap &api() const {
		return *_api;
	}

	[[nodiscard]] DownloadDiagnostics &diagnostics() {
		return _diagnostics;
	}
	void notifyThumbnailRetry(const ThumbnailRetryInfo &info);
	[[nodiscard]] rpl::producer<ThumbnailRetryInfo> thumbnailRetries() const {
		return _thumbnailRetries.events();
	}

	[[nodiscard]] AvatarLimitToast avatarLimitToast(mtpRequestId requestId);
	[[nodiscard]] rpl::producer<mtpRequestId> requestsFinished() const {
		return _requestsFinished.events();
	}

	void enqueue(not_null<Task*> task, int priority);
	void remove(not_null<Task*> task);
	void deferRequest(not_null<Task*> task);
	void forgetDeferredRequests(not_null<Task*> task);
	void removeStreamingDemand(not_null<Task*> task);

	void notifyTaskFinished() {
		_taskFinished.fire({});
	}
	[[nodiscard]] rpl::producer<> taskFinished() const {
		return _taskFinished.events();
	}

	int changeRequestedAmount(
		MTP::DcId dcId,
		int index,
		int delta,
		bool preview,
		DownloadKind kind);
	void requestSucceeded(
		MTP::DcId dcId,
		int index,
		int amountAtRequestStart,
		crl::time timeAtRequestStart,
		bool floodDelayed,
		DownloadKind kind);
	void checkSendNextAfterSuccess(MTP::DcId dcId);
	[[nodiscard]] bool sessionHasCapacity(
		MTP::DcId dcId,
		int index,
		DownloadKind kind) const;
	[[nodiscard]] std::optional<int> chooseAlternativeSessionIndex(
		MTP::DcId dcId,
		int currentIndex) const;

	void notifyNonPremiumDelay(
		MTP::DcId dcId,
		DocumentId id,
		NonPremiumDelayInfo info);
	[[nodiscard]] NonPremiumDelayState nonPremiumDelayState(
		MTP::DcId dcId) const {
		const auto i = _nonPremiumDelayStates.find(dcId);
		if (i != end(_nonPremiumDelayStates)) {
			return i->second;
		}
		return {};
	}
	[[nodiscard]] rpl::producer<std::pair<DocumentId, NonPremiumDelayInfo>>
	nonPremiumDelays() const {
		return _nonPremiumDelays.events();
	}
	[[nodiscard]] rpl::producer<std::pair<MTP::DcId, NonPremiumDelayInfo>>
	nonPremiumDelayUpdates() const {
		return _nonPremiumDelayUpdates.events();
	}
	void setSmartStreamingBufferPressure(
		not_null<Task*> task,
		bool pressure);
	void setSmartStreamingActive(not_null<Task*> task, bool active);
	void setSmartStreamingReadWaiting(not_null<Task*> task, bool waiting);
	void setSmartStreamingPlaybackRate(
		not_null<Task*> task,
		int bytesPerSecond);
	void notifySmartStreamingSeek(not_null<Task*> task);
	[[nodiscard]] int nonPremiumRequestLimit(MTP::DcId dcId) const;
	[[nodiscard]] rpl::producer<std::pair<MTP::DcId, int>>
	nonPremiumRequestLimitUpdates() const {
		return _nonPremiumRequestLimitUpdates.events();
	}

private:
	friend class DownloadMtprotoTask;

	class Queue final {
	public:
		void enqueue(not_null<Task*> task, int priority);
		void remove(not_null<Task*> task);
		void resetGeneration();
		[[nodiscard]] bool empty() const;
		template <typename Allowed>
		[[nodiscard]] Task *nextTask(
			bool respectPriority,
			Allowed allowed,
			Task *deferred = nullptr) const;
		[[nodiscard]] bool canRemoveSession(int index) const;
		void removeSession(int index);
		[[nodiscard]] QString diagnosticSnapshot(crl::time now) const;

	private:
		struct Enqueued {
			not_null<Task*> task;
			int priority = 0;
		};
		std::vector<Enqueued> _tasks;

	};
	struct SessionWindow {
		int requested = 0;
		int successes = 0; // Since last timeout in this dc in any session.
		int addedParts = 0;
	};
	struct DcSessionBalanceData {
		[[nodiscard]] int requested() const;
		[[nodiscard]] int window(bool file) const;
		[[nodiscard]] bool hasCapacity(bool file) const;

		SessionWindow profiles[2];
	};
	struct DcBalanceData {
		DcBalanceData();

		[[nodiscard]] int bestSession(bool file, int skip = -1) const;

		int playbackSessions = 0;
		int fileSessions = 0;
		std::vector<DcSessionBalanceData> sessions;
		MediaPreviewRequestLimiter previews;
		crl::time lastSessionRemove = 0;
		int sessionRemoveIndex = 0;
		int sessionRemoveTimes = 0;
		int timeouts = 0; // Since all sessions had successes >= required.
		int totalRequested = 0;
		int playbackRequested = 0;
		int fileRequested = 0;
	};
	struct RequestLimits {
		[[nodiscard]] bool allows(
			const DcBalanceData &dc,
			DownloadKind kind) const;

		int playback = -1;
		int other = -1;
		bool recovering = false;
	};
	struct SmartStreamingDemand {
		MTP::DcId dcId = 0;
		int playbackBytesPerSecond = 0;
		int pacingBytesPerSecond = 0;
		bool active = false;
		bool readWaiting = false;
		crl::time pressureSince = 0;
		crl::time seekUntil = 0;
		bool bufferPressure = false;
	};
	struct SmartDemandSummary {
		bool streaming = false;
		bool readyRequests = false;
		bool readWaiting = false;
		int playbackBytesPerSecond = 0;
		int pacingBytesPerSecond = 0;
		crl::time pressureSince = 0;
		crl::time seekUntil = 0;
		bool bufferPressure = false;
	};
	struct SmartRequestState {
		DownloadRateLimiter rateLimiter;
		crl::time pacedAt = 0;
		crl::time belowManualTargetSince = 0;
		crl::time rateLogAt = 0;
		int target = kNonPremiumInitialRequestLimit;
		crl::time created = 0;
		crl::time lastChange = 0;
		crl::time sampleLastUpdate = 0;
		crl::time sampleBusyDuration = 0;
		crl::time lastPressureAt = 0;
		int64 sampleBytes = 0;
		int64 sampleLatency = 0;
		int sampleRequests = 0;
		double throughputEma = 0.;
		double latencyEma = 0.;
		double lastThroughput = 0.;
		double lastLatency = 0.;
		int probePreviousTarget = 0;
		crl::time probeStarted = 0;
		double probeThroughput = 0.;
		double probeLatency = 0.;
		bool probeActive = false;
	};

	struct KillSessionsWhen {
		crl::time when = 0;
		bool retry = false;
	};

	[[nodiscard]] QString diagnosticSnapshot(int dcId) const;
	template <typename Allowed>
	[[nodiscard]] Task *nextDeferredTask(MTP::DcId dcId, Allowed allowed) const;
	void checkSendNext();
	void checkSendNext(MTP::DcId dcId, Queue &queue);
	bool trySendNextPart(MTP::DcId dcId, Queue &queue);

	void killSessionsSchedule(MTP::DcId dcId, bool retry = false);
	void killSessionsCancel(MTP::DcId dcId);
	void killSessions();
	[[nodiscard]] bool killSessions(MTP::DcId dcId, bool retry);

	void resetGeneration();
	void sessionTimedOut(MTP::DcId dcId, int index);
	void removeSession(MTP::DcId dcId);
	[[nodiscard]] RequestLimits requestLimits(
		MTP::DcId dcId,
		const NonPremiumDelayState &delay,
		crl::time now) const;
	void scheduleNonPremiumDelayCheck();
	void checkNonPremiumDelayState();
	[[nodiscard]] bool smartNonPremiumEnabled() const;
	[[nodiscard]] SmartRequestState &smartRequestState(
		MTP::DcId dcId,
		crl::time now);
	[[nodiscard]] SmartDemandSummary smartDemandSummary(
		MTP::DcId dcId) const;
	void trackSmartRequestActivity(MTP::DcId dcId, crl::time now);
	void recordSmartRequestSuccess(
		MTP::DcId dcId,
		crl::time duration,
		crl::time now);
	void evaluateSmartRequestLimit(MTP::DcId dcId, crl::time now);
	void updateSmartRequestLimit(
		MTP::DcId dcId,
		int target,
		NonPremiumRequestLimitReason reason,
		crl::time now);
	void applySmartServerLimit(MTP::DcId dcId, crl::time now);
	void scheduleDownloadCheck(crl::time delay);
	[[nodiscard]] crl::time downloadRateDelay(MTP::DcId dcId, crl::time now);

	const not_null<ApiWrap*> _api;
	DownloadDiagnostics _diagnostics;
	AvatarRetryPolicy _avatarRetries;
	base::flat_map<mtpRequestId, AvatarRetryKey> _avatarRequests;
	base::flat_map<AvatarRetryKey, Task*> _avatarLoads;
	rpl::event_stream<mtpRequestId> _requestsFinished;
	rpl::event_stream<ThumbnailRetryInfo> _thumbnailRetries;

	rpl::event_stream<> _taskFinished;
	rpl::event_stream<std::pair<DocumentId, NonPremiumDelayInfo>>
		_nonPremiumDelays;
	rpl::event_stream<std::pair<MTP::DcId, NonPremiumDelayInfo>>
		_nonPremiumDelayUpdates;
	rpl::event_stream<std::pair<MTP::DcId, int>>
		_nonPremiumRequestLimitUpdates;

	base::flat_map<MTP::DcId, DcBalanceData> _balanceData;
	base::flat_map<MTP::DcId, NonPremiumDelayState> _nonPremiumDelayStates;
	base::flat_map<not_null<const Task*>, SmartStreamingDemand>
		_smartStreamingDemands;
	base::flat_map<MTP::DcId, SmartRequestState> _smartRequestStates;
	base::Timer _nonPremiumDelayTimer;
	base::Timer _downloadRateTimer;
	base::Timer _resetGenerationTimer;

	base::flat_map<MTP::DcId, KillSessionsWhen> _killSessionsWhen;
	base::Timer _killSessionsTimer;

	base::flat_map<MTP::DcId, Queue> _queues;
	base::flat_map<MTP::DcId, base::flat_set<not_null<Task*>>> _deferredTasks;
	rpl::lifetime _lifetime;

};

class DownloadMtprotoTask : public base::has_weak_ptr {
public:
	struct Location {
		std::variant<
			StorageFileLocation,
			WebFileLocation,
			GeoPointLocation,
			AudioAlbumThumbLocation> data;
	};

	DownloadMtprotoTask(
		not_null<DownloadManagerMtproto*> owner,
		const StorageFileLocation &location,
		Data::FileOrigin origin);
	DownloadMtprotoTask(
		not_null<DownloadManagerMtproto*> owner,
		MTP::DcId dcId,
		const Location &location);
	virtual ~DownloadMtprotoTask();

	[[nodiscard]] std::shared_ptr<DownloadTrace> downloadTrace();
	[[nodiscard]] QString diagnosticSnapshot(crl::time now) const;
	[[nodiscard]] MTP::DcId dcId() const;
	[[nodiscard]] Data::FileOrigin fileOrigin() const;
	[[nodiscard]] uint64 objectId() const;
	[[nodiscard]] const Location &location() const;
	[[nodiscard]] bool isMediaPreview() const;
	[[nodiscard]] DownloadKind downloadKind() const;
	[[nodiscard]] virtual bool isFileDownload() const { return false; }

	[[nodiscard]] virtual bool readyToRequest() const = 0;
	[[nodiscard]] bool readyToLoadPart() const;
	[[nodiscard]] bool hasActiveRequests() const;
	[[nodiscard]] bool hasDelayedRequest(int sessionIndex) const;
	void loadPart(int sessionIndex);
	void removeSession(int sessionIndex);

	void refreshFileReferenceFrom(
		const Data::UpdatedFileReferences &updates,
		int requestId,
		const QByteArray &current);

protected:
	void markBackgroundAvatar();
	[[nodiscard]] bool startBackgroundAvatar();
	void finishBackgroundAvatar();
	[[nodiscard]] bool haveSentRequests() const;
	[[nodiscard]] bool haveSentRequestForOffset(int64 offset) const;
	void cancelAllRequests();
	void cancelRequestForOffset(int64 offset);
	[[nodiscard]] bool retryRequestForOffset(int64 offset, crl::time minimumAge);
	[[nodiscard]] bool replaceRequestForOffset(
		int64 previousOffset,
		int64 requiredOffset,
		crl::time minimumAge);

	void addToQueue(int priority = 0);
	void removeFromQueue();
	[[nodiscard]] NonPremiumDelayState nonPremiumDelayState() const {
		return _owner->nonPremiumDelayState(_dcId);
	}

	[[nodiscard]] ApiWrap &api() const {
		return _owner->api();
	}

private:
	struct RequestData {
		int64 offset = 0;
		mutable int sessionIndex = 0;
		int requestedInSession = 0;
		crl::time sent = 0;
		bool readRetrySuppressed = false;
		bool previewCounted = false;
		DownloadKind kind = DownloadKind::Other;
		crl::time referenceAt = 0;
		crl::time floodSince = 0;
		int floodRetries = 0;
		bool floodDelayed = false;

		inline bool operator<(const RequestData &other) const {
			return offset < other.offset;
		}
	};
	struct CdnFileHash {
		CdnFileHash(int limit, QByteArray hash) : limit(limit), hash(hash) {
		}
		int limit = 0;
		QByteArray hash;
	};
	enum class CheckCdnHashResult {
		NoHash,
		Invalid,
		Good,
	};
	enum class FinishRequestReason {
		Success,
		Redirect,
		Cancel,
	};

	// Called only if readyToRequest() == true.
	[[nodiscard]] virtual int64 takeNextRequestOffset() = 0;
	virtual bool feedPart(int64 offset, const QByteArray &bytes) = 0;
	virtual bool setWebFileSizeHook(int64 size);
	virtual void requeueOffset(int64 offset);
	virtual void cancelOnFail() = 0;
	virtual void cancelForRateLimit(crl::time retryAt);
	[[nodiscard]] virtual QString downloadSource() const = 0;

	void cancelRequest(mtpRequestId requestId);
	void failRequest(mtpRequestId requestId);
	void failFinishedRequest(const RequestData &requestData, bool hashes);
	[[nodiscard]] bool hasDataCapacity() const;
	void makeRequest(const RequestData &requestData);
	void normalPartLoaded(
		const MTPupload_File &result,
		mtpRequestId requestId);
	void webPartLoaded(
		const MTPupload_WebFile &result,
		mtpRequestId requestId);
	void cdnPartLoaded(
		const MTPupload_CdnFile &result,
		mtpRequestId requestId);
	void reuploadDone(
		const MTPVector<MTPFileHash> &result,
		mtpRequestId requestId);
	void requestMoreCdnFileHashes();
	void getCdnFileHashesDone(
		const MTPVector<MTPFileHash> &result,
		mtpRequestId requestId);

	bool partLoaded(int64 offset, const QByteArray &bytes);

	bool partFailed(const MTP::Error &error, mtpRequestId requestId);
	bool normalPartFailed(
		QByteArray fileReference,
		const MTP::Error &error,
		mtpRequestId requestId);
	bool cdnPartFailed(const MTP::Error &error, mtpRequestId requestId);

	[[nodiscard]] mtpRequestId sendRequest(const RequestData &requestData);
	void placeSentRequest(
		mtpRequestId requestId,
		const RequestData &requestData,
		bool content = true);
	[[nodiscard]] RequestData finishSentRequest(
		mtpRequestId requestId,
		FinishRequestReason reason);
	void switchToCDN(
		const RequestData &requestData,
		const MTPDupload_fileCdnRedirect &redirect);
	void addCdnHashes(const QVector<MTPFileHash> &hashes);
	void changeCDNParams(
		const RequestData &requestData,
		MTP::DcId dcId,
		const QByteArray &token,
		const QByteArray &encryptionKey,
		const QByteArray &encryptionIV,
		const QVector<MTPFileHash> &hashes);

	[[nodiscard]] CheckCdnHashResult checkCdnFileHash(
		int64 offset,
		bytes::const_span buffer);

	void updateDownloadTrace();
	void recordReceivedPart(int64 size);
	void subscribeToDelays();
	void handleRequestRetry(const MTP::RequestRetryInfo &info);
	void failFloodDelayedRequest(mtpRequestId id);
	void failBackgroundAvatar(crl::time retryAt);
	void releaseBackgroundAvatar();
	void failThumbnailAfterRetries(mtpRequestId requestId);
	void clearThumbnailRetry();
	void logAvatarFailure(const MTP::RequestRetryInfo &info);
	void logTransferLimitSource(const MTP::TransferLimitInfo &info) const;

	std::shared_ptr<DownloadTrace> _downloadTrace;
	const not_null<DownloadManagerMtproto*> _owner;
	const MTP::DcId _dcId = 0;
	int _thumbnailServerFailures = 0;
	bool _thumbnailFailureQueued = false;
	bool _avatarFailureLogged = false;
	bool _avatarFailureQueued = false;
	std::optional<AvatarRetryKey> _backgroundAvatarKey;
	base::Timer _avatarRetryTimer;

	// _location can be changed with an updated file_reference.
	Location _location;
	const Data::FileOrigin _origin;

	base::flat_set<mtpRequestId> _limitedRequests;
	base::flat_map<mtpRequestId, RequestData> _sentRequests;
	base::flat_map<int64, RequestData> _deferredRequests;
	base::flat_map<int64, mtpRequestId> _requestByOffset;
	base::flat_set<int64> _resendOffsets;

	MTP::DcId _cdnDcId = 0;
	QByteArray _cdnToken;
	QByteArray _cdnEncryptionKey;
	QByteArray _cdnEncryptionIV;
	base::flat_map<int64, CdnFileHash> _cdnFileHashes;
	base::flat_map<RequestData, QByteArray> _cdnUncheckedParts;
	mtpRequestId _cdnHashesRequestId = 0;

	rpl::lifetime _delaysLifetime;

};

} // namespace Storage
