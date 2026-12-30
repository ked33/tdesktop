#pragma once

class UserData;

struct PreparedServiceText;

[[nodiscard]] PreparedServiceText PrepareBotInviteText(
	not_null<UserData*> inviter,
	bool fromBot,
	TextWithEntities fromLinkText,
	ClickHandlerPtr fromLink);
