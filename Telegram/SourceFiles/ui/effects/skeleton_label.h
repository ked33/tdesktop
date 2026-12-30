#pragma once

#include "base/event_filter.h"
#include "ui/effects/animations.h"

namespace Ui {
class FlatLabel;
} // namespace Ui

namespace Ui::Skeleton {

class Label final {
public:
	explicit Label(not_null<FlatLabel*> label);

	void start();
	void stop();
	[[nodiscard]] bool active() const;

private:
	void recompute();
	base::EventFilterResult paint();

	const not_null<FlatLabel*> _label;
	Ui::Animations::Basic _animation;
	std::vector<int> _lineWidths;
	bool _active = false;
	rpl::lifetime _lifetime;

};

} // namespace Ui::Skeleton
