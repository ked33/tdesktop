#pragma once

#include "base/flat_map.h"
#include "base/timer.h"
#include "data/data_msg_id.h"
#include "rpl/event_stream.h"

class History;

namespace Data {

class Session;

class LocalChats final {
public:
	static constexpr auto kLimit = 100;

	explicit LocalChats(not_null<Session*> owner);
	void start();

	[[nodiscard]] int pinIndex(PeerId id) const;
	[[nodiscard]] const std::vector<PeerId> &pins() const;
	[[nodiscard]] rpl::producer<> pinsValue() const;
	[[nodiscard]] bool canPin(not_null<History*> history) const;
	[[nodiscard]] bool pin(PeerId id);
	void unpin(PeerId id);
	void clearPins();

	struct Position {
		PeerId peer;
		MsgId msg;
		TimeId date = 0;
		int shift = 0;
	};
	void rememberScrollTop(not_null<History*> history, bool bottom);
	void remember(
		not_null<History*> history,
		MsgId msg,
		TimeId date = 0,
		int shift = 0);
	void flush();
	[[nodiscard]] Position restore(not_null<History*> history) const;

private:
	void savePins();
	void refreshPins();

	const not_null<Session*> _owner;
	std::vector<PeerId> _pins;
	base::flat_map<PeerId, int> _indices;
	rpl::event_stream<> _changes;
	std::vector<Position> _positions;
	base::Timer _save;
	rpl::lifetime _lifetime;

};

} // namespace Data
