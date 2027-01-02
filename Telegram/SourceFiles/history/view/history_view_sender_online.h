#pragma once

#include "base/timer.h"
#include "rpl/lifetime.h"

class QPainter;
class PeerData;

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Main {
class Session;
} // namespace Main

namespace HistoryView {

class SenderOnline final {
public:
	static void Bind(
		std::unique_ptr<SenderOnline> &slot,
		not_null<Ui::RpWidget*> widget,
		not_null<Main::Session*> session,
		Fn<void(PeerData*)> repaint);
	static void Repaint(not_null<Ui::RpWidget*> widget, int top, int width);

	SenderOnline(
		not_null<Main::Session*> session,
		Fn<void(PeerData*)> repaint);

	void paint(QPainter &p, not_null<PeerData*> from, int top, int width);

private:
	base::Timer _expiry;
	TimeId _expires = 0;
	rpl::lifetime _lifetime;

};

} // namespace HistoryView
