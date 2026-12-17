/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/view/media_view_sticker_animation.h"

#include "chat_helpers/stickers_lottie.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "history/view/media/history_view_sticker_player.h"
#include "lottie/lottie_single_player.h"
#include "ui/style/style_core_scale.h"

namespace Media::View {

StickerAnimation::StickerAnimation(
	not_null<Data::DocumentMedia*> media,
	Data::FileOrigin origin,
	QSize size,
	Fn<void()> repaint)
: _media(media)
, _size(size)
, _repaint(std::move(repaint)) {
	Expects(_media->owner()->sticker()
		&& _media->owner()->sticker()->isAnimated());
	_media->automaticLoad(
		origin ? std::move(origin) : _media->owner()->stickerSetOrigin(),
		nullptr);
}

StickerAnimation::~StickerAnimation() = default;

QImage StickerAnimation::nextFrame() {
	if (!_player && _media->loaded()) {
		createPlayer();
	}
	if (!_player || !_player->ready()) {
		return {};
	}
	auto frame = _player->frame(_size, {}, false, crl::now(), false);
	if (frame.image.isNull()) {
		return {};
	}
	_frameNeedsMark = true;
	const auto cacheKey = frame.image.cacheKey();
	if (_frameCacheKey == cacheKey) {
		return {};
	}
	_frameCacheKey = cacheKey;
	return std::move(frame.image);
}

void StickerAnimation::markFrameShown() {
	if (_frameNeedsMark) {
		_frameNeedsMark = !_player->markFrameShown();
	}
}

void StickerAnimation::createPlayer() {
	const auto document = _media->owner();
	if (document->sticker()->isLottie()) {
		_player = std::make_unique<HistoryView::LottiePlayer>(
			ChatHelpers::LottiePlayerFromDocument(
				_media,
				nullptr,
				ChatHelpers::StickerLottieSize::MessageHistory,
				_size * style::DevicePixelRatio(),
				Lottie::Quality::High));
	} else {
		_player = std::make_unique<HistoryView::WebmPlayer>(
			document->location(),
			_media->bytes(),
			_size);
	}
	_player->setRepaintCallback(std::move(_repaint));
}

} // namespace Media::View
