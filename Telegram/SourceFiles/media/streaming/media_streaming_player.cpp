/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/streaming/media_streaming_player.h"

#include "data/data_document.h" // for DocumentData::duration()
#include "media/audio/media_audio.h" // for SupportsSpeedControl()
#include "media/streaming/media_streaming_audio_track.h"
#include "media/streaming/media_streaming_boost.h"
#include "media/streaming/media_streaming_debug.h"
#include "media/streaming/media_streaming_diagnostics.h"
#include "media/streaming/media_streaming_file.h"
#include "media/streaming/media_streaming_startup.h"
#include "media/streaming/media_streaming_video_track.h"
#include "media/media_common.h"
#include "settings.h"


namespace Media {
namespace Streaming {
namespace {

constexpr auto kBufferFor = 3 * crl::time(1000);
constexpr auto kLoadInAdvanceForLocal = 5 * crl::time(1000);
constexpr auto kMsFrequency = 1000; // 1000 ms per second.

// If we played for 3 seconds and got stuck it looks like we're loading
// slower than we're playing, so load full file in that case.
//constexpr auto kLoadFullIfStuckAfterPlayback = 3 * crl::time(1000);

[[nodiscard]] bool FullTrackReceived(const TrackState &state) {
	return (state.duration != kTimeUnknown)
		&& (state.receivedTill == state.duration);
}

[[nodiscard]] int DownloadBoostLevel() {
	const auto boost = GetEnhancedInt("net_download_speed_boost");
	return (boost < 0) ? 0 : (boost > 6) ? 6 : boost;
}

[[nodiscard]] crl::time LoadInAdvanceForRemote() {
	return BoostProfileFor(DownloadBoostLevel()).loadInAdvanceMs;
}

void SaveValidStateInformation(TrackState &to, TrackState &&from) {
	Expects(from.position != kTimeUnknown);
	Expects(from.receivedTill != kTimeUnknown);
	Expects(from.duration != kTimeUnknown);

	to.duration = from.duration;
	to.position = from.position;
	to.receivedTill = (to.receivedTill == kTimeUnknown)
		? from.receivedTill
		: std::clamp(
			std::max(from.receivedTill, to.receivedTill),
			to.position,
			to.duration);
}

void SaveValidAudioInformation(
		AudioInformation &to,
		AudioInformation &&from) {
	SaveValidStateInformation(to.state, std::move(from.state));
}

void SaveValidVideoInformation(
		VideoInformation &to,
		VideoInformation &&from) {
	Expects(!from.size.isEmpty());
	Expects(!from.cover.isNull());

	SaveValidStateInformation(to.state, std::move(from.state));
	to.size = from.size;
	to.realSize = from.realSize;
	to.cover = std::move(from.cover);
	to.rotation = from.rotation;
	to.alpha = from.alpha;
}

void SaveValidStartInformation(Information &to, Information &&from) {
	if (from.audio.state.duration != kTimeUnknown) {
		SaveValidAudioInformation(to.audio, std::move(from.audio));
	}
	if (from.video.state.duration != kTimeUnknown) {
		SaveValidVideoInformation(to.video, std::move(from.video));
	}
	if (from.headerSize && !to.headerSize) {
		to.headerSize = from.headerSize;
	}
}

} // namespace

Player::Player(std::shared_ptr<Reader> reader)
: Player(MakeFileSource(std::move(reader))) {
}

Player::Player(std::shared_ptr<FileSource> source)
: _file(std::make_unique<File>(source))
, _diagnostics(std::make_unique<PlaybackDiagnostics>(
	source->diagnostics(),
	source->isRemoteLoader()))
, _startupBufferTimer([=] { checkResumeFromWaitingForData(); })
, _remoteLoader(_file->isRemoteLoader())
, _renderFrameTimer([=] { renderFrameTimerFired(); }) {
}

not_null<FileDelegate*> Player::delegate() {
	return static_cast<FileDelegate*>(this);
}

uint64 Player::diagnosticId() const {
	return _diagnostics->id();
}

void Player::clearFrameRenderSchedule() {
	_renderFrameTimer.cancel();
	_nextFrameTime = kTimeUnknown;
	_renderFrameGeneration = 0;
}

void Player::renderFrameTimerFired() {
	const auto generation = base::take(_renderFrameGeneration);
	if (generation != _trackGeneration.load(std::memory_order_acquire)) {
		clearFrameRenderSchedule();
		return;
	}
	checkNextFrameRender();
}

void Player::checkNextFrameRender() {
	if (_stage != Stage::Started || !_video) {
		clearFrameRenderSchedule();
		return;
	}
	Expects(_nextFrameTime != kTimeUnknown);

	const auto now = crl::now();
	if (now < _nextFrameTime) {
		const auto generation = _trackGeneration.load(std::memory_order_acquire);
		if (!_renderFrameTimer.isActive()
			|| _renderFrameGeneration != generation) {
			_renderFrameTimer.cancel();
			_renderFrameGeneration = generation;
			_renderFrameTimer.callOnce(
				std::min(_nextFrameTime - now, kDurationMax - 1));
		}
	} else {
		_renderFrameTimer.cancel();
		_renderFrameGeneration = 0;
		renderFrame(now);
	}
}

void Player::checkNextFrameAvailability() {
	Expects(_video != nullptr);

	_nextFrameTime = _video->nextFrameDisplayTime();
	Assert(_nextFrameTime != kFrameDisplayTimeAlreadyDone);
	if (_nextFrameTime != kTimeUnknown) {
		checkNextFrameRender();
	}
}

void Player::renderFrame(crl::time now) {
	Expects(_video != nullptr);
	Expects(_nextFrameTime != kTimeUnknown);
	Expects(_nextFrameTime != kFrameDisplayTimeAlreadyDone);

	const auto position = _video->markFrameDisplayed(now);
	if (_options.waitForMarkAsShown) {
		_currentFrameTime = _nextFrameTime;
		_nextFrameTime = kFrameDisplayTimeAlreadyDone;
	} else {
		_video->markFrameShown();
		_nextFrameTime = kTimeUnknown;
	}

	Assert(position != kTimeUnknown);
	_diagnostics->frameDisplayed(position, _options.waitForMarkAsShown);
	videoPlayedTill(position);
}

bool Player::markFrameShown() {
	Expects(_video != nullptr);

	if (_nextFrameTime == kFrameDisplayTimeAlreadyDone) {
		_nextFrameTime = kTimeUnknown;
		_video->addTimelineDelay(crl::now() - _currentFrameTime);
	}
	const auto result = _video->markFrameShown();
	if (result) {
		_diagnostics->frameShown();
	}
	return result;
}

void Player::setLoaderPriority(int priority) {
	_file->setLoaderPriority(priority);
}

template <typename Track>
void Player::trackReceivedTill(
		const Track &track,
		TrackState &state,
		crl::time position) {
	if (position == kTimeUnknown) {
		return;
	} else if (state.duration != kTimeUnknown) {
		if (state.receivedTill < position) {
			state.receivedTill = position;
			const auto guard = base::make_weak(&_sessionGuard);
			trackSendReceivedTill(track, state);
			if (!guard) {
				return;
			}
		}
	} else {
		state.receivedTill = position;
	}
	if (!_pauseReading
		&& bothReceivedEnough(loadInAdvanceFor())
		&& !receivedTillEnd()) {
		_pauseReading = true;
	}
}

template <typename Track>
void Player::trackPlayedTill(
		const Track &track,
		TrackState &state,
		crl::time position) {
	const auto guard = base::make_weak(&_sessionGuard);
	trackReceivedTill(track, state, position);
	if (guard && position != kTimeUnknown) {
		state.position = position;
		_diagnostics->sample(
			_information,
			_options.speed,
			_pausedByUser,
			_pausedByWaitingForData);
		const auto value = _options.loop
			? (position % computeTotalDuration())
			: position;
		_updates.fire({ PlaybackUpdate<Track>{ value } });
	}
	if (guard
		&& _pauseReading
		&& (!bothReceivedEnough(loadInAdvanceFor()) || receivedTillEnd())) {
		_pauseReading = false;
		_file->wake();
	}
}

template <typename Track>
void Player::trackSendReceivedTill(
		const Track &track,
		TrackState &state) {
	Expects(state.duration != kTimeUnknown);
	Expects(state.receivedTill != kTimeUnknown);

	_diagnostics->sample(
		_information,
		_options.speed,
		_pausedByUser,
		_pausedByWaitingForData);
	if (!_remoteLoader || _fullInCacheSinceStart.value_or(false)) {
		return;
	}
	const auto receivedTill = std::max(
		state.receivedTill,
		_previousReceivedTill);
	const auto value = _options.loop
		? (receivedTill % computeTotalDuration())
		: receivedTill;
	_updates.fire({ PreloadedUpdate<Track>{ value } });
}

void Player::audioReceivedTill(crl::time position) {
	Expects(_audio != nullptr);

	const auto guard = base::make_weak(&_sessionGuard);
	trackReceivedTill(*_audio, _information.audio.state, position);
	if (guard) {
		checkResumeFromWaitingForData();
	}
}

void Player::audioPlayedTill(crl::time position) {
	Expects(_audio != nullptr);

	_diagnostics->audioProgress(position);
	trackPlayedTill(*_audio, _information.audio.state, position);
}

void Player::videoReceivedTill(crl::time position) {
	Expects(_video != nullptr);

	const auto guard = base::make_weak(&_sessionGuard);
	trackReceivedTill(*_video, _information.video.state, position);
	if (guard) {
		checkResumeFromWaitingForData();
	}
}

void Player::videoPlayedTill(crl::time position) {
	Expects(_video != nullptr);

	trackPlayedTill(*_video, _information.video.state, position);
}

Mode Player::fileOpenMode() {
	return _options.mode;
}

bool Player::fileReady(
		uint64 generation,
		int headerSize,
		Stream &&video,
		Stream &&audio) {
	if (generation != _trackGeneration.load(std::memory_order_acquire)) {
		crl::on_main(&_sessionGuard, [=] {
			noteStaleTrackCallback(generation);
		});
		return true;
	}
	_fileGeneration = generation;
	_waitingForData = false;
	_file->setSmartStreamingBufferPressure(false);
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player fileReady header=%1 incomingVideo=%2 incomingAudio=%3 mode=%4 seekable=%5 sequential=%6 hw=%7 remote=%8 boost=%9.")
		.arg(headerSize)
		.arg(video.codec ? 1 : 0)
		.arg(audio.codec ? 1 : 0)
		.arg(PlaybackModeDebugString(_options.mode))
		.arg(_options.seekable ? 1 : 0)
		.arg(_options.sequentialOpen ? 1 : 0)
		.arg(_options.hwAllowed ? 1 : 0)
		.arg(_remoteLoader ? 1 : 0)
		.arg(PlaybackDebugBoostLevel()));

	const auto mode = _options.mode;
	const auto stepping = (_options.frameSeek != FrameSeek::None);
	if ((mode != Mode::Audio && mode != Mode::Both)
		|| stepping
		|| audio.duration == kDurationUnavailable) {
		audio = Stream();
	}
	if (mode != Mode::Video && mode != Mode::Both) {
		video = Stream();
	}
	const auto hasVideo = (video.codec != nullptr);
	const auto hasAudio = (audio.codec != nullptr);
	const auto weak = base::make_weak(&_sessionGuard);
	const auto ready = [=](const Information &data) {
		crl::on_main(weak, [=, data = data]() mutable {
			data.headerSize = headerSize;
			streamReady(
				generation,
				hasVideo,
				hasAudio,
				std::move(data));
		});
	};
	const auto error = [=](Error error) {
		crl::on_main(weak, [=] {
			streamFailed(generation, error);
		});
	};
	if (audio.duration == kDurationUnavailable) {
		LOG(("Streaming Error: Audio stream with unknown duration."));
		return false;
	} else if (audio.codec) {
		if (_options.audioId.audio() != nullptr) {
			_audioId = AudioMsgId(
				_options.audioId.audio(),
				_options.audioId.contextId(),
				AudioMsgId::CreateExternalPlayId());
		} else {
			_audioId = AudioMsgId::ForVideo();
		}
		_audio = std::make_unique<AudioTrack>(
			_launchOptions,
			std::move(audio),
			_audioId,
			ready,
			error);
	} else if (audio.index >= 0) {
		LOG(("Streaming Error: No codec for audio stream %1, mode %2."
			).arg(audio.index
			).arg(int(mode)));
		return false;
	} else {
		_audioId = AudioMsgId();
	}
	if (video.codec) {
		auto videoOptions = _launchOptions;
		videoOptions.loop = _launchOptions.loop && !stepping;
		_video = std::make_unique<VideoTrack>(
			videoOptions,
			std::move(video),
			_audioId,
			ready,
			error);
	} else if (video.index >= 0) {
		LOG(("Streaming Error: No codec for video stream %1, mode %2."
			).arg(video.index
			).arg(int(mode)));
		return false;
	}
	if ((mode == Mode::Audio && !_audio)
		|| (mode == Mode::Video && !_video)
		|| (!_audio && !_video)) {
		LOG(("Streaming Error: Required stream not found for mode %1."
			).arg(int(mode)));
		return false;
	} else if (_audio
		&& _video
		&& _video->streamDuration() == kDurationUnavailable) {
		LOG(("Streaming Error: Both streams with unknown video duration."));
		return false;
	}
	_totalDuration = std::max(
		_audio ? _audio->streamDuration() : kTimeUnknown,
		_video ? _video->streamDuration() : kTimeUnknown);

	Ensures(_totalDuration > 1);
	return true;
}

void Player::fileError(uint64 generation, Error error) {
	if (generation != _trackGeneration.load(std::memory_order_acquire)) {
		crl::on_main(&_sessionGuard, [=] {
			noteStaleTrackCallback(generation);
		});
		return;
	}
	_waitingForData = false;
	_file->setSmartStreamingBufferPressure(false);
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player fileError error=%1 stage=%2.")
		.arg(PlaybackErrorDebugString(error))
		.arg(int(_stage)));

	crl::on_main(&_sessionGuard, [=] {
		if (generation != _trackGeneration.load(std::memory_order_acquire)) {
			noteStaleTrackCallback(generation);
			return;
		}
		finishSeekTiming(SeekOutcome::FileError);
		fail(error);
	});
}

void Player::fileFullInCache(bool fullInCache) {
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player fileFullInCache value=%1 remote=%2.")
		.arg(fullInCache ? 1 : 0)
		.arg(_remoteLoader ? 1 : 0));
	crl::on_main(&_sessionGuard, [=] {
		if (!_fullInCacheSinceStart.has_value()) {
			_fullInCacheSinceStart = fullInCache;
		}
		_fullInCache.fire_copy(fullInCache);
	});
}

void Player::fileWaitingForData() {
	if (_waitingForData) {
		return;
	}
	_waitingForData = true;
	if (_stage != Stage::Started && !_pausedByUser) {
		_file->setSmartStreamingBufferPressure(true);
	}
	VIDEO_PLAYBACK_VERBOSE_LOG(("Video Playback: Player fileWaitingForData stage=%1 hasAudio=%2 hasVideo=%3 remote=%4 boost=%5 waitBuffer=%6 audioState=%7 videoState=%8.")
		.arg(int(_stage))
		.arg(_audio ? 1 : 0)
		.arg(_video ? 1 : 0)
		.arg(_remoteLoader ? 1 : 0)
		.arg(PlaybackDebugBoostLevel())
		.arg(qlonglong(waitingForDataBuffer()))
		.arg(PlaybackTrackStateDebugString(_information.audio.state))
		.arg(PlaybackTrackStateDebugString(_information.video.state)));
	if (_audio) {
		_audio->waitForData();
	}
	if (_video) {
		_video->waitForData();
	}
}

bool Player::fileProcessPackets(
		base::flat_map<int, std::vector<FFmpeg::Packet>> &packets) {
	_waitingForData = false;
	for (auto &[index, list] : packets) {
		if (list.empty()) {
			continue;
		}
		if (_audio && _audio->streamIndex() == index) {
			//for (const auto &packet : list) {
			//	// Maybe it is enough to count by list.back()?.. hope so.
			//	accumulate_max(
			//		_durationByLastAudioPacket,
			//		durationByPacket(*_audio, packet));
			//}
			accumulate_max(
				_durationByLastAudioPacket,
				durationByPacket(*_audio, list.back()));
			const auto till = _loopingShift + std::clamp(
				FFmpeg::PacketPosition(
					list.back(),
					_audio->streamTimeBase()),
				crl::time(0),
				computeAudioDuration() - 1);
			crl::on_main(&_sessionGuard, [=] {
				audioReceivedTill(till);
			});
			_audio->process(base::take(list));
		} else if (_video && _video->streamIndex() == index) {
			//for (const auto &packet : list) {
			//	// Maybe it is enough to count by list.back()?.. hope so.
			//	accumulate_max(
			//		_durationByLastVideoPacket,
			//		durationByPacket(*_video, packet));
			//}
			accumulate_max(
				_durationByLastVideoPacket,
				durationByPacket(*_video, list.back()));
			const auto till = _loopingShift + std::clamp(
				FFmpeg::PacketPosition(
					list.back(),
					_video->streamTimeBase()),
				crl::time(0),
				computeVideoDuration() - 1);
			crl::on_main(&_sessionGuard, [=] {
				videoReceivedTill(till);
			});
			_video->process(base::take(list));
		} else {
			list.clear(); // Free non-needed packets.
		}
	}
	return fileReadMore();
}

void Player::fileProcessEndOfFile() {
	_waitingForData = false;
	_readTillEnd = true;
	setDurationByPackets();
	const auto generateEmptyQueue = [] {
		auto result = std::vector<FFmpeg::Packet>();
		result.emplace_back();
		return result;
	};
	if (_audio) {
		const auto till = _loopingShift + computeAudioDuration();
		crl::on_main(&_sessionGuard, [=] {
			audioReceivedTill(till);
		});
		_audio->process(generateEmptyQueue());
	}
	if (_video) {
		const auto till = _loopingShift + computeVideoDuration();
		crl::on_main(&_sessionGuard, [=] {
			videoReceivedTill(till);
		});
		_video->process(generateEmptyQueue());
	}
}

bool Player::fileReadMore() {
	if (_options.loop && _readTillEnd && _options.frameSeek == FrameSeek::None) {
		const auto duration = computeTotalDuration();
		if (duration == kDurationUnavailable) {
			LOG(("Streaming Error: "
				"Couldn't find out the real stream duration."));
			fileError(_fileGeneration, Error::InvalidData);
			return false;
		}
		_loopingShift += duration;
		_readTillEnd = false;
		return true;
	}
	return !_readTillEnd && !_pauseReading;
}

void Player::streamReady(
		uint64 generation,
		bool hasVideo,
		bool hasAudio,
		Information &&information) {
	if (generation != _trackGeneration.load(std::memory_order_acquire)
		|| _stage != Stage::Initializing) {
		noteStaleTrackCallback(generation);
		return;
	}
	if (_seekTiming && _seekTiming->generation == generation) {
		const auto now = crl::now();
		_seekTiming->hasVideo = hasVideo;
		_seekTiming->hasAudio = hasAudio;
		if (information.video.state.duration != kTimeUnknown
			&& _seekTiming->videoReadyAt == kTimeUnknown) {
			_seekTiming->videoReadyAt = now;
		}
		if (information.audio.state.duration != kTimeUnknown
			&& _seekTiming->audioReadyAt == kTimeUnknown) {
			_seekTiming->audioReadyAt = now;
		}
	}
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player streamReady header=%1 videoDuration=%2 audioDuration=%3 stage=%4 audioState=%5 videoState=%6.")
		.arg(information.headerSize)
		.arg(qlonglong(information.video.state.duration))
		.arg(qlonglong(information.audio.state.duration))
		.arg(int(_stage))
		.arg(PlaybackTrackStateDebugString(information.audio.state))
		.arg(PlaybackTrackStateDebugString(information.video.state)));
	SaveValidStartInformation(_information, std::move(information));
	provideStartInformation();
}

void Player::streamFailed(uint64 generation, Error error) {
	if (generation != _trackGeneration.load(std::memory_order_acquire)) {
		noteStaleTrackCallback(generation);
		return;
	}
	finishSeekTiming(SeekOutcome::TrackError);
	fail(error);
}

template <typename Track>
int Player::durationByPacket(
		const Track &track,
		const FFmpeg::Packet &packet) {
	// We've set this value on the first cycle.
	if (_loopingShift || _totalDuration != kDurationUnavailable) {
		return 0;
	}
	const auto result = DurationByPacket(packet, track.streamTimeBase());
	if (result < 0) {
		fileError(_fileGeneration, Error::InvalidData);
		return 0;
	}

	Ensures(result > 0);
	return result;
}

void Player::setDurationByPackets() {
	if (_loopingShift || _totalDuration != kDurationUnavailable) {
		return;
	}
	const auto duration = std::max(
		_durationByLastAudioPacket,
		_durationByLastVideoPacket);
	if (duration > 1) {
		_durationByPackets = duration;
	} else {
		LOG(("Streaming Error: Bad total duration by packets: %1"
			).arg(duration));
		fileError(_fileGeneration, Error::InvalidData);
	}
}

void Player::provideStartInformation() {
	Expects(_stage == Stage::Initializing);

	if ((_audio && _information.audio.state.duration == kTimeUnknown)
		|| (_video && _information.video.state.duration == kTimeUnknown)) {
		return; // Not ready yet.
	} else if ((!_audio && !_video)
		|| (!_audio && _options.mode == Mode::Audio)
		|| (!_video && _options.mode == Mode::Video)) {
		fail(Error::OpenFailed);
	} else {
		_waitingForStartupBuffer = !_pausedByUser
			&& _video
			&& _remoteLoader
			&& _file->smartStreamingEnabled()
			&& !_fullInCacheSinceStart.value_or(false)
			&& !bothReceivedEnough(crl::time(
				StartupBufferPolicy::kTargetMs * _options.speed));
		if (_waitingForStartupBuffer) {
			_startupBufferStartedAt = crl::now();
			_startupBufferForSeek = _seekTiming.has_value();
			_pausedByWaitingForData = true;
			_file->setSmartStreamingBufferPressure(true);
			_startupBufferTimer.callOnce(
				StartupBufferPolicy::ExtraWaitLimit(_startupBufferForSeek));
		}
		_stage = Stage::Ready;
		_paused = true;
		_diagnostics->ready(_information);
		updateSmartStreamingPlaybackRate();
		if (_seekTiming && !_waitingForStartupBuffer) {
			_seekTiming->overallReadyAt = crl::now();
			finishSeekTiming(SeekOutcome::Ready);
		}

		if (!EqualSpeeds(_options.speed, _launchOptions.speed)) {
			setTracksSpeed(_options.speed);
		}
		if (_audio && _options.volume != _launchOptions.volume) {
			_audio->setVolume(_options.volume);
		}

		// Don't keep the reference to the video cover.
		auto copy = _information;
		_information.video.cover = QImage();

		const auto guard = base::make_weak(&_sessionGuard);
		const auto generation = _trackGeneration.load(std::memory_order_acquire);
		_updates.fire(Update{ std::move(copy) });

		if (!guard
			|| generation != _trackGeneration.load(std::memory_order_acquire)) {
			return;
		}
		if (_resumeAfterFrameSeek) {
			resume();
			return;
		}
		if (_waitingForStartupBuffer) {
			_updates.fire({ WaitingForData{ true } });
		}
		if (guard
			&& generation == _trackGeneration.load(std::memory_order_acquire)
			&& _stage == Stage::Ready) {
			updatePausedState();
		}
	}
}

void Player::fail(Error error) {
	_diagnostics->finish("error");
	_sessionLifetime = rpl::lifetime();
	const auto stopGuarded = crl::guard(&_sessionGuard, [=] { stop(); });
	_lastFailure = error;
	_updates.fire_error(std::move(error));
	stopGuarded();
}

uint64 Player::startTrackGeneration() {
	_startupBufferTimer.cancel();
	_waitingForStartupBuffer = false;
	_startupBufferStartedAt = 0;
	const auto result = _trackGeneration.fetch_add(
		1,
		std::memory_order_acq_rel) + 1;
	_diagnostics->generation(result);
	return result;
}

void Player::beginSeekTiming(
		uint64 generation,
		crl::time startedAt,
		crl::time position,
		SeekPath path) {
	finishSeekTiming(SeekOutcome::Superseded);
	_seekTiming = SeekTiming{
		.generation = generation,
		.startedAt = startedAt,
		.position = position,
		.path = path,
	};
}

void Player::finishSeekTiming(SeekOutcome outcome) {
	if (!_seekTiming) {
		return;
	}
	const auto timing = *base::take(_seekTiming);
	const auto now = crl::now();
	const auto elapsed = [&](crl::time value) {
		return (value == kTimeUnknown)
			? crl::time(-1)
			: std::max(crl::time(0), value - timing.startedAt);
	};
	const auto path = [&] {
		switch (timing.path) {
		case SeekPath::Hard: return u"hard"_q;
		case SeekPath::InPlace: return u"in-place"_q;
		case SeekPath::Join: return u"join"_q;
		}
		Unexpected("SeekPath value.");
	}();
	const auto result = [&] {
		switch (outcome) {
		case SeekOutcome::Ready: return u"ready"_q;
		case SeekOutcome::FileError: return u"file-error"_q;
		case SeekOutcome::TrackError: return u"track-error"_q;
		case SeekOutcome::Stopped: return u"stopped"_q;
		case SeekOutcome::Superseded: return u"superseded"_q;
		}
		Unexpected("SeekOutcome value.");
	}();
	const auto progress = _file->seekPrefetchProgress(timing.generation);
	const auto criticalMs = progress.criticalReadyAt
		? std::max(crl::time(0), progress.criticalReadyAt - timing.startedAt)
		: crl::time(-1);
	const auto criticalWaitMs = progress.criticalReadyAt
		&& progress.requestedAt
		? std::max(
			crl::time(0),
			progress.criticalReadyAt - progress.requestedAt)
		: crl::time(-1);
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player seek summary "
		"gen=%1 position=%2 path=%3 outcome=%4 totalMs=%5 criticalMs=%6 "
		"criticalWaitMs=%7 videoMs=%8 audioMs=%9 overallMs=%10 "
		"criticalParts=%11 cacheHits=%12 staleCallbacks=%13 play_id=%14.")
		.arg(qulonglong(timing.generation))
		.arg(qlonglong(timing.position))
		.arg(path)
		.arg(result)
		.arg(qlonglong(std::max(crl::time(0), now - timing.startedAt)))
		.arg(qlonglong(criticalMs))
		.arg(qlonglong(criticalWaitMs))
		.arg(qlonglong(timing.hasVideo
			? elapsed(timing.videoReadyAt)
			: crl::time(-1)))
		.arg(qlonglong(timing.hasAudio
			? elapsed(timing.audioReadyAt)
			: crl::time(-1)))
		.arg(qlonglong(elapsed(timing.overallReadyAt)))
		.arg(progress.criticalParts)
		.arg(progress.criticalCacheHits)
		.arg(timing.staleCallbacks)
		.arg(qulonglong(diagnosticId())));
}

void Player::noteStaleTrackCallback(uint64 generation) {
	if (_seekTiming && _seekTiming->generation != generation) {
		++_seekTiming->staleCallbacks;
	}
}

bool Player::trySoftSeek(
		const PlaybackOptions &options,
		crl::time previousReceivedTill,
		crl::time startedAt) {
	if (!_remoteLoader
		|| !_file->smartStreamingEnabled()
		|| _stage == Stage::Uninitialized
		|| _lastFailure
		|| !options.seekable
		|| options.sequentialOpen
		|| options.frameSeek != FrameSeek::None
		|| options.videoSeekPts
		|| _options.frameSeek != FrameSeek::None
		|| _options.videoSeekPts
		|| options.loop
		|| (options.mode != _options.mode)
		|| (options.hwAllowed != _options.hwAllowed)
		|| (options.position == _options.position)) {
		return false;
	}
	const auto trackGeneration = startTrackGeneration();

	if (_file->canInPlaceSoftSeek()) {
		_file->notifySmartStreamingSeek();
		_file->setSmartStreamingBufferPressure(false);

		if (_stage != Stage::Initializing) {
			const auto known = computeTotalDuration();
			if (known > 0 && known != kDurationUnavailable) {
				_lastKnownDuration = known;
			}
		}
		savePreviousReceivedTill(options, previousReceivedTill);
		_options = options;
		if (!Media::Audio::SupportsSpeedControl()) {
			_options.speed = 1.;
		}
		_stage = Stage::Initializing;
		_pausedByUser = _pausedByWaitingForData = _paused = false;
		clearFrameRenderSchedule();
		_audioFinished = false;
		_videoFinished = false;
		_pauseReading = false;
		_readTillEnd = false;
		_loopingShift = 0;
		_durationByPackets = 0;
		_durationByLastAudioPacket = 0;
		_durationByLastVideoPacket = 0;
		_lastFailure = std::nullopt;
		updateSmartStreamingPlaybackRate();

		const auto gen = _file->requestInPlaceSoftSeek({
			.position = _options.position,
			.durationOverride = options.durationOverride,
			.seekable = true,
			.hwAllow = _options.hwAllowed,
			.sequentialOpen = false,
			.trackGeneration = trackGeneration,
		});
		if (gen) {
			_softSeekGeneration = gen;
			_softSeekInPlace = true;
			beginSeekTiming(
				trackGeneration,
				startedAt,
				_options.position,
				SeekPath::InPlace);
			VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player in-place soft "
				"seek request gen=%1 position=%2 previousReceived=%3 "
				"speed=%4 remote=%5 boost=%6 loadAhead=%7 waitBuffer=%8.")
				.arg(qulonglong(gen))
				.arg(qlonglong(_options.position))
				.arg(qlonglong(_previousReceivedTill))
				.arg(_options.speed, 0, 'f', 2)
				.arg(_remoteLoader ? 1 : 0)
				.arg(PlaybackDebugBoostLevel())
				.arg(qlonglong(loadInAdvanceFor()))
				.arg(qlonglong(waitingForDataBuffer())));
			return true;
		}
		VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player in-place soft seek "
			"request failed, falling back to join soft seek position=%1.")
			.arg(qlonglong(options.position)));
	}

	return tryJoinSoftSeek(
		options,
		previousReceivedTill,
		startedAt,
		trackGeneration);
}

void Player::fileSoftSeekApplied(uint64_t generation) {
	crl::on_main(&_sessionGuard, [=] {
		applySoftSeekTrackBarrier(generation);
	});
}

void Player::applySoftSeekTrackBarrier(uint64_t generation) {
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player soft seek track "
		"barrier gen=%1 pending=%2 inPlace=%3 stage=%4.")
		.arg(qulonglong(generation))
		.arg(qulonglong(_softSeekGeneration))
		.arg(_softSeekInPlace ? 1 : 0)
		.arg(int(_stage)));

	if (_softSeekInPlace && generation == _softSeekGeneration) {
		_sessionLifetime = rpl::lifetime();
		clearFrameRenderSchedule();
		_audio = nullptr;
		_video = nullptr;
		invalidate_weak_ptrs(&_sessionGuard);
		const auto header = _information.headerSize;
		_information = Information();
		_information.headerSize = header;
		_launchOptions = _options;
		_softSeekInPlace = false;
	}
	_file->releaseSoftSeekTrackBarrier(generation);
}

bool Player::tryJoinSoftSeek(
		const PlaybackOptions &options,
		crl::time previousReceivedTill,
		crl::time startedAt,
		uint64 trackGeneration) {
	if (!_file->canSoftSeek()) {
		return false;
	}

	_file->notifySmartStreamingSeek();
	// Keep playback-rate estimate during soft seek so Smart floors stay warm.
	_file->setSmartStreamingBufferPressure(false);

	auto format = _file->detachFormatForSoftSeek(
		options.position,
		trackGeneration);
	if (!format) {
		VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player soft seek "
			"detach failed, using hard path position=%1.")
			.arg(qlonglong(options.position)));
		return false;
	}
	const auto known = computeTotalDuration();
	if (known > 0 && known != kDurationUnavailable) {
		_lastKnownDuration = known;
	}
	beginSeekTiming(
		trackGeneration,
		startedAt,
		options.position,
		SeekPath::Join);

	_softSeekInPlace = false;
	_softSeekGeneration = 0;

	_sessionLifetime = rpl::lifetime();
	_audio = nullptr;
	_video = nullptr;
	invalidate_weak_ptrs(&_sessionGuard);
	_pausedByUser = _pausedByWaitingForData = _paused = false;
	clearFrameRenderSchedule();
	_audioFinished = false;
	_videoFinished = false;
	_pauseReading = false;
	_readTillEnd = false;
	_loopingShift = 0;
	_durationByPackets = 0;
	_durationByLastAudioPacket = 0;
	_durationByLastVideoPacket = 0;
	const auto header = _information.headerSize;
	_information = Information();
	_information.headerSize = header;
	_lastFailure = std::nullopt;

	savePreviousReceivedTill(options, previousReceivedTill);
	_options = options;
	if (!Media::Audio::SupportsSpeedControl()) {
		_options.speed = 1.;
	}
	_launchOptions = _options;
	_stage = Stage::Initializing;
	updateSmartStreamingPlaybackRate();
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player join soft seek "
		"position=%1 previousReceived=%2 speed=%3 remote=%4 boost=%5 "
		"loadAhead=%6 waitBuffer=%7.")
		.arg(qlonglong(_options.position))
		.arg(qlonglong(_previousReceivedTill))
		.arg(_options.speed, 0, 'f', 2)
		.arg(_remoteLoader ? 1 : 0)
		.arg(PlaybackDebugBoostLevel())
		.arg(qlonglong(loadInAdvanceFor()))
		.arg(qlonglong(waitingForDataBuffer())));

	_file->resumeSoftSeek(delegate(), std::move(format), {
		.position = _options.position,
		.durationOverride = options.durationOverride,
		.seekable = true,
		.hwAllow = _options.hwAllowed,
		.sequentialOpen = false,
		.trackGeneration = trackGeneration,
	});
	return true;
}

void Player::play(const PlaybackOptions &options) {
	Expects(options.speed >= kSpeedMin && options.speed <= kSpeedMax);
	Expects(options.volume >= 0. && options.volume <= 1.);
	Expects(options.frameSeek == FrameSeek::None || options.videoSeekPts);

	// Looping video with audio is not supported for now.
	Expects(!options.loop || (options.mode != Mode::Both));

	const auto duration = (_stage == Stage::Initializing)
		? kTimeUnknown
		: computeTotalDuration();
	const auto previous = getCurrentReceivedTill(duration);
	const auto seekStarted = crl::now();
	const auto notifySeek = (_stage != Stage::Uninitialized)
		&& options.seekable
		&& (options.position != _options.position);
	_diagnostics->requested(
		options,
		(_stage != Stage::Uninitialized) && options.seekable,
		seekStarted);

	if (trySoftSeek(options, previous, seekStarted)) {
		return;
	}

	stop(!finished());
	const auto trackGeneration = startTrackGeneration();
	if (notifySeek) {
		_file->notifySmartStreamingSeek();
		beginSeekTiming(
			trackGeneration,
			seekStarted,
			options.position,
			SeekPath::Hard);
	}
	_lastFailure = std::nullopt;

	const auto known = computeTotalDuration();
	if (known > 0 && known != kDurationUnavailable) {
		_lastKnownDuration = known;
	}
	savePreviousReceivedTill(options, previous);
	_options = options;
	if (!Media::Audio::SupportsSpeedControl()) {
		_options.speed = 1.;
	}
	if (!_options.seekable) {
		_options.position = 0;
	}
	_launchOptions = _options;
	_stage = Stage::Initializing;
	updateSmartStreamingPlaybackRate();
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player play mode=%1 position=%2 previousReceived=%3 durationOverride=%4 seekable=%5 sequential=%6 hwRequested=%7 hwUsed=%8 speed=%9 remote=%10 boost=%11 loadAhead=%12 waitBuffer=%13.")
		.arg(PlaybackModeDebugString(_options.mode))
		.arg(qlonglong(_options.position))
		.arg(qlonglong(_previousReceivedTill))
		.arg(qlonglong(_options.durationOverride))
		.arg(_options.seekable ? 1 : 0)
		.arg(_options.sequentialOpen ? 1 : 0)
		.arg(_options.hwAllowed ? 1 : 0)
		.arg((_options.sequentialOpen ? false : _options.hwAllowed) ? 1 : 0)
		.arg(_options.speed, 0, 'f', 2)
		.arg(_remoteLoader ? 1 : 0)
		.arg(PlaybackDebugBoostLevel())
		.arg(qlonglong(loadInAdvanceFor()))
		.arg(qlonglong(waitingForDataBuffer())));
	auto seekPts = _options.videoSeekPts;
	if (seekPts && _options.frameSeek == FrameSeek::Backward) {
		--*seekPts;
	}
	_file->start(delegate(), {
		.position = _options.position,
		.durationOverride = options.durationOverride,
		.seekable = _options.seekable,
		.hwAllow = (_options.sequentialOpen ? false : _options.hwAllowed),
		.sequentialOpen = _options.sequentialOpen,
		.trackGeneration = trackGeneration,
		.videoSeekPts = seekPts,
	});
}

void Player::savePreviousReceivedTill(
		const PlaybackOptions &options,
		crl::time previousReceivedTill) {
	// Save previous 'receivedTill' values if we seek inside the range.
	_previousReceivedTill = ((options.position >= _options.position)
		&& (options.mode == _options.mode)
		&& (options.position < previousReceivedTill))
		? previousReceivedTill
		: kTimeUnknown;
}

crl::time Player::loadInAdvanceFor() const {
	return _remoteLoader ? LoadInAdvanceForRemote() : kLoadInAdvanceForLocal;
}

crl::time Player::waitingForDataBuffer() const {
	if (!_remoteLoader) {
		return kBufferFor;
	}
	const auto recovery = crl::time(
		double(_file->smartStreamingRecoveryBuffer()) * _options.speed);
	return std::max(
		crl::time(BoostProfileFor(DownloadBoostLevel()).waitingBufferMs),
		recovery);
}

void Player::updateSmartStreamingPlaybackRate() {
	auto bytesPerSecond = 0;
	const auto total = (_stage == Stage::Initializing)
		? _lastKnownDuration
		: _totalDuration;
	const auto duration = (total > 1 && total != kDurationUnavailable)
		? total
		: _options.durationOverride;
	if (_remoteLoader
		&& _stage != Stage::Uninitialized
		&& !_pausedByUser
		&& duration > 1
		&& duration != kDurationUnavailable) {
		const auto estimate = double(_file->size()) * 1000.
			* _options.speed / double(duration);
		bytesPerSecond = int(std::clamp(
			estimate,
			0.,
			double(64 * 1024 * 1024)));
	}
	_file->setSmartStreamingPlaybackRate(bytesPerSecond);
}

crl::time Player::computeTotalDuration() const {
	if (_totalDuration != kDurationUnavailable) {
		return _totalDuration;
	} else if (const auto byPackets = _durationByPackets.load()) {
		return byPackets;
	}
	return kDurationUnavailable;
}

crl::time Player::computeAudioDuration() const {
	Expects(_audio != nullptr);

	const auto result = _audio->streamDuration();
	if (result != kDurationUnavailable) {
		return result;
	} else if ((_loopingShift || _readTillEnd)
		&& _durationByLastAudioPacket) {
		// We looped, so it already holds full stream duration.
		return _durationByLastAudioPacket;
	}
	return kDurationUnavailable;
}

crl::time Player::computeVideoDuration() const {
	Expects(_video != nullptr);

	const auto result = _video->streamDuration();
	if (result != kDurationUnavailable) {
		return result;
	} else if ((_loopingShift || _readTillEnd)
		&& _durationByLastVideoPacket) {
		// We looped, so it already holds full stream duration.
		return _durationByLastVideoPacket;
	}
	return kDurationUnavailable;
}

void Player::pause() {
	Expects(active());

	_resumeAfterFrameSeek = false;
	_pausedByUser = true;
	_file->setSmartStreamingBufferPressure(false);
	updateSmartStreamingPlaybackRate();
	updatePausedState();
	checkResumeFromWaitingForData();
}

void Player::resume() {
	Expects(active());

	if (_options.frameSeek != FrameSeek::None) {
		if (!ready()) {
			_resumeAfterFrameSeek = true;
			return;
		}
		auto options = _options;
		options.frameSeek = FrameSeek::None;
		options.position = videoPosition();
		options.videoSeekPts = _video->framePts();
		play(options);
		return;
	}
	_pausedByUser = false;
	_file->setSmartStreamingBufferPressure(_pausedByWaitingForData);
	updateSmartStreamingPlaybackRate();
	updatePausedState();
}

void Player::stop() {
	stop(false);
}

void Player::stopAudio() {
	if (!ready() || !_video) {
		stop();
	} else if (_audio) {
		_audioFinished = true;
		_audio->stop();
	}
}

void Player::updatePausedState() {
	_diagnostics->sample(
		_information,
		_options.speed,
		_pausedByUser,
		_pausedByWaitingForData);
	const auto paused = _pausedByUser || _pausedByWaitingForData;
	if (_paused == paused) {
		return;
	}
	_paused = paused;
	if (!_paused && _stage == Stage::Ready) {
		const auto guard = base::make_weak(&_sessionGuard);
		start();
		if (!guard) {
			return;
		}
	}

	if (_stage != Stage::Started) {
		return;
	}
	if (_paused) {
		_pausedTime = crl::now();
		//if (_pausedByWaitingForData
		//	&& _pausedTime - _startedTime > kLoadFullIfStuckAfterPlayback) {
		//	_loadFull = true;
		//}
		if (_audio) {
			_audio->pause(_pausedTime);
		}
		if (_video) {
			_video->pause(_pausedTime);
		}
	} else {
		_startedTime = crl::now();
		if (_audio) {
			_audio->resume(_startedTime);
		}
		if (_video) {
			_video->resume(_startedTime);
		}
	}
}

bool Player::trackReceivedEnough(
		const TrackState &state,
		crl::time amount) const {
	return (!_options.loop && FullTrackReceived(state))
		|| (state.position != kTimeUnknown
			&& (state.position + std::min(amount, state.duration)
				<= state.receivedTill));
}

bool Player::bothReceivedEnough(crl::time amount) const {
	const auto &info = _information;
	return (!_audio || trackReceivedEnough(info.audio.state, amount))
		&& (!_video || trackReceivedEnough(info.video.state, amount));
}

bool Player::receivedTillEnd() const {
	if (_options.loop) {
		return false;
	}
	return (!_video || FullTrackReceived(_information.video.state))
		&& (!_audio || FullTrackReceived(_information.audio.state));
}

void Player::checkResumeFromWaitingForData() {
	if (_stage == Stage::Ready && _waitingForStartupBuffer) {
		const auto elapsed = crl::now() - _startupBufferStartedAt;
		const auto required = StartupBufferPolicy::RequiredBuffer(
			elapsed,
			_startupBufferForSeek);
		if (!_pausedByUser
			&& !bothReceivedEnough(crl::time(required * _options.speed))) {
			const auto remaining = StartupBufferPolicy::ExtraWaitLimit(
				_startupBufferForSeek) - elapsed;
			if (remaining > 0 && !_startupBufferTimer.isActive()) {
				_startupBufferTimer.callOnce(remaining);
			}
			return;
		}
		VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player startup buffer "
			"ready play_id=%1 seek=%2 elapsed_ms=%3 required_ms=%4 "
			"paused=%5 audio=%6 video=%7.")
			.arg(qulonglong(diagnosticId()))
			.arg(_startupBufferForSeek ? 1 : 0)
			.arg(qlonglong(elapsed))
			.arg(qlonglong(required))
			.arg(_pausedByUser ? 1 : 0)
			.arg(PlaybackTrackStateDebugString(_information.audio.state))
			.arg(PlaybackTrackStateDebugString(_information.video.state)));
		_startupBufferTimer.cancel();
		_waitingForStartupBuffer = false;
		_pausedByWaitingForData = false;
		_file->setSmartStreamingBufferPressure(false);
		if (_seekTiming) {
			_seekTiming->overallReadyAt = crl::now();
			finishSeekTiming(SeekOutcome::Ready);
		}
		const auto guard = base::make_weak(&_sessionGuard);
		const auto generation = _trackGeneration.load(std::memory_order_acquire);
		updatePausedState();
		if (guard
			&& generation == _trackGeneration.load(std::memory_order_acquire)) {
			_updates.fire({ WaitingForData{ _pausedByWaitingForData } });
		}
	} else if (_stage == Stage::Started
		&& _pausedByWaitingForData
		&& bothReceivedEnough(waitingForDataBuffer())) {
		_pausedByWaitingForData = false;
		_file->setSmartStreamingBufferPressure(false);
		updatePausedState();
		_updates.fire({ WaitingForData{ false } });
	}
}

void Player::start() {
	Expects(_stage == Stage::Ready);

	_stage = Stage::Started;
	_diagnostics->playable();
	_file->setSmartStreamingBufferPressure(false);
	const auto guard = base::make_weak(&_sessionGuard);

	_file->speedEstimate() | rpl::on_next([=](SpeedEstimate value) {
		const auto guard = base::make_weak(&_sessionGuard);
		checkResumeFromWaitingForData();
		if (!guard) {
			return;
		}
		_updates.fire({ value });
	}, _sessionLifetime);

	rpl::merge(
		_audio ? _audio->waitingForData() : nullptr,
		_video ? _video->waitingForData() : nullptr
	) | rpl::filter([=] {
		return !bothReceivedEnough(waitingForDataBuffer());
	}) | rpl::on_next([=] {
		_pausedByWaitingForData = true;
		if (!_pausedByUser) {
			_file->setSmartStreamingBufferPressure(true);
		}
		updatePausedState();
		_updates.fire({ WaitingForData{ true } });
	}, _sessionLifetime);

	if (guard && _audio && !_audioFinished) {
		_audio->playPosition(
		) | rpl::on_next_done([=](crl::time position) {
			audioPlayedTill(position);
		}, [=] {
			Expects(_stage == Stage::Started);

			_audioFinished = true;
			if (!_video || _videoFinished) {
				_diagnostics->finish("finished");
				_updates.fire({ Finished() });
			}
		}, _sessionLifetime);
	}

	if (guard && _video) {
		_video->checkNextFrame(
		) | rpl::on_next_done([=] {
			checkVideoStep();
		}, [=] {
			Assert(_stage == Stage::Started);

			_videoFinished = true;
			if (!_audio || _audioFinished) {
				_diagnostics->finish("finished");
				_updates.fire({ Finished() });
			}
		}, _sessionLifetime);

		crl::on_main_update_requests(
		) | rpl::filter([=] {
			return !_videoFinished;
		}) | rpl::on_next([=] {
			checkVideoStep();
		}, _sessionLifetime);
	}
	if (guard && _audio) {
		if (_audioFinished) {
			if (!_video || _videoFinished) {
				_diagnostics->finish("finished");
				_updates.fire({ Finished() });
			}
		} else {
			trackSendReceivedTill(*_audio, _information.audio.state);
		}
	}
	if (guard && _video) {
		trackSendReceivedTill(*_video, _information.video.state);
	}
}

void Player::checkVideoStep() {
	if (_stage != Stage::Started || !_video) {
		clearFrameRenderSchedule();
		return;
	}
	if (_nextFrameTime == kFrameDisplayTimeAlreadyDone) {
		return;
	} else if (_nextFrameTime != kTimeUnknown) {
		checkNextFrameRender();
	} else {
		checkNextFrameAvailability();
	}
}

void Player::stop(bool stillActive) {
	if (!stillActive) {
		_diagnostics->finish("stopped");
	}
	VIDEO_PLAYBACK_DEBUG_LOG(("Video Playback: Player stop stillActive=%1 stage=%2 audio=%3 video=%4 failed=%5.")
		.arg(stillActive ? 1 : 0)
		.arg(int(_stage))
		.arg(_audio ? 1 : 0)
		.arg(_video ? 1 : 0)
		.arg(_lastFailure.has_value() ? 1 : 0));

	startTrackGeneration();
	finishSeekTiming(stillActive
		? SeekOutcome::Superseded
		: SeekOutcome::Stopped);
	_file->setSmartStreamingBufferPressure(false);
	_file->setSmartStreamingPlaybackRate(0);
	if (_softSeekInPlace && _softSeekGeneration) {
		_file->releaseSoftSeekTrackBarrier(_softSeekGeneration);
	}
	_softSeekInPlace = false;
	_softSeekGeneration = 0;
	_file->stop(stillActive);
	_sessionLifetime = rpl::lifetime();
	_stage = Stage::Uninitialized;
	_audio = nullptr;
	_video = nullptr;
	invalidate_weak_ptrs(&_sessionGuard);
	_pausedByUser = _pausedByWaitingForData = _paused = false;
	clearFrameRenderSchedule();
	_resumeAfterFrameSeek = false;
	_audioFinished = false;
	_videoFinished = false;
	_pauseReading = false;
	_readTillEnd = false;
	_loopingShift = 0;
	_durationByPackets = 0;
	_durationByLastAudioPacket = 0;
	_durationByLastVideoPacket = 0;
	const auto header = _information.headerSize;
	_information = Information();
	_information.headerSize = header;
}

std::optional<Error> Player::failed() const {
	return _lastFailure;
}

bool Player::playing() const {
	return (_stage == Stage::Started)
		&& !paused()
		&& !finished()
		&& !failed();
}

bool Player::buffering() const {
	return _pausedByWaitingForData;
}

bool Player::paused() const {
	return _pausedByUser && !_resumeAfterFrameSeek && active();
}

bool Player::finished() const {
	return (_stage == Stage::Started)
		&& (!_audio || _audioFinished)
		&& (!_video || _videoFinished);
}

float64 Player::speed() const {
	return _options.speed;
}

void Player::setSpeed(float64 speed) {
	Expects(speed >= kSpeedMin && speed <= kSpeedMax);

	if (!Media::Audio::SupportsSpeedControl()) {
		speed = 1.;
	}
	if (!EqualSpeeds(_options.speed, speed)) {
		_options.speed = speed;
		_diagnostics->sample(
			_information,
			_options.speed,
			_pausedByUser,
			_pausedByWaitingForData);
		updateSmartStreamingPlaybackRate();
		if (ready() && active()) {
			setTracksSpeed(speed);
			checkResumeFromWaitingForData();
		}
	}
}

void Player::setTracksSpeed(float64 speed) {
	if (_audio) {
		_audio->setSpeed(speed);
	}
	if (_video) {
		_video->setSpeed(speed);
	}
}

void Player::setVolume(float64 volume) {
	Expects(volume >= 0. && volume <= 1.);

	if (_options.volume != volume) {
		_options.volume = volume;
		if (ready() && active() && _audio) {
			_audio->setVolume(volume);
		}
	}
}

void Player::setWaitForMarkAsShown(bool wait) {
	if (_options.waitForMarkAsShown != wait) {
		_options.waitForMarkAsShown = wait;
		if (ready() && _video) {
			_video->setWaitForMarkAsShown(wait);
		}
	}
}

bool Player::active() const {
	return (_stage != Stage::Uninitialized) && !finished() && !failed();
}

bool Player::ready() const {
	return (_stage != Stage::Uninitialized)
		&& (_stage != Stage::Initializing);
}

rpl::producer<Update, Error> Player::updates() const {
	return _updates.events();
}

rpl::producer<bool> Player::fullInCache() const {
	return _fullInCache.events();
}

int64 Player::fileSize() const {
	return _file->size();
}

bool Player::smartStreamingEnabled() const {
	return _file->smartStreamingEnabled();
}

QSize Player::videoSize() const {
	return _information.video.size;
}

crl::time Player::videoPosition() const {
	const auto position = _information.video.state.position;
	const auto duration = _information.video.state.duration;
	return (_options.loop && position != kTimeUnknown && duration > 0)
		? (position % duration)
		: position;
}

std::optional<int64> Player::frameStepAnchor(FrameSeek direction) const {
	if (!ready() || !_video || !_options.seekable) {
		return std::nullopt;
	}
	const auto pts = _video->framePts();
	if (pts == kTimeUnknown) {
		return std::nullopt;
	}
	if (_options.frameSeek == direction && _options.videoSeekPts) {
		const auto anchor = *_options.videoSeekPts;
		if ((direction == FrameSeek::Backward) ? (pts >= anchor) : (pts <= anchor)) {
			return std::nullopt;
		}
	}
	return pts;
}

QImage Player::frame(
		const FrameRequest &request,
		const Instance *instance) const {
	Expects(_video != nullptr);

	return _video->frame(request, instance);
}

FrameWithInfo Player::frameWithInfo(
		const FrameRequest &request,
		const Instance *instance) const {
	Expects(_video != nullptr);

	return _video->frameWithInfo(request, instance);
}

FrameWithInfo Player::frameWithInfo(const Instance *instance) const {
	Expects(_video != nullptr);

	return _video->frameWithInfo(instance);
}

QImage Player::currentFrameImage() const {
	Expects(_video != nullptr);

	return _video->currentFrameImage();
}

void Player::unregisterInstance(not_null<const Instance*> instance) {
	if (ready() && _video) {
		_video->unregisterInstance(instance);
	}
}

Media::Player::TrackState Player::prepareLegacyState() const {
	using namespace Media::Player;

	const auto initializing = (_stage == Stage::Initializing);
	auto result = Media::Player::TrackState();
	result.id = (!initializing && _audioId.externalPlayId())
		? _audioId
		: _options.audioId;
	result.state = (_lastFailure == Error::OpenFailed
		|| _lastFailure == Error::NotStreamable)
		? State::StoppedAtStart
		: _lastFailure
		? State::StoppedAtError
		: finished()
		? State::StoppedAtEnd
		: (_stage == Stage::Uninitialized)
		? State::Stopped
		: paused()
		? State::Paused
		: State::Playing;
	result.position = std::max(
		_information.audio.state.position,
		_information.video.state.position);
	result.length = initializing ? kTimeUnknown : computeTotalDuration();
	if (result.position == kTimeUnknown) {
		result.position = _options.position;
	} else if (_options.loop && result.length > 0) {
		result.position %= result.length;
	}
	result.receivedTill = (_remoteLoader
		&& !_fullInCacheSinceStart.value_or(false))
		? getCurrentReceivedTill(result.length)
		: 0;
	result.frequency = kMsFrequency;
	result.fileHeaderSize = _information.headerSize;

	if (result.length == kTimeUnknown) {
		const auto document = _options.audioId.audio();
		const auto duration = document ? document->duration() : 0;
		if (duration > 0) {
			result.length = duration;
		} else if (initializing && _lastKnownDuration > 0) {
			result.length = _lastKnownDuration;
		} else {
			result.length = std::max(
				crl::time(result.position),
				crl::time(0));
		}
	}
	return result;
}

crl::time Player::getCurrentReceivedTill(crl::time duration) const {
	const auto forTrack = [&](const TrackState &state) {
		return (state.duration > 0 && state.receivedTill == state.duration)
			? std::max(state.receivedTill, duration)
			: state.receivedTill;
	};
	const auto previous = std::max(_previousReceivedTill, crl::time(0));
	const auto result = std::min(
		std::max(forTrack(_information.audio.state), previous),
		std::max(forTrack(_information.video.state), previous));
	return (result >= 0 && duration > 1 && _options.loop)
		? (result % duration)
		: result;
}

void Player::lock() {
	++_locks;
}

void Player::unlock() {
	Expects(_locks > 0);

	--_locks;
	if (!_locks) {
		stopAudio();
		if (active()) {
			setSpeed(1.);
		}
		setWaitForMarkAsShown(true);
	}
}

bool Player::locked() const {
	return (_locks > 0);
}

rpl::lifetime &Player::lifetime() {
	return _lifetime;
}

Player::~Player() {
	// The order of field destruction is important.
	//
	// We are forced to maintain the correct order in the stop() method,
	// because it can be called even before the player destruction.
	//
	// So instead of maintaining it in the class definition as well we
	// simply call stop() here, after that the destruction is trivial.
	stop();
}

} // namespace Streaming
} // namespace Media
