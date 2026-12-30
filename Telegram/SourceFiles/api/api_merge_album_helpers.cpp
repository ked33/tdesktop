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
			: PlainKey(label));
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

class Captions {
public:
	void add(TextWithEntities &to, const TextWithEntities &caption) {
		if (caption.empty()) {
			return;
		}
		const auto marked = WithTokens(caption);
		const auto &text = caption.text;
		auto paragraph = true;
		auto start = 0;
		auto token = 0;
		for (auto i = 0; i <= text.size(); ++i) {
			if (i != text.size() && text[i] != u'\n' && text[i] != u'\r') {
				continue;
			}
			while (token < marked.entities.size()) {
				const auto &entity = marked.entities[token];
				if (entity.offset() + entity.length() > i) {
					break;
				}
				++token;
			}
			if (token < marked.entities.size()
				&& marked.entities[token].offset() < i) {
				continue;
			}
			auto from = start;
			auto till = i;
			if (i + 1 < text.size() && text[i] == u'\r' && text[i + 1] == u'\n') {
				++i;
			}
			start = i + 1;
			while (till > from && IsSpace(text[till - 1])) {
				--till;
			}
			while (from < till && IsSpace(text[from])) {
				++from;
			}
			if (from == till) {
				paragraph = true;
				continue;
			}
			const auto line = Ui::Text::Mid(marked, from, till - from);
			const auto split = ExtraStart(line);
			const auto key = TextKey(Ui::Text::Mid(line, 0, split));
			const auto [row, fresh] = _seen.try_emplace(key);
			auto extras = std::vector<EntityInText>();
			auto all = true;
			for (const auto &entity : line.entities) {
				if (entity.offset() < split) {
					continue;
				}
				const auto part = Ui::Text::Mid(
					line,
					entity.offset(),
					entity.length());
				if (row->second.emplace(TextKey(part)).second) {
					extras.push_back(entity);
				} else {
					all = false;
				}
			}
			const auto body = fresh && split;
			if (!body && extras.empty()) {
				continue;
			}
			if (!to.empty()) {
				to.append((paragraph && (body || !split)) ? u"\n\n"_q : u"\n"_q);
			}
			paragraph = false;
			if (all && (body || !split)) {
				to.append(Ui::Text::Mid(caption, from, till - from));
			} else {
				auto space = false;
				if (body) {
					to.append(Ui::Text::Mid(caption, from, split));
					space = true;
				}
				for (const auto &extra : extras) {
					if (space) {
						to.append(u' ');
					}
					to.append(Ui::Text::Mid(
						caption,
						from + extra.offset(),
						extra.length()));
					space = true;
				}
			}
		}
	}

private:
	std::map<QStringList, std::set<QStringList>> _seen;

};

} // namespace

TextWithEntities DedupeMergeText(const TextWithEntities &text) {
	return SummarizeMergeCaptions({ text });
}

TextWithEntities SummarizeMergeCaptions(
		const std::vector<TextWithEntities> &captions) {
	auto seen = Captions();
	auto result = TextWithEntities();
	for (const auto &caption : captions) {
		seen.add(result, caption);
	}
	return result;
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

namespace {

[[nodiscard]] int Cut(
		const TextWithEntities &marked,
		QTextBoundaryFinder &boundaries,
		int from,
		int limit) {
	const auto &text = marked.text;
	if (text.size() - from <= limit) {
		return int(text.size());
	}
	auto cut = from + limit;
	const auto paragraph = int(text.lastIndexOf(u"\n\n"_q, cut));
	if (paragraph > from) {
		cut = paragraph;
	} else {
		const auto line = int(text.lastIndexOf(u'\n', cut));
		if (line > from) {
			cut = line;
		}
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
			} else if (end - from <= kMessageLimit && limit < kMessageLimit) {
				return from;
			}
			break;
		}
	}
	boundaries.setPosition(cut);
	if (!boundaries.isAtBoundary()) {
		const auto safe = int(boundaries.toPreviousBoundary());
		if (safe > from) {
			return safe;
		} else if (limit < kMessageLimit) {
			return from;
		} else if (text[cut].isLowSurrogate() && cut > from + 1) {
			--cut;
		}
	}
	return cut;
}

[[nodiscard]] int SkipBreaks(const QString &text, int from) {
	while (from < text.size() && text[from] == u'\n') {
		++from;
	}
	return from;
}

void AddText(Plan &plan, const TextWithEntities &text, int group = 0) {
	for (auto &chunk : SplitText(text)) {
		plan.parts.push_back({ .group = group, .text = std::move(chunk) });
	}
}

} // namespace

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
	for (auto from = 0; from < text.text.size();) {
		auto cut = Cut(marked, boundaries, from, limit);
		if (cut == from) {
			cut = Cut(marked, boundaries, from, kMessageLimit);
		}
		auto part = Ui::Text::Mid(text, from, cut - from);
		if (!part.text.trimmed().isEmpty()) {
			result.push_back(std::move(part));
		}
		from = SkipBreaks(text.text, cut);
	}
	return result;
}

int Plan::paidMessages() const {
	auto result = 0;
	for (const auto &part : parts) {
		result += std::max(1, int(part.media.size()));
	}
	return result;
}

Plan Prepare(
		const std::vector<Item> &items,
		int maxItems,
		int captionLimit,
		const TextWithEntities &comment) {
	struct Source {
		int first = -1;
		int count = 0;
	};
	const auto size = int(items.size());
	auto plan = Plan();
	auto albums = std::vector<Source>(size);
	auto positions = std::vector<int>(size, -1);
	auto unique = std::vector<int>();
	auto kinds = std::vector<MergeAlbumKind>();
	auto seen = std::map<std::pair<int, uint64>, int>();
	auto messages = std::set<std::pair<uint64, int64>>();
	const auto sourceOf = [&](int i) -> Source& {
		return albums[(items[i].source < 0) ? i : items[i].source];
	};
	for (auto i = 0; i < size; ++i) {
		const auto &item = items[i];
		if (item.message && !messages.emplace(item.peer, item.message).second) {
			++plan.duplicates;
			continue;
		}
		if (item.kind == MergeAlbumKind::Skip && item.text.empty()) {
			++plan.skipped;
			continue;
		}
		plan.sources.push_back(i);
		if (item.kind == MergeAlbumKind::Skip) {
			continue;
		}
		const auto index = int(unique.size());
		const auto id = item.photoId ? item.photoId : item.documentId;
		auto &source = sourceOf(i);
		++source.count;
		if (id) {
			const auto key = std::pair(item.photoId ? -1 : int(item.kind), id);
			const auto [it, fresh] = seen.emplace(key, index);
			if (!fresh) {
				positions[i] = it->second;
				++plan.duplicates;
				continue;
			}
		}
		positions[i] = index;
		if (source.first < 0) {
			source.first = index;
		}
		unique.push_back(i);
		kinds.push_back(item.kind);
	}
	if (unique.empty()) {
		plan.skipped += int(plan.sources.size());
		plan.sources.clear();
		return plan;
	}
	plan.media = int(unique.size());
	const auto groups = Pack(kinds, {}, maxItems);
	auto groupOf = std::vector<int>(unique.size());
	auto captions = std::vector<TextWithEntities>(groups.size());
	auto footers = std::vector<TextWithEntities>(groups.size());
	auto links = std::vector<std::set<QString>>(groups.size());
	for (auto g = 0; g < int(groups.size()); ++g) {
		for (auto j = groups[g].from; j < groups[g].till; ++j) {
			groupOf[j] = g;
		}
	}
	auto collector = Captions();
	auto trailing = TextWithEntities();
	if (!comment.text.trimmed().isEmpty()) {
		auto ignored = TextWithEntities();
		collector.add(ignored, comment);
		AddText(plan, comment);
	}
	auto previous = -1;
	auto next = 0;
	for (const auto i : plan.sources) {
		const auto &item = items[i];
		const auto media = positions[i] >= 0;
		if (media) {
			previous = i;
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
		const auto &source = sourceOf(i);
		const auto target = (media && source.first >= 0)
			? groupOf[source.first]
			: group;
		const auto alone = media && source.count > 1 && source.first < 0;
		collector.add(alone ? trailing : captions[target], item.text);
		if (!item.link.isEmpty() && links[group].emplace(item.link).second) {
			auto &footer = footers[group];
			if (!footer.empty()) {
				footer.append(u", "_q);
			}
			footer.append(Ui::Text::Link(
				u"原消息%1"_q.arg(links[group].size()),
				item.link));
		}
	}
	for (auto g = 0; g < int(groups.size()); ++g) {
		const auto &group = groups[g];
		auto &text = captions[g];
		if (!footers[g].empty()) {
			if (!text.empty()) {
				text.append(u"\n\n"_q);
			}
			text.append(std::move(footers[g]));
		}
		auto &part = plan.parts.emplace_back();
		part.group = g + 1;
		part.media.assign(unique.begin() + group.from, unique.begin() + group.till);
		if (text.text.size() <= captionLimit) {
			part.text = std::move(text);
			continue;
		}
		auto boundaries = QTextBoundaryFinder(
			QTextBoundaryFinder::Grapheme,
			text.text);
		const auto cut = (captionLimit > 0)
			? Cut(WithTokens(text), boundaries, 0, captionLimit)
			: 0;
		if (cut) {
			part.text = Ui::Text::Mid(text, 0, cut);
		}
		AddText(plan, Ui::Text::Mid(text, SkipBreaks(text.text, cut)), g + 1);
	}
	AddText(plan, trailing);
	return plan;
}

bool AddTarget(std::vector<Target> &targets, Target target) {
	if (std::find(targets.begin(), targets.end(), target) != targets.end()) {
		return false;
	}
	targets.push_back(target);
	return true;
}

Recovery Recover(
		bool expired,
		bool restricted,
		bool refreshable,
		bool refreshed,
		bool copied) {
	if (copied || (!expired && !restricted)) {
		return Recovery::Stop;
	}
	return (expired && refreshable && !refreshed)
		? Recovery::Refresh
		: Recovery::Copy;
}

Delivery::Delivery(int count) : states(count, Outcome::Pending) {
}

DeliveryProgress Delivery::progress(const Plan &plan) const {
	auto result = DeliveryProgress();
	for (auto i = 0; i < int(states.size()); ++i) {
		const auto &part = plan.parts[i];
		const auto count = std::max(1, int(part.media.size()));
		if (!part.media.empty()) {
			++result.groups;
		}
		if (states[i] == Outcome::Sent) {
			result.sent += count;
			++result.completed;
		} else if (states[i] == Outcome::Failed) {
			result.failed += count;
			++result.completed;
		} else if (states[i] == Outcome::Sending) {
			result.sendingText = part.media.empty();
			result.group = part.group;
		}
	}
	return result;
}

int Delivery::next(const Plan &plan) {
	auto blocked = 0;
	for (auto i = 0; i < int(states.size()); ++i) {
		const auto &part = plan.parts[i];
		if (states[i] == Outcome::Sending || states[i] == Outcome::Unknown) {
			return -1;
		} else if (states[i] == Outcome::Failed || states[i] == Outcome::Silent) {
			if (!part.media.empty()) {
				blocked = part.group;
			}
		} else if (states[i] == Outcome::Pending
			&& (!blocked || part.group != blocked)) {
			states[i] = Outcome::Sending;
			return i;
		}
	}
	return -1;
}

void Delivery::complete(int index, Outcome result, int temporary, int left) {
	Expects(states[index] == Outcome::Sending);
	states[index] = result;
	copies += temporary;
	remaining += left;
	uncertain |= (result == Outcome::Unknown);
}

bool Delivery::retry() {
	auto changed = false;
	for (auto &state : states) {
		if (state == Outcome::Failed || state == Outcome::Unknown) {
			state = Outcome::Pending;
			changed = true;
		}
	}
	return changed;
}

bool Delivery::ready() const {
	return !remaining && !uncertain
		&& std::all_of(states.begin(), states.end(), [](Outcome result) {
			return result == Outcome::Sent;
		});
}

} // namespace AlbumMerge
} // namespace Api
