#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace HistoryView {

void OpenTimedVideo(
	not_null<Window::SessionController*> controller,
	FullMsgId itemId,
	bool showDrawButton,
	TimeId timestamp);

} // namespace HistoryView
