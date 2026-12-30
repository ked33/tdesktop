#include "media/view/media_view_overlay_widget.h"

namespace Media::View {

void OverlayWidget::restartAtSeekPosition(crl::time position) {
	if (streamedDocumentLoadFailed()) {
		restartFailedStreamingAt(position);
	} else {
		startStreamingAt(position);
	}
}

void OverlayWidget::restartFailedStreamingAt(crl::time position) {
	const auto wasFullScreen = _fullScreenVideo;
	_streamingStartPaused = false;
	clearStreaming(false);
	if (!canInitStreaming() || !prepareStreaming()) {
		redisplayContent();
	} else {
		startStreamingAt(position);
		restoreReplacedStreaming(wasFullScreen);
	}
}

} // namespace Media::View
