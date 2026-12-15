/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/widgets/buttons.h"

class ChannelData;
class PeerData;

namespace Window {
class SessionController;
} // namespace Window

namespace HistoryView {

class ChannelBarButton final : public Ui::FlatButton {
public:
	ChannelBarButton(
		QWidget *parent,
		const QString &text,
		const style::FlatButton &st);

	void setChannel(not_null<ChannelData*> channel);

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	const style::FlatButton &_st;
	rpl::lifetime _labelLifetime;
	QString _label;

};

[[nodiscard]] bool IsJoinedReadOnlyChannel(PeerData *peer);
void JoinChannel(
	not_null<Window::SessionController*> controller,
	not_null<ChannelData*> channel);

} // namespace HistoryView
