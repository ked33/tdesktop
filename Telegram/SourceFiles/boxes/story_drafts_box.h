#pragma once

#include "base/basic_types.h"

class PeerData;

namespace Window {
class SessionController;
} // namespace Window

struct StoryDraftsBoxArgs {
	PeerData *peer = nullptr;
	Fn<void(Fn<void()> close)> chooseMedia;
};

void ShowStoryDraftsBox(
	not_null<Window::SessionController*> controller,
	StoryDraftsBoxArgs args = {});
