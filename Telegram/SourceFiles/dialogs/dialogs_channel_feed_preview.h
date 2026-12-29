#pragma once

#include "api/api_channel_feed_model.h"

namespace Window {
class SessionController;
}

namespace ChannelFeedUi {

void ShowPreviewInput(not_null<Window::SessionController*> controller);
void ShowNativePreview(
	not_null<Window::SessionController*> controller,
	Api::FeedSource source,
	Data::MessagePosition position,
	int message);
void AddPreview(
	not_null<Window::SessionController*> controller,
	PeerId id);
void ShowWebPreview(
	not_null<Window::SessionController*> controller,
	Api::FeedAddress address);

}
