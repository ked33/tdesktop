#pragma once

class ChannelData;

namespace Window {
class SessionNavigation;
} // namespace Window

void ShowManageCommunityBox(
	not_null<Window::SessionNavigation*> navigation,
	not_null<ChannelData*> community);
