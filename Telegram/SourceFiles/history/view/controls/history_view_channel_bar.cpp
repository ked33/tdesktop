/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_channel_bar.h"

#include "apiwrap.h"
#include "data/data_channel.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/toast/toast.h"
#include "window/window_session_controller.h"

#include <QtGui/QPainter>
#include <QtGui/QTextOption>

#include "styles/style_chat_helpers.h"
#include "styles/style_widgets.h"

namespace HistoryView {

ChannelBarButton::ChannelBarButton(
	QWidget *parent,
	const QString &text,
	const style::FlatButton &st)
: FlatButton(parent, text, st)
, _st(st) {
}

void ChannelBarButton::setChannel(not_null<ChannelData*> channel) {
	if (channel->isBroadcast()) {
		if (!_labelLifetime) {
			_labelLifetime = tr::lng_channel_add_to_chats(
				tr::upper
			) | rpl::on_next([=](const QString &label) {
				_label = label;
				setText(label);
			});
		}
	} else {
		_labelLifetime.destroy();
		_label.clear();
		setText((channel->requestToJoin() && !channel->amCreator())
			? tr::lng_profile_apply_to_join_group(tr::now, tr::upper)
			: tr::lng_profile_join_group(tr::now, tr::upper));
	}
}

void ChannelBarButton::paintEvent(QPaintEvent *e) {
	if (_label.isEmpty()) {
		FlatButton::paintEvent(e);
		return;
	}
	auto p = QPainter(this);
	const auto over = isOver();
	const auto inner = QRect(0, height() - _st.height, width(), _st.height);
	p.fillRect(inner, over ? _st.overBgColor : _st.bgColor);
	paintRipple(p, 0, 0);

	const auto &font = (over ? _st.overFont : _st.font);
	p.setFont(font);
	p.setRenderHint(QPainter::TextAntialiasing);
	const auto &icon = st::historyChannelBarChatsAddIcon;
	const auto edge = childrenRect().isEmpty()
		? 0
		: std::max(st::historyGiftToChannel.width, st::historyDirectMessage.width);
	const auto available = std::max(width() - 2 * edge, 0);
	const auto skip = icon.width() + st::historyChannelBarBellSkip;
	const auto full = font->width(_label);
	const auto leading = (full + skip <= available) ? skip : 0;
	const auto label = (full <= available)
		? _label
		: font->elided(_label, available);
	const auto labelWidth = (full <= available) ? full : font->width(label);
	const auto left = (width() - leading - labelWidth) / 2;
	if (leading) {
		icon.paint(
			p,
			left,
			inner.y() + (_st.height - icon.height()) / 2,
			width());
	}
	p.setPen(st::historyChannelBarFg);
	auto option = QTextOption(style::al_top);
	option.setWrapMode(QTextOption::NoWrap);
	p.drawText(
		style::rtlrect(
			left + leading,
			inner.y() + _st.textTop,
			labelWidth,
			_st.height - _st.textTop,
			width()),
		label,
		option);
}

bool IsJoinedReadOnlyChannel(PeerData *peer) {
	const auto channel = peer ? peer->asBroadcast() : nullptr;
	return channel && channel->amIn() && !channel->canPostMessages();
}

void JoinChannel(
		not_null<Window::SessionController*> controller,
		not_null<ChannelData*> channel) {
	if (!channel->isBroadcast()) {
		channel->session().api().joinChannel(channel);
	} else if (channel->isForbidden()) {
		controller->showToast(tr::lng_channel_not_accessible(tr::now));
	} else if (!channel->amIn()) {
		channel->session().api().joinChannel(
			channel,
			ApiWrap::JoinChannelMode::Chats,
			crl::guard(controller, [=] {
				if (controller->activeChatCurrent().peer() == channel.get()) {
					controller->showToast({
						.text = tr::lng_channel_added_to_chats_toast(
							tr::now,
							tr::rich),
						.icon = &st::historyChannelBarChatsToastIcon,
						.attach = RectPart::Bottom,
					});
				}
			}));
	}
}

} // namespace HistoryView
