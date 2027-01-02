#include "history/view/history_view_sender_online.h"
#include "core/chat_options.h"
#include "ui/rp_widget.h"

#include "base/unixtime.h"
#include "data/data_changes.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "ui/painter.h"
#include "styles/style_chat.h"
#include "styles/style_dialogs.h"

namespace HistoryView {

void SenderOnline::Bind(
		std::unique_ptr<SenderOnline> &slot,
		not_null<Ui::RpWidget*> widget,
		not_null<Main::Session*> session,
		Fn<void(PeerData*)> repaint) {
	EnhancedSettings::ChatOptionValue(
		EnhancedSettings::ChatOption::Online
	) | rpl::on_next([=, &slot](bool enabled) {
		slot = enabled ? std::make_unique<SenderOnline>(session, repaint) : nullptr;
		if (widget->isVisible()) {
			repaint(nullptr);
		}
	}, widget->lifetime());
}

void SenderOnline::Repaint(not_null<Ui::RpWidget*> widget, int top, int width) {
	widget->update(style::rtlrect(
		st::historyPhotoLeft,
		top,
		st::msgPhotoSize,
		st::msgPhotoSize,
		width));
}

SenderOnline::SenderOnline(
	not_null<Main::Session*> session,
	Fn<void(PeerData*)> repaint)
: _expiry([=] {
	_expires = 0;
	repaint(nullptr);
}) {
	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::OnlineStatus
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		repaint(update.peer);
	}, _lifetime);
}

void SenderOnline::paint(
		QPainter &p,
		not_null<PeerData*> from,
		int top,
		int width) {
	const auto user = from->asUser();
	if (!user || user->isSelf() || user->isBot() || user->isServiceUser()) {
		return;
	}
	const auto now = base::unixtime::now();
	const auto till = user->lastseen().onlineTill();
	if (till <= now) {
		return;
	}
	if (!_expires || till < _expires) {
		_expires = till;
		_expiry.callOnce((till - now) * crl::time(1000), Qt::PreciseTimer);
	}
	const auto size = st::dialogsOnlineBadgeSize;
	const auto skip = st::dialogsOnlineBadgeSkip;
	const auto rect = style::rtlrect(
		st::historyPhotoLeft + st::msgPhotoSize - size - skip.x(),
		top + st::msgPhotoSize - size - skip.y(),
		size,
		size,
		width);
	p.save();
	auto hq = PainterHighQualityEnabler(p);
	auto pen = QPen(st::windowBg);
	pen.setWidthF(st::dialogsOnlineBadgeStroke);
	p.setPen(pen);
	p.setBrush(st::dialogsOnlineBadgeFg);
	p.drawEllipse(QRectF(rect));
	p.restore();
}

} // namespace HistoryView
