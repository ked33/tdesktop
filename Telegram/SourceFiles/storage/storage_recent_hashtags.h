/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QString>

#include <set>

namespace Storage {

class RecentWriteHashtags final {
public:
	using List = QList<QPair<QString, ushort>>;

	void load(const List &recent);
	void add(const QString &tag, int limit);
	[[nodiscard]] bool addFromText(const QString &text, int limit);
	[[nodiscard]] bool setLimit(int limit);
	[[nodiscard]] bool remove(const QString &tag);
	[[nodiscard]] bool isEmpty() const;
	[[nodiscard]] const List &list();

private:
	struct Rank {
		ushort count = 0;
		quint64 lastUse = 0;
		QString tag;
	};
	struct RankCompare {
		bool operator()(const Rank &a, const Rank &b) const;
	};
	using Order = std::set<Rank, RankCompare>;
	struct Data {
		ushort count = 0;
		quint64 lastUse = 0;
		Order::iterator rank;
	};

	void trim(int limit);

	QHash<QString, Data> _data;
	Order _order;
	List _view;
	quint64 _sequence = 0;
	bool _viewDirty = true;

};

} // namespace Storage
