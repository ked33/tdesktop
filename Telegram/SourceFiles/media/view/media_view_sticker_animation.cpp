#include "media/view/media_view_sticker_animation.h"

#include "chat_helpers/stickers_lottie.h"
#include "core/enhanced_settings.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "history/view/media/history_view_sticker_player.h"
#include "lottie/lottie_single_player.h"
#include "logs_media_load.h"
#include "ui/style/style_core_scale.h"

#include <algorithm>

namespace Media::View {

StickerAnimation::StickerAnimation(
	not_null<Data::DocumentMedia*> media,
	Data::FileOrigin origin,
	QSize size,
	Fn<void()> repaint)
: _media(media)
, _size(size)
, _fromSet(v::is<Data::FileOriginStickerSet>(origin.data))
, _repaint(std::move(repaint)) {
	Expects(_media->owner()->sticker()
		&& _media->owner()->sticker()->isAnimated());
	MEDIA_LOAD_DEBUG_LOG(("Sticker animation: create doc=%1 size=%2x%3 loaded=%4 bytes=%5 origin=%6 loading=%7 offset=%8 total=%9")
		.arg(qulonglong(_media->owner()->id))
		.arg(_size.width())
		.arg(_size.height())
		.arg(_media->loaded())
		.arg(_media->loaded() ? _media->bytes().size() : 0)
		.arg(bool(origin))
		.arg(_media->owner()->loading())
		.arg(_media->owner()->loadOffset())
		.arg(_media->owner()->size));
	if (!_fromSet) {
		_media->automaticLoad(
			origin ? std::move(origin) : _media->owner()->stickerSetOrigin(),
			nullptr);
	}
}

StickerAnimation::~StickerAnimation() = default;

QImage StickerAnimation::nextFrame() {
	if (!_media->loaded()) {
		return {};
	}
	if (!_player) {
		createPlayer();
	}
	if (!_player->ready()) {
		return {};
	}
	auto frame = _player->frame(
		_size,
		QColor(0, 0, 0, 0),
		false,
		crl::now(),
		false);
	if (frame.image.isNull()) {
		return {};
	}
	if (_frameIndex == frame.index) {
		return {};
	}
	_frameNeedsMark = true;
	_frameIndex = frame.index;
	if ((frame.index < 3 || (frame.index % 10) == 0)
		&& EnhancedSettings::MediaLoadDebugLogsEnabled()) {
		const auto frameSize = frame.image.size();
		const auto center = frame.image.pixelColor(
			frameSize.width() / 2,
			frameSize.height() / 2);
		auto visibleSamples = 0;
		const auto xStep = std::max(1, frameSize.width() / 16);
		const auto yStep = std::max(1, frameSize.height() / 16);
		for (auto y = yStep / 2; y < frameSize.height(); y += yStep) {
			for (auto x = xStep / 2; x < frameSize.width(); x += xStep) {
				const auto color = frame.image.pixelColor(x, y);
				if (color.alpha() > 16
					&& (color.red() > 8
						|| color.green() > 8
						|| color.blue() > 8)) {
					++visibleSamples;
				}
			}
		}
		LOG(("Sticker animation: frame doc=%1 index=%2 size=%3x%4 format=%5 alpha=%6 dpr=%7 visibleSamples=%8 center=%9,%10,%11,%12")
			.arg(qulonglong(_media->owner()->id))
			.arg(frame.index)
			.arg(frameSize.width())
			.arg(frameSize.height())
			.arg(int(frame.image.format()))
			.arg(frame.image.hasAlphaChannel())
			.arg(frame.image.devicePixelRatio())
			.arg(visibleSamples)
			.arg(center.red())
			.arg(center.green())
			.arg(center.blue())
			.arg(center.alpha()));
	}
	return std::move(frame.image);
}

void StickerAnimation::markFrameShown() {
	if (_frameNeedsMark) {
		const auto marked = _player->markFrameShown();
		_frameNeedsMark = !marked;
		if (!_frameIndex || *_frameIndex < 3 || (*_frameIndex % 10) == 0) {
			MEDIA_LOAD_DEBUG_LOG(("Sticker animation: mark doc=%1 index=%2 shown=%3 pending=%4")
				.arg(qulonglong(_media->owner()->id))
				.arg(_frameIndex.value_or(-1))
				.arg(marked)
				.arg(_frameNeedsMark));
		}
	}
}

void StickerAnimation::createPlayer() {
	const auto document = _media->owner();
	if (document->sticker()->isLottie()) {
		const auto box = _size * style::DevicePixelRatio();
		auto player = _fromSet
			? std::make_unique<Lottie::SinglePlayer>(
				_media->bytes(),
				Lottie::FrameRequest{ box },
				Lottie::Quality::High)
			: ChatHelpers::LottiePlayerFromDocument(
				_media,
				nullptr,
				ChatHelpers::StickerLottieSize::MessageHistory,
				box,
				Lottie::Quality::High);
		_player = std::make_unique<HistoryView::LottiePlayer>(
			std::move(player));
	} else {
		_player = std::make_unique<HistoryView::WebmPlayer>(
			_fromSet ? Core::FileLocation() : document->location(),
			_media->bytes(),
			_size);
	}
	_player->setRepaintCallback(std::move(_repaint));
	MEDIA_LOAD_DEBUG_LOG(("Sticker animation: player doc=%1 kind=%2 loaded=%3 bytes=%4 ready=%5")
		.arg(qulonglong(document->id))
		.arg(document->sticker()->isLottie() ? u"lottie"_q : u"webm"_q)
		.arg(_media->loaded())
		.arg(_media->loaded() ? _media->bytes().size() : 0)
		.arg(_player->ready()));
}

} // namespace Media::View
