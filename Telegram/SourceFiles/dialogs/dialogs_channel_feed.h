#pragma once

namespace Window {
class SessionController;
}

namespace ChannelFeedUi {

void Show(not_null<Window::SessionController*> controller);
void ShowSettings(not_null<Window::SessionController*> controller);

}
