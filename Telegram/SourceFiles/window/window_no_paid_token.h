#pragma once

class PeerData;

namespace Window {

class SessionNavigation;

void ApplyNoPaidToken(
	not_null<SessionNavigation*> navigation,
	not_null<PeerData*> peer,
	const QString &token,
	Fn<void()> open);

} // namespace Window
