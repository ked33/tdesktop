/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "storage/storage_recent_hashtags.h"

#include "ui/text/text_entity.h"

#include <QtCore/QRegularExpression>

#include <iterator>
#include <vector>

namespace Storage {

bool RecentWriteHashtags::RankCompare::operator()(
		const Rank &a,
		const Rank &b) const {
	if (a.count != b.count) {
		return a.count > b.count;
	} else if (a.lastUse != b.lastUse) {
		return a.lastUse > b.lastUse;
	}
	return a.tag < b.tag;
}

void RecentWriteHashtags::load(const List &recent) {
	_data.clear();
	_data.reserve(recent.size());
	_order.clear();
	_sequence = quint64(recent.size());
	for (auto i = 0; i != recent.size(); ++i) {
		if (_data.contains(recent[i].first)) {
			continue;
		}
		const auto rank = _order.emplace_hint(
			_order.end(),
			Rank{
				recent[i].second,
				quint64(recent.size() - i),
				recent[i].first });
		_data.insert(
			recent[i].first,
			{ recent[i].second, quint64(recent.size() - i), rank });
	}
	_view = recent;
	_viewDirty = false;
}

void RecentWriteHashtags::add(const QString &tag, int limit) {
	if (limit < 1) {
		_data.clear();
		_order.clear();
		_viewDirty = true;
		return;
	}
	auto i = _data.find(tag);
	if (i == _data.end()) {
		const auto sequence = ++_sequence;
		const auto rank = _order.emplace(Rank{ 1, sequence, tag }).first;
		_data.insert(tag, { 1, sequence, rank });
	} else {
		_order.erase(i->rank);
		++i->count;
		if (i->count > 0x4000) {
			auto previous = std::vector<QString>();
			previous.reserve(_order.size());
			for (const auto &item : _order) {
				previous.push_back(item.tag);
			}
			const auto sequence = ++_sequence;
			for (auto j = _data.begin(); j != _data.end(); ++j) {
				if (j->count > 1) {
					j->count /= 2;
				}
			}
			i = _data.find(tag);
			i->lastUse = sequence;
			_order.clear();
			i->rank = _order.emplace(Rank{
				i->count,
				i->lastUse,
				tag }).first;
			auto lastUse = sequence;
			for (const auto &previousTag : previous) {
				auto j = _data.find(previousTag);
				--lastUse;
				j->lastUse = lastUse;
				j->rank = _order.emplace(Rank{
					j->count,
					j->lastUse,
					j.key() }).first;
			}
		} else {
			i->lastUse = ++_sequence;
			i->rank = _order.emplace(Rank{
				i->count,
				i->lastUse,
				tag }).first;
		}
	}
	_viewDirty = true;
	trim(limit);
}

bool RecentWriteHashtags::addFromText(const QString &text, int limit) {
	auto found = false;
	auto match = QRegularExpressionMatch();
	for (auto from = 0, till = 0
		; (match = TextUtilities::RegExpHashtag(false).match(text, from)).hasMatch()
		; from = till) {
		from = match.capturedStart();
		till = match.capturedEnd();
		if (!match.capturedView(1).isEmpty()) {
			++from;
		}
		if (!match.capturedView(2).isEmpty()) {
			--till;
		}
		const auto tag = text.mid(from + 1, till - from - 1);
		if (TextUtilities::RegExpHashtagExclude().match(tag).hasMatch()) {
			continue;
		}
		found = true;
		add(tag, limit);
	}
	return found;
}

bool RecentWriteHashtags::setLimit(int limit) {
	if (limit < 1) {
		const auto changed = !_order.empty();
		_data.clear();
		_order.clear();
		_view.clear();
		_viewDirty = false;
		return changed;
	}
	if (int(_order.size()) <= limit) {
		return false;
	}
	trim(limit);
	_viewDirty = true;
	return true;
}

bool RecentWriteHashtags::remove(const QString &tag) {
	const auto i = _data.find(tag);
	if (i == _data.end()) {
		return false;
	}
	_order.erase(i->rank);
	_data.erase(i);
	_viewDirty = true;
	return true;
}

bool RecentWriteHashtags::isEmpty() const {
	return _order.empty();
}

const RecentWriteHashtags::List &RecentWriteHashtags::list() {
	if (_viewDirty) {
		_view.clear();
		_view.reserve(int(_order.size()));
		for (const auto &item : _order) {
			_view.push_back({ item.tag, item.count });
		}
		_viewDirty = false;
	}
	return _view;
}

void RecentWriteHashtags::trim(int limit) {
	while (int(_order.size()) > limit) {
		const auto i = std::prev(_order.end());
		_data.remove(i->tag);
		_order.erase(i);
	}
}

} // namespace Storage
