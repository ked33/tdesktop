/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "data/data_file_origin.h"
#include "media/streaming/media_streaming_loader.h"
#include "media/streaming/media_streaming_read_stall.h"
#include "mtproto/sender.h"
#include "storage/download_manager_mtproto.h"

#include <mutex>
#include <vector>

namespace Media {
namespace Streaming {

class LoaderMtproto : public Loader, public Storage::DownloadMtprotoTask {
public:
	LoaderMtproto(
		not_null<Storage::DownloadManagerMtproto*> owner,
		const StorageFileLocation &location,
		int64 size,
		Data::FileOrigin origin);
	~LoaderMtproto() override;

	[[nodiscard]] Storage::Cache::Key baseCacheKey() const override;
	[[nodiscard]] int64 size() const override;
	void setDiagnostics(std::shared_ptr<TransferDiagnostics> diagnostics) override;
	void setStreamingReadRange(int64 offset, int64 amount) override;

	void load(int64 offset) override;
	void cancel(int64 offset) override;
	void cancelForSeek(int64 offset) override;
	void resetPriorities() override;
	void setPriority(int priority) override;
	void stop() override;

	void tryRemoveFromQueue() override;

	// Parts will be sent from the main thread.
	[[nodiscard]] rpl::producer<LoadedPart> parts() const override;
	[[nodiscard]] rpl::producer<SpeedEstimate> speedEstimate() const override;
	[[nodiscard]] rpl::producer<ServerDelay> serverDelays() const override;
	[[nodiscard]] ServerDelay serverDelayState() const override;
	[[nodiscard]] bool premiumSession() const override;
	void setSmartStreamingBufferPressure(bool pressure) override;
	void setSmartStreamingActive(bool active) override;
	void setSmartStreamingPlaybackRate(int bytesPerSecond) override;
	void notifySmartStreamingSeek() override;
	[[nodiscard]] int smartStreamingRequestLimit() const override;
	[[nodiscard]] int smartStreamingPlaybackRate() const override;

	void attachDownloader(
		not_null<Storage::StreamedFileDownloader*> downloader) override;
	void clearAttachedDownloader() override;

private:
	struct StatsEntry {
		crl::time start = 0;
		crl::time end = 0;
		int64 offset = 0;
		int64 received = 0;
	};

	bool readyToRequest() const override;
	int64 takeNextRequestOffset() override;
	bool feedPart(int64 offset, const QByteArray &bytes) override;
	void requeueOffset(int64 offset) override;
	void cancelOnFail() override;
	QString downloadSource() const override;

	void cancelForOffset(int64 offset);
	void addToQueueWithPriority();
	[[nodiscard]] bool havePendingWork() const;

	void finishStats(int64 offset, int64 received);
	void clearStats();
	void checkStats();
	void checkReadRetry(crl::time now, int latencyMs, int jitterMs);
	[[nodiscard]] bool promoteQueuedRead(
		int64 offset,
		crl::time now,
		int latencyMs,
		int jitterMs);

	const not_null<Storage::DownloadManagerMtproto*> _owner;
	const int64 _size = 0;
	std::shared_ptr<TransferDiagnostics> _diagnostics;
	int _priority = 0;
	std::atomic<int> _smartRequestLimit =
		Storage::kNonPremiumInitialRequestLimit;
	std::atomic<int> _smartPlaybackRate = 0;
	std::atomic<bool> _smartBufferPressure = false;
	std::atomic<bool> _smartActive = false;
	std::atomic<bool> _smartReadWaiting = false;
	std::atomic<uint64> _smartPlaybackRateGeneration = 0;
	std::atomic<uint64> _smartBufferPressureGeneration = 0;

	MTP::Sender _api;

	PriorityQueue _requested;
	base::flat_map<int64, int> _sentPriorities;
	rpl::event_stream<LoadedPart> _parts;
	rpl::event_stream<SpeedEstimate> _speedEstimate;
	rpl::event_stream<ServerDelay> _serverDelays;

	std::vector<StatsEntry> _stats;
	crl::time _firstRequestStart = 0;
	crl::time _lastStatsProgress = 0;
	int _retryLatencyMs = 0;
	int _retryJitterMs = 0;
	ReadStallPolicy _readStall;
	std::mutex _readStallMutex;
	base::Timer _statsTimer;
	rpl::lifetime _lifetime;

	Storage::StreamedFileDownloader *_downloader = nullptr;

};

} // namespace Streaming
} // namespace Media
