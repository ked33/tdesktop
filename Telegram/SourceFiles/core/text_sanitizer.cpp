/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "core/text_sanitizer.h"

#include "ui/text/text_entity.h"

#include <QtCore/QRegularExpression>

#include <algorithm>
#include <iterator>
#include <vector>

namespace Core {
namespace {

[[nodiscard]] const QRegularExpression &ZalgoPattern() {
	static const auto result = QRegularExpression(
		u"\\p{Mn}{3,}|[\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}"
		"\\x{200E}\\x{200F}\\x{061C}]"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

} // namespace

void FilterZalgo(QString &text) {
	text.remove(ZalgoPattern());
}

void FilterZalgo(TextWithEntities &text) {
	auto matches = ZalgoPattern().globalMatch(text.text);
	if (!matches.hasNext()) {
		return;
	}

	struct RemovedRange {
		int from = 0;
		int till = 0;
		int removedBefore = 0;
	};
	auto ranges = std::vector<RemovedRange>();
	auto removed = 0;
	while (matches.hasNext()) {
		const auto match = matches.next();
		const auto from = int(match.capturedStart());
		const auto till = int(match.capturedEnd());
		ranges.push_back({ from, till, removed });
		removed += till - from;
	}

	const auto size = int(text.text.size());
	auto filtered = QString();
	filtered.reserve(size - removed);
	auto cursor = 0;
	for (const auto &range : ranges) {
		filtered.append(text.text.constData() + cursor, range.from - cursor);
		cursor = range.till;
	}
	filtered.append(text.text.constData() + cursor, size - cursor);

	const auto remap = [&](int position) {
		position = std::clamp(position, 0, size);
		const auto i = std::lower_bound(
			ranges.begin(),
			ranges.end(),
			position,
			[](const RemovedRange &range, int value) {
				return range.from < value;
			});
		if (i == ranges.begin()) {
			return position;
		}
		const auto &range = *std::prev(i);
		return position - range.removedBefore
			- std::clamp(position - range.from, 0, range.till - range.from);
	};
	auto entities = EntitiesInText();
	entities.reserve(text.entities.size());
	for (const auto &entity : text.entities) {
		const auto from = std::clamp(entity.offset(), 0, size);
		const auto till = std::clamp(
			entity.offset() + entity.length(),
			from,
			size);
		const auto mappedFrom = remap(from);
		const auto length = remap(till) - mappedFrom;
		if (length > 0) {
			entities.push_back(EntityInText(
				entity.type(),
				mappedFrom,
				length,
				entity.data()));
		}
	}
	text.text = std::move(filtered);
	text.entities = std::move(entities);
}

} // namespace Core
