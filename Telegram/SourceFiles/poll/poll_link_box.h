#pragma once

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Poll {

void AddPollOptionLinkBox(
	not_null<Ui::GenericBox*> box,
	const QString &initial,
	Fn<void(QString)> callback);

} // namespace Poll
