#pragma once

class UserData;

namespace Main {
class SessionShow;
} // namespace Main

[[nodiscard]] bool CanInviteToBot(not_null<UserData*> bot);

void ShowInviteToBotBox(
	std::shared_ptr<Main::SessionShow> show,
	not_null<UserData*> bot);
