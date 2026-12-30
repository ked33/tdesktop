#pragma once

#include "base/timer.h"

namespace Dialogs {

class ListViews final {
public:
	using Send = Fn<void(FullMsgId id, TimeId start, crl::time duration)>;

	ListViews(Fn<std::vector<FullMsgId>()> rows, Send send);

	void setShown(bool shown);
	void moved();

private:
	void start();
	void collect();
	void finish();

	const Fn<std::vector<FullMsgId>()> _rows;
	const Send _send;
	base::Timer _timer;
	base::Timer _cap;
	bool _shown = false;
	crl::time _start = 0;
	TimeId _startTime = 0;
	std::vector<FullMsgId> _collected;

};

} // namespace Dialogs
