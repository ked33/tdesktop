/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_merge_album_helpers.h"

#include "base/assertion.h"
#include "ui/text/text_utilities.h"

#include <QtCore/QStringList>
#include <QtCore/QTextBoundaryFinder>

#include <algorithm>
#include <map>
#include <set>

namespace Api {
namespace {

[[nodiscard]] bool IsSpace(QChar ch) {
	return ch.isSpace() || ch == u'\u200B' || ch == u'\uFEFF';
}

[[nodiscard]] bool IsExtra(EntityType type) {
	return type == EntityType::Url
		|| type == EntityType::CustomUrl
		|| type == EntityType::Hashtag
		|| type == EntityType::Mention;
}

[[nodiscard]] TextWithEntities WithTokens(const TextWithEntities &text) {
	auto result = TextWithEntities::Simple(text.text);
	for (const auto &entity : text.entities) {
		if (entity.validForText(text.text.size())
			&& (IsExtra(entity.type())
				|| entity.type() == EntityType::Email
				|| entity.type() == EntityType::MentionName)) {
			result.entities.push_back(entity);
		}
	}
	const auto parsed = TextUtilities::ParseEntities(
		text.text,
		TextParseLinks | TextParseMentions | TextParseHashtags);
	if (result.entities.empty()) {
		return parsed;
	}
	const auto byOffset = [](const EntityInText &a, const EntityInText &b) {
		return a.offset() < b.offset();
	};
	std::stable_sort(result.entities.begin(), result.entities.end(), byOffset);
	auto i = 0;
	const auto original = int(result.entities.size());
	for (const auto &entity : parsed.entities) {
		while (i < original) {
			const auto &next = result.entities[i];
			if (next.offset() + next.length() > entity.offset()) {
				break;
			}
			++i;
		}
		if (i == original
			|| result.entities[i].offset() >= entity.offset() + entity.length()) {
			result.entities.push_back(entity);
		}
	}
	if (result.entities.size() != original) {
		std::stable_sort(result.entities.begin(), result.entities.end(), byOffset);
	}
	return result;
}

[[nodiscard]] QString UrlKey(const QString &url) {
	auto end = 0;
	while (end < url.size() && url[end].isLetter()) {
		++end;
	}
	if (url.mid(end, 3) == u"://"_q) {
		end += 3;
	} else if (end < url.size() && url[end] == u':') {
		return url;
	} else {
		end = 0;
	}
	while (end < url.size()
		&& url[end] != u'/'
		&& url[end] != u'?'
		&& url[end] != u'#') {
		if (url[end] == u'@') {
			return url;
		}
		++end;
	}
	return url.left(end).toLower() + url.mid(end);
}

[[nodiscard]] QString PlainKey(QString text) {
	text.remove(u'\u200B').remove(u'\uFEFF');
	for (auto &ch : text) {
		if (ch >= u'A' && ch <= u'Z') {
			ch = ch.toLower();
		}
	}
	auto lines = text.split(u'\n');
	for (auto &line : lines) {
		line = line.simplified();
	}
	return lines.join(u'\n');
}

[[nodiscard]] QStringList TextKey(const TextWithEntities &part) {
	auto key = QStringList();
	auto from = 0;
	for (const auto &entity : part.entities) {
		const auto type = entity.type();
		const auto label = part.text.mid(entity.offset(), entity.length());
		key.push_back(PlainKey(part.text.mid(from, entity.offset() - from)));
		key.push_back(QString::number(int(type)));
		key.push_back((type == EntityType::Url)
			? UrlKey(label)
			: (type == EntityType::Mention || type == EntityType::Hashtag)
			? label.toLower()
			: label);
		key.push_back((type == EntityType::CustomUrl)
			? UrlKey(entity.data())
			: entity.data());
		from = entity.offset() + entity.length();
	}
	key.push_back(PlainKey(part.text.mid(from)));
	return key;
}

[[nodiscard]] int ExtraStart(const TextWithEntities &line) {
	auto start = int(line.text.size());
	for (auto i = int(line.entities.size()); i > 0; --i) {
		const auto &entity = line.entities[i - 1];
		if (!IsExtra(entity.type())
			|| entity.offset() + entity.length() != start
			|| (entity.offset() && !IsSpace(line.text[entity.offset() - 1]))) {
			break;
		}
		start = entity.offset();
		while (start > 0 && IsSpace(line.text[start - 1])) {
			--start;
		}
	}
	return start;
}

struct CaptionRow {
	TextWithEntities body;
	std::vector<TextWithEntities> extras;
	std::set<QStringList> seen;
	bool bullet = false;
	bool inlineExtra = false;
};

[[nodiscard]] TextWithEntities MergeCaptions(
		const std::vector<TextWithEntities> &captions,
		bool bullets) {
	auto rows = std::vector<CaptionRow>();
	auto positions = std::map<QStringList, int>();
	auto lines = std::vector<TextWithEntities>();
	auto bullet = false;
	const auto flush = [&] {
		if (lines.empty()) {
			return;
		}
		auto end = int(lines.size());
		while (end > 0 && !ExtraStart(lines[end - 1])) {
			--end;
		}
		auto body = TextWithEntities();
		auto extra = TextWithEntities();
		for (auto i = 0; i < end; ++i) {
			if (i) {
				body.append(u'\n');
			}
			const auto &line = lines[i];
			const auto split = (i + 1 == end)
				? ExtraStart(line)
				: int(line.text.size());
			body.append(Ui::Text::Mid(line, 0, split));
			if (split < line.text.size()) {
				auto from = split;
				while (from < line.text.size() && IsSpace(line.text[from])) {
					++from;
				}
				extra = Ui::Text::Mid(line, from);
			}
		}
		const auto add = [&](TextWithEntities part, bool inlineExtra) {
			const auto [it, fresh] = positions.emplace(
				TextKey(part),
				int(rows.size()));
			if (fresh) {
				rows.push_back({
					.body = std::move(part),
					.bullet = bullet,
					.inlineExtra = inlineExtra,
				});
				bullet = false;
			}
			return it->second;
		};
		if (body.empty()) {
			for (const auto &line : lines) {
				add(line, false);
			}
		} else {
			const auto index = add(std::move(body), !extra.empty());
			auto &row = rows[index];
			const auto append = [&](const TextWithEntities &value) {
				if (row.seen.emplace(TextKey(value)).second) {
					row.extras.push_back(value);
				}
			};
			if (!extra.empty()) {
				append(extra);
			}
			for (auto i = end; i < int(lines.size()); ++i) {
				append(lines[i]);
			}
		}
		lines.clear();
	};
	for (const auto &caption : captions) {
		const auto text = WithTokens(caption);
		const auto size = int(text.text.size());
		bullet = bullets;
		auto start = 0;
		auto entityIndex = 0;
		for (auto i = 0; i <= size; ++i) {
			if (i != size && text.text[i] != u'\n' && text.text[i] != u'\r') {
				continue;
			}
			while (entityIndex < text.entities.size()) {
				const auto &entity = text.entities[entityIndex];
				if (entity.offset() + entity.length() > i) {
					break;
				}
				++entityIndex;
			}
			if (entityIndex < text.entities.size()
				&& text.entities[entityIndex].offset() < i) {
				continue;
			}
			auto from = start;
			auto till = i;
			if (i + 1 < size
				&& text.text[i] == u'\r'
				&& text.text[i + 1] == u'\n') {
				++i;
			}
			start = i + 1;
			while (till > from && IsSpace(text.text[till - 1])) {
				--till;
			}
			while (from < till && IsSpace(text.text[from])) {
				++from;
			}
			if (from == till) {
				flush();
				continue;
			}
			auto line = Ui::Text::Mid(text, from, till - from);
			while (!line.empty()
				&& line.text[0] == u'-'
				&& (line.text.size() == 1 || IsSpace(line.text[1]))
				&& (line.entities.empty() || line.entities.front().offset() > 0)) {
				flush();
				bullet = true;
				auto offset = 1;
				while (offset < line.text.size() && IsSpace(line.text[offset])) {
					++offset;
				}
				line = Ui::Text::Mid(line, offset);
			}
			if (!line.empty()) {
				lines.push_back(std::move(line));
			}
		}
		flush();
	}
	auto result = TextWithEntities();
	for (auto &row : rows) {
		if (!result.empty()) {
			result.append(u'\n');
		}
		if (row.bullet) {
			result.append(u"- "_q);
		}
		result.append(std::move(row.body));
		for (auto &extra : row.extras) {
			result.append((row.inlineExtra && row.extras.size() == 1)
				? u' '
				: u'\n');
			result.append(std::move(extra));
		}
	}
	return Ui::Text::Filtered(result, { EntityType::Url, EntityType::CustomUrl });
}

} // namespace

TextWithEntities DedupeMergeText(const TextWithEntities &text) {
	return MergeCaptions({ text }, false);
}

TextWithEntities SummarizeMergeCaptions(
		const std::vector<TextWithEntities> &captions) {
	return MergeCaptions(captions, true);
}

namespace AlbumMerge {

std::vector<MergeAlbumGroup> Pack(
		const std::vector<MergeAlbumKind> &kinds,
		const std::vector<uint64> &peers,
		int maxItems) {
	Expects(maxItems > 0);
	Expects(peers.empty() || peers.size() == kinds.size());

	auto result = std::vector<MergeAlbumGroup>();
	for (auto i = 0; i < int(kinds.size());) {
		const auto from = i++;
		const auto kind = kinds[from];
		if (kind == MergeAlbumKind::Skip) {
			continue;
		}
		while (i < int(kinds.size())
			&& i - from < maxItems
			&& kinds[i] == kind
			&& (peers.empty() || peers[from] == peers[i])) {
			++i;
		}
		result.push_back({ kind, from, i });
	}
	return result;
}

std::vector<TextWithEntities> SplitText(
		const TextWithEntities &text,
		int limit) {
	Expects(limit > 0);
	if (text.empty()) {
		return {};
	} else if (text.text.size() <= limit) {
		return { text };
	}
	const auto marked = WithTokens(text);
	auto result = std::vector<TextWithEntities>();
	auto boundaries = QTextBoundaryFinder(
		QTextBoundaryFinder::Grapheme,
		text.text);
	const auto size = int(text.text.size());
	for (auto from = 0; from < size;) {
		auto cut = std::min(from + limit, size);
		if (cut < size) {
			const auto newline = int(text.text.lastIndexOf(u'\n', cut));
			if (newline > from) {
				cut = newline;
			}
			for (const auto &entity : marked.entities) {
				const auto start = entity.offset();
				const auto end = start + entity.length();
				if (start >= cut) {
					break;
				} else if (end > cut) {
					if (end <= from + limit) {
						cut = end;
					} else if (start > from) {
						cut = start;
					}
					break;
				}
			}
			boundaries.setPosition(cut);
			if (!boundaries.isAtBoundary()) {
				const auto safe = boundaries.toPreviousBoundary();
				if (safe > from) {
					cut = int(safe);
				} else if (text.text[cut].isLowSurrogate() && cut > from + 1) {
					--cut;
				}
			}
		}
		auto part = Ui::Text::Mid(text, from, cut - from);
		const auto prefix = (from == 0 || text.text[from - 1] == u'\n')
			&& part.text == u"- "_q
			&& part.entities.empty();
		if (!prefix && !part.text.trimmed().isEmpty()) {
			result.push_back(std::move(part));
		}
		from = cut;
		if (from < size && text.text[from] == u'\n') {
			++from;
		}
	}
	return result;
}

std::vector<Batch> Prepare(
		const std::vector<Item> &items,
		int maxItems,
		int captionLimit) {
	struct Source {
		int first = -1;
		int last = -1;
		int fallback = -1;
	};
	const auto size = int(items.size());
	auto sources = std::vector<Source>(size);
	auto positions = std::vector<int>(size, -1);
	auto unique = std::vector<int>();
	auto kinds = std::vector<MergeAlbumKind>();
	auto photos = std::map<uint64, int>();
	auto videos = std::map<uint64, int>();
	const auto sourceOf = [&](int i) -> Source& {
		return sources[(items[i].source < 0) ? i : items[i].source];
	};
	for (auto i = 0; i < size; ++i) {
		const auto &item = items[i];
		if (item.kind == MergeAlbumKind::Skip) {
			continue;
		}
		auto index = int(unique.size());
		if (item.kind == MergeAlbumKind::PhotoVideo
			&& (item.photoId || item.videoId)) {
			auto &seen = item.photoId ? photos : videos;
			const auto id = item.photoId ? item.photoId : item.videoId;
			index = seen.emplace(id, index).first->second;
		}
		positions[i] = index;
		auto &source = sourceOf(i);
		if (source.fallback < 0) {
			source.fallback = index;
		}
		if (index == int(unique.size())) {
			if (source.first < 0) {
				source.first = index;
			}
			source.last = index;
			unique.push_back(i);
			kinds.push_back(item.kind);
		}
	}
	if (unique.empty()) {
		return {};
	}
	const auto groups = Pack(kinds, {}, maxItems);
	auto batches = std::vector<Batch>(groups.size());
	auto groupOf = std::vector<int>(unique.size());
	for (auto g = 0; g < int(groups.size()); ++g) {
		for (auto j = groups[g].from; j < groups[g].till; ++j) {
			groupOf[j] = g;
			batches[g].media.push_back(unique[j]);
		}
	}
	const auto captionGroup = [&](const Source &source) {
		if (source.first < 0) {
			return groupOf[source.fallback];
		}
		const auto first = groupOf[source.first];
		return (groups[first].from < source.first)
			? groupOf[source.last]
			: first;
	};
	auto captions = std::vector<std::vector<TextWithEntities>>(groups.size());
	auto previous = -1;
	auto next = 0;
	for (auto i = 0; i < size; ++i) {
		const auto &item = items[i];
		const auto media = positions[i] >= 0;
		if (media) {
			previous = i;
		} else if (item.text.empty()) {
			continue;
		} else {
			next = std::max(next, i + 1);
			while (next < size && positions[next] < 0) {
				++next;
			}
			const auto nearest = (next < size
				&& (previous < 0 || next - i <= i - previous))
				? next
				: previous;
			positions[i] = positions[nearest];
		}
		const auto group = groupOf[positions[i]];
		batches[group].sources.push_back(i);
		if (!item.text.empty()) {
			const auto target = media ? captionGroup(sourceOf(i)) : group;
			captions[target].push_back(item.text);
		}
	}
	for (auto g = 0; g < int(groups.size()); ++g) {
		auto &batch = batches[g];
		auto text = SummarizeMergeCaptions(captions[g]);
		if (text.text.size() > captionLimit) {
			batch.overflow = SplitText(text);
		} else {
			batch.caption = std::move(text);
		}
	}
	return batches;
}

} // namespace AlbumMerge
} // namespace Api
