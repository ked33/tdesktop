#pragma once

namespace Ui {
class Show;
class GenericBox;
} // namespace Ui

namespace TTLMenu {

struct Args {
	std::shared_ptr<Ui::Show> show;
	TimeId startTtl = 0;
	rpl::producer<TextWithEntities> about;
	Fn<void(TimeId, Fn<void()>)> callback;
	bool hideDisable = false;
};

void TTLBox(not_null<Ui::GenericBox*> box, Args args);

} // namespace TTLMenu
