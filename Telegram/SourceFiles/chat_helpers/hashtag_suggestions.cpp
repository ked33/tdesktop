#include "chat_helpers/hashtag_suggestions.h"

#include <QtGui/QFontMetricsF>
#include <QtGui/QPainter>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCursor>
#include <QtGui/QTextLayout>

#include <algorithm>
#include <cmath>

namespace ChatHelpers {
namespace {

constexpr auto kMaxHashtagLength = 64;
constexpr auto kMaxHashtagSuggestions = 1000;
constexpr auto kIndexedPrefixLength = 8;

quint64 HashtagGramHash(const QString &text, int offset, int length) {
	auto hash = quint64(14695981039346656037ULL);
	hash ^= quint64(length);
	hash *= quint64(1099511628211ULL);
	for (auto i = offset; i != offset + length; ++i) {
		hash ^= text.at(i).unicode();
		hash *= quint64(1099511628211ULL);
	}
	return hash;
}

bool IsHashtagCharacter(char32_t ch) {
	const auto category = QChar::category(ch);
	return QChar::isLetterOrNumber(ch)
		|| ch == '_'
		|| category == QChar::Mark_NonSpacing
		|| category == QChar::Mark_SpacingCombining
		|| category == QChar::Mark_Enclosing;
}

int PreviousCharacter(const QString &text, int position) {
	return (position > 1
		&& text[position - 1].isLowSurrogate()
		&& text[position - 2].isHighSurrogate())
		? position - 2
		: position - 1;
}

char32_t CharacterAt(const QString &text, int position) {
	const auto ch = text[position];
	return (ch.isHighSurrogate()
		&& position + 1 < text.size()
		&& text[position + 1].isLowSurrogate())
		? QChar::surrogateToUcs4(ch, text[position + 1])
		: ch.unicode();
}

} // namespace

std::optional<HashtagCompletion> FindHashtagCompletion(
		const QTextCursor &cursor) {
	if (cursor.isNull() || cursor.hasSelection()) {
		return {};
	}
	const auto block = cursor.block();
	const auto text = block.text();
	const auto position = cursor.positionInBlock();
	if (!position
		|| (position < text.size() && text[position].isLowSurrogate())) {
		return {};
	}
	auto from = position;
	while (from > 0) {
		const auto previous = PreviousCharacter(text, from);
		if (!IsHashtagCharacter(CharacterAt(text, previous))) {
			break;
		}
		from = previous;
		if (position - from > kMaxHashtagLength) {
			return {};
		}
	}
	if (!from || text[from - 1] != '#') {
		return {};
	}
	--from;
	if (from && IsHashtagCharacter(
			CharacterAt(text, PreviousCharacter(text, from)))) {
		return {};
	}
	auto till = position;
	while (till < text.size() && IsHashtagCharacter(CharacterAt(text, till))) {
		till += text[till].isHighSurrogate() ? 2 : 1;
		if (till - from > kMaxHashtagLength + 1) {
			return {};
		}
	}
	return HashtagCompletion{
		text.mid(from, till - from),
		block.position() + from,
		block.position() + till,
	};
}

bool CompleteHashtag(QTextCursor &cursor, const QString &tag) {
	const auto range = FindHashtagCompletion(cursor);
	if (!range || tag.size() < 2 || tag.front() != '#') {
		return false;
	}
	cursor.beginEditBlock();
	cursor.setPosition(range->from);
	cursor.setPosition(range->till, QTextCursor::KeepAnchor);
	cursor.insertText(tag);
	cursor.endEditBlock();
	return true;
}

HashtagSuggestions::HashtagSuggestions(Normalize normalize)
: _normalize(normalize) {
}

void HashtagSuggestions::invalidate() {
	_dirty = true;
}

QString HashtagSuggestions::normalize(const QString &text) const {
	return _normalize ? _normalize(text) : text;
}

HashtagSuggestions::Entry HashtagSuggestions::prepare(
		const QString &tag) const {
	auto result = Entry{ tag, normalize(tag.toCaseFolded()), {} };
	if (result.key.size() == tag.size()) {
		return result;
	}
	result.spans.reserve(result.key.size());
	result.key.clear();
	for (auto i = 0; i < tag.size();) {
		const auto length = (tag.at(i).isHighSurrogate()
			&& i + 1 < tag.size()
			&& tag.at(i + 1).isLowSurrogate()) ? 2 : 1;
		const auto end = i + length;
		const auto piece = normalize(tag.mid(i, length).toCaseFolded());
		if (piece.isEmpty() && !result.spans.empty()) {
			result.spans.back().end = end;
		}
		result.key += piece;
		for (auto j = 0; j < piece.size(); ++j) {
			result.spans.push_back({ i, end });
		}
		i = end;
	}
	return result;
}

HashtagMatch HashtagSuggestions::match(
		const Entry &entry,
		int offset,
		int length) const {
	if (!length || entry.spans.empty()) {
		return { entry.tag, offset, length };
	}
	const auto start = entry.spans[offset].offset;
	return {
		entry.tag,
		start,
		entry.spans[offset + length - 1].end - start,
	};
}

const HashtagMatches &HashtagSuggestions::filter(
		const QList<QPair<QString, ushort>> &tags,
		const QString &query,
		int limit) {
	const auto normalized = normalize(query.toCaseFolded());
	limit = std::clamp(limit, 0, kMaxHashtagSuggestions);
	if (!_dirty && _filtered && normalized == _query && limit == _limit) {
		return _matches;
	}
	_filtered = true;
	_query = normalized;
	_limit = limit;
	_matches.clear();
	_prefix.clear();
	_infix.clear();
	if (!limit) {
		return _matches;
	}
	if (_dirty) {
		_entries.clear();
		_entries.reserve(tags.size());
		_index.clear();
		_index.reserve(tags.size());
		_prefixIndex.clear();
		_prefixIndex.reserve(tags.size());
		for (const auto &item : tags) {
			_entries.push_back(prepare(item.first));
		}
		for (auto i = 0; i != int(_entries.size()); ++i) {
			const auto &key = _entries[i].key;
			for (auto length = 4;
				length <= std::min(kIndexedPrefixLength, int(key.size()));
				++length) {
				_prefixIndex[HashtagGramHash(key, 0, length)].push_back(
					quint32(i));
			}
			for (auto length = 1; length <= 3; length += 2) {
				if (length > key.size()) {
					break;
				}
				for (auto offset = 0; offset + length <= key.size(); ++offset) {
					auto &entry = _index[HashtagGramHash(
						key,
						offset,
						length)];
					if (entry.lastTag != quint32(i)) {
						entry.tags.push_back(quint32(i));
						entry.lastTag = quint32(i);
					}
				}
			}
		}
		_dirty = false;
	}
	const auto size = std::min(limit, int(_entries.size()));
	_matches.reserve(size);
	if (!_query.isEmpty()) {
		_prefix.reserve(size);
		_infix.reserve(size);
	}
	if (_query.isEmpty()) {
		for (auto i = 0; i != size; ++i) {
			_matches.push_back(match(_entries[i], 0, 0));
		}
		return _matches;
	}
	const auto prefixSize = std::min(
		kIndexedPrefixLength,
		int(_query.size()));
	auto prefixCandidates = static_cast<const QVector<quint32>*>(nullptr);
	if (prefixSize <= 3) {
		const auto prefixGramSize = (prefixSize == 2) ? 1 : prefixSize;
		for (auto offset = 0;
			offset + prefixGramSize <= prefixSize;
			++offset) {
			const auto prefix = _index.constFind(HashtagGramHash(
				_query,
				offset,
				prefixGramSize));
			if (prefix == _index.cend()) {
				prefixCandidates = nullptr;
				break;
			} else if (!prefixCandidates
				|| prefix->tags.size() < prefixCandidates->size()) {
				prefixCandidates = &prefix->tags;
			}
		}
	} else {
		const auto prefix = _prefixIndex.constFind(HashtagGramHash(
			_query,
			0,
			prefixSize));
		if (prefix != _prefixIndex.cend()) {
			prefixCandidates = &prefix.value();
		}
	}
	if (prefixCandidates) {
		for (const auto i : *prefixCandidates) {
			const auto &entry = _entries[i];
			if (entry.key.startsWith(_query, Qt::CaseSensitive)
				&& entry.key.size() != _query.size()) {
				_prefix.push_back(match(entry, 0, int(_query.size())));
				if (_prefix.size() == limit) {
					_matches = _prefix;
					return _matches;
				}
			}
		}
	}
	auto candidates = static_cast<const IndexEntry*>(nullptr);
	const auto gramSize = (std::min(3, int(_query.size())) == 2)
		? 1
		: std::min(3, int(_query.size()));
	for (auto offset = 0; offset + gramSize <= _query.size(); ++offset) {
		const auto i = _index.constFind(HashtagGramHash(
			_query,
			offset,
			gramSize));
		if (i == _index.cend()) {
			_matches = _prefix;
			return _matches;
		} else if (!candidates || i->tags.size() < candidates->tags.size()) {
			candidates = &i.value();
		}
	}
	for (const auto i : candidates->tags) {
		const auto &entry = _entries[i];
		const auto offset = int(entry.key.indexOf(
			_query,
			0,
			Qt::CaseSensitive));
		if (offset < 0 || entry.key.size() == _query.size()) {
			continue;
		} else if (offset > 0 && _infix.size() < limit - _prefix.size()) {
			_infix.push_back(match(entry, offset, int(_query.size())));
			if (_infix.size() == limit - _prefix.size()) {
				break;
			}
		}
	}
	_matches.reserve(_prefix.size() + _infix.size());
	for (const auto &match : _prefix) {
		_matches.push_back(match);
	}
	for (const auto &match : _infix) {
		_matches.push_back(match);
	}
	return _matches;
}

int PaintHashtagMatch(
		QPainter &p,
		const QFont &font,
		const HashtagMatch &match,
		QPoint baseline,
		int width,
		const QColor &normal,
		const QColor &active) {
	if (width <= 0) {
		return 0;
	}
	const auto text = QChar('#') + match.tag;
	const auto metrics = QFontMetricsF(font, p.device());
	const auto elided = metrics.elidedText(text, Qt::ElideRight, width);
	auto preserved = 0;
	while (preserved < text.size()
		&& preserved < elided.size()
		&& text.at(preserved) == elided.at(preserved)) {
		++preserved;
	}
	const auto start = match.offset ? match.offset + 1 : 0;
	const auto end = std::min(match.offset + match.length + 1, preserved);
	auto layout = QTextLayout(elided, font, p.device());
	auto options = QTextOption();
	options.setWrapMode(QTextOption::NoWrap);
	layout.setTextOption(options);
	if (match.length && end > start) {
		auto range = QTextLayout::FormatRange();
		range.start = start;
		range.length = end - start;
		range.format.setForeground(active);
		layout.setFormats({ range });
	}
	layout.beginLayout();
	auto line = layout.createLine();
	if (line.isValid()) {
		line.setLineWidth(width);
	}
	layout.endLayout();
	if (!line.isValid()) {
		return 0;
	}
	p.setPen(normal);
	layout.draw(&p, QPointF(baseline.x(), baseline.y() - line.ascent()));
	return int(std::ceil(line.horizontalAdvance()));
}

} // namespace ChatHelpers
