/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtGui/QImage>
#include <memory>

namespace Data {
class DocumentMedia;
struct FileOrigin;
} // namespace Data

namespace HistoryView {
class StickerPlayer;
} // namespace HistoryView

namespace Media::View {

class StickerAnimation final {
public:
	StickerAnimation(
		not_null<Data::DocumentMedia*> media,
		Data::FileOrigin origin,
		QSize size,
		Fn<void()> repaint);
	~StickerAnimation();

	[[nodiscard]] QImage nextFrame();
	void markFrameShown();

private:
	void createPlayer();

	const not_null<Data::DocumentMedia*> _media;
	const QSize _size;
	std::unique_ptr<HistoryView::StickerPlayer> _player;
	Fn<void()> _repaint;
	qint64 _frameCacheKey = 0;
	bool _frameNeedsMark = false;

};

} // namespace Media::View
