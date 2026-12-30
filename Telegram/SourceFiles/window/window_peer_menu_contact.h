#pragma once

class UserData;

namespace Data {
struct SharedContact;
} // namespace Data

namespace Window {

class SessionNavigation;

void PeerMenuShareContactBox(
	not_null<Window::SessionNavigation*> navigation,
	not_null<UserData*> user);
void PeerMenuShareContactBox(
	not_null<Window::SessionNavigation*> navigation,
	const Data::SharedContact &contact,
	Fn<void()> submitted = nullptr);
} // namespace Window
