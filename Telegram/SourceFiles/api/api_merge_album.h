/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_common.h"
#include "api/api_merge_album_helpers.h"
#include "base/flat_map.h"
#include "base/flat_set.h"
#include "data/data_types.h"

#include <QtCore/QStringList>
#include <memory>

class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class Show;
} // namespace Ui

namespace Api {

struct MergeAlbumPlan {
	MessageIdsList ids;
	std::vector<AlbumMerge::Item> input;
	AlbumMerge::Plan content;
};

struct MergeAlbumResult {
	std::shared_ptr<SelectedAction> progress;
	QStringList destinations;
	int targets = 0;
	int copies = 0;
	int remaining = 0;
	int retained = 0;
	int cleanupFailed = 0;
	int text = 0;
	int group = 0;
	QString destination;
	bool unknown = false;
	bool preserved = false;
	Fn<void()> retry;
};

class SourceLinkTracker final
	: public std::enable_shared_from_this<SourceLinkTracker> {
public:
	SourceLinkTracker(
		not_null<Main::Session*> session,
		const std::vector<not_null<HistoryItem*>> &sources,
		std::shared_ptr<SelectedAction> progress);
	void add(
		SendAction action,
		const MessageIdsList &sources,
		const QVector<MTPlong> &randomIds,
		const MTPUpdates &updates);
	void finish(bool deleteSources = true);

private:
	struct Target {
		SendAction action;
		FullMsgId message;
		MessageIdsList sources;
	};
	void appendRetainedLinks();

	const not_null<Main::Session*> _session;
	const std::shared_ptr<SelectedAction> _progress;
	base::flat_map<FullMsgId, QString> _sources;
	base::flat_set<FullMsgId> _copied;
	base::flat_set<FullMsgId> _deleted;
	std::vector<Target> _targets;

};

[[nodiscard]] MergeAlbumKind ClassifyMergeAlbumKind(
	not_null<HistoryItem*> item);

[[nodiscard]] std::vector<MergeAlbumGroup> PackAlbumGroups(
	const std::vector<MergeAlbumKind> &kinds,
	int maxItems = 10);
[[nodiscard]] std::vector<MergeAlbumGroup> PackAlbumGroups(
	const std::vector<MergeAlbumKind> &kinds,
	const std::vector<PeerId> &sourcePeers,
	int maxItems = 10);

[[nodiscard]] QString SourceMessageLink(not_null<HistoryItem*> item);
[[nodiscard]] std::shared_ptr<const MergeAlbumPlan> PrepareMergedAlbums(
	const std::vector<not_null<HistoryItem*>> &items,
	const TextWithTags &comment,
	bool sourceLinks);

[[nodiscard]] bool MergeSendConfirmed(
	const MTPUpdates &updates,
	const QVector<MTPlong> &randomIds);

[[nodiscard]] bool SendMergedAlbums(
	std::vector<SendAction> targets,
	std::shared_ptr<const MergeAlbumPlan> plan,
	std::shared_ptr<Ui::Show> show,
	Fn<void(MergeAlbumResult)> done);

void CleanupMergedSources(
	not_null<Main::Session*> session,
	const MessageIdsList &ids,
	std::shared_ptr<SelectedAction> progress = nullptr,
	Fn<void(const MessageIdsList &)> deleted = nullptr,
	bool includeBotChats = true);

} // namespace Api
