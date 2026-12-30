/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_merge_album.h"
#include "api/api_selected_action.h"
#include "lang/lang_keys.h"

#include "api/api_editing.h"
#include "api/api_sending.h"
#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "base/algorithm.h"
#include "base/flat_set.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "data/business/data_shortcut_messages.h"
#include "data/components/scheduled_messages.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_file_origin.h"
#include "data/data_groups.h"
#include "data/data_histories.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "data/data_types.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "main/main_session.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_response.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h"

#include <algorithm>
#include <optional>

namespace Api {
namespace {

using AlbumMerge::Outcome;

[[nodiscard]] Outcome Failure(int code, const QString &type) {
	if (code == 406) {
		return Outcome::Silent;
	}
	const auto unknown = code < 0
		|| code >= 500
		|| type == u"RANDOM_ID_DUPLICATE"_q
		|| type.contains(u"TIMEOUT"_q)
		|| type == u"CLIENT_RESPONSE_PARSE_FAILED"_q
		|| type == u"CLIENT_COPY_MESSAGE_ID_MISSING"_q;
	return unknown ? Outcome::Unknown : Outcome::Failed;
}

[[nodiscard]] bool CanCleanup(
		not_null<HistoryItem*> item,
		TimeId now,
		bool includeBotChats) {
	if (!item->isRegular() || !item->canDelete()) {
		return false;
	}
	const auto peer = item->history()->peer;
	const auto user = peer->asUser();
	return peer->isChannel()
		|| peer->isSelf()
		|| (includeBotChats && user && user->isBot()
			&& !user->isSupport() && !user->isInaccessible())
		|| item->canDeleteForEveryone(now);
}

struct MergeAlbumMedia {
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
	Data::FileOrigin origin;
	FullMsgId sourceId;
};

struct MergeSendRequest {
	MergeAlbumMedia media;
	FullMsgId localId;
	uint64 randomId = 0;
	TextWithEntities caption;
};

struct MergeFallbackResult {
	std::vector<MTPInputMedia> media;
	MessageIdsList copies;
	std::optional<MTP::Error> error;
};

void CopyMergeGroup(
	SendAction action,
	MessageIdsList sources,
	Fn<void(MergeFallbackResult)> done);

[[nodiscard]] MTPInputMedia PrepareMergeInputMedia(
		const MergeAlbumMedia &media,
		bool spoiler) {
	if (media.photo) {
		using Flag = MTPDinputMediaPhoto::Flag;
		return MTP_inputMediaPhoto(
			MTP_flags(spoiler ? Flag::f_spoiler : Flag(0)),
			media.photo->mtpInput(),
			MTPint(),
			MTPInputDocument());
	}
	using Flag = MTPDinputMediaDocument::Flag;
	return MTP_inputMediaDocument(
		MTP_flags(spoiler ? Flag::f_spoiler : Flag(0)),
		media.document->mtpInput(),
		MTPInputPhoto(),
		MTPint(),
		MTPint(),
		MTPstring());
}

[[nodiscard]] bool IsMergeAlbumTextItem(not_null<HistoryItem*> item) {
	if (item->forbidsSaving()
		|| item->isService()
		|| !item->isRegular()) {
		return false;
	} else if (item->originalText().text.trimmed().isEmpty()) {
		return false;
	}
	const auto media = item->media();
	return !media || media->webpage();
}

void SendTextWithEntities(
		SendAction action,
		TextWithEntities text) {
	if (text.empty()) {
		return;
	}
	action.clearDraft = false;
	for (const auto &chunk : AlbumMerge::SplitText(text)) {
		auto message = MessageToSend(action);
		message.textWithTags = {
			chunk.text,
			TextUtilities::ConvertEntitiesToTextTags(chunk.entities),
		};
		message.webPage.removed = true;
		action.history->session().api().sendMessage(std::move(message));
	}
}

void SendMergeGroup(
		SendAction action,
		std::vector<MergeAlbumMedia> items,
		TextWithEntities caption,
		Fn<void(Outcome, int, int)> done) {
	Expects(!items.empty());

	const auto history = action.history;
	const auto peer = history->peer;
	const auto session = &history->session();
	const auto api = &session->api();
	const auto multi = (items.size() > 1);
	const auto groupId = multi ? base::RandomValue<uint64>() : uint64(0);

	auto flags = NewMessageFlags(peer);
	if (action.replyTo) {
		flags |= MessageFlag::HasReplyInfo;
	}
	FillMessagePostFlags(action, peer, flags);
	if (action.options.scheduled) {
		flags |= MessageFlag::IsOrWasScheduled;
	}
	if (action.options.shortcutId) {
		flags |= MessageFlag::ShortcutMessage;
	}
	if (action.options.invertCaption) {
		flags |= MessageFlag::InvertMedia;
	}

	auto batchStarsPaid = 0;
	auto remainingStarsApproved = action.options.starsApproved;
	auto requests = std::vector<MergeSendRequest>();
	requests.reserve(items.size());
	for (auto i = 0; i != int(items.size()); ++i) {
		auto itemCaption = (i == 0)
			? caption
			: TextWithEntities();
		const auto newId = FullMsgId(
			peer->id,
			session->data().nextLocalMessageId());
		const auto randomId = base::RandomValue<uint64>();
		const auto messageStarsPaid = std::min(
			peer->starsPerMessageChecked(),
			remainingStarsApproved);
		remainingStarsApproved -= messageStarsPaid;
		batchStarsPaid += messageStarsPaid;
		session->data().registerMessageRandomId(randomId, newId);
		auto fields = HistoryItemCommonFields{
			.id = newId.msg,
			.flags = flags,
			.from = NewMessageFromId(action),
			.replyTo = action.replyTo,
			.date = NewMessageDate(action.options),
			.scheduleRepeatPeriod = action.options.scheduleRepeatPeriod,
			.shortcutId = action.options.shortcutId,
			.starsPaid = messageStarsPaid,
			.postAuthor = NewMessagePostAuthor(action),
			.groupedId = groupId,
			.effectId = action.options.effectId,
			.suggest = HistoryMessageSuggestInfo(action.options),
			.mediaSpoiler = action.options.mediaSpoiler,
		};
		items[i].photo
			? history->addNewLocalMessage(
				std::move(fields),
				items[i].photo,
				itemCaption)
			: history->addNewLocalMessage(
				std::move(fields),
				items[i].document,
				itemCaption);
		requests.push_back({
			.media = std::move(items[i]),
			.localId = newId,
			.randomId = randomId,
			.caption = std::move(itemCaption),
		});
	}

	struct FallbackState {
		bool attempted = false;
		MergeFallbackResult result;
	};
	const auto fallback = std::make_shared<FallbackState>();
	const auto finish = [=](Outcome result) {
		const auto &copies = fallback->result.copies;
		const auto count = int(copies.size());
		if (!count) {
			done(result, 0, 0);
			return;
		}
		const auto stage = (result == Outcome::Sent)
			? tr::lng_selected_action_fallback_cleanup(tr::now)
			: tr::lng_selected_action_delete(tr::now);
		const auto cleanup = action.progress->startMergeCleanup(session, stage, count);
		session->data().histories().deleteMessages(
			copies,
			true,
			cleanup,
			stage);
		cleanup->afterRequests([=] {
			done(result, count, cleanup->unconfirmed());
		});
		cleanup->finish();
	};
	const auto failRequest = [=](const MTP::Error &error) {
		for (const auto &item : requests) {
			api->sendMessageFail(error, peer, item.randomId, item.localId);
		}
		finish(Failure(error.code(), error.type()));
	};
	const auto performRequest = [=](const auto &repeatRequest, bool refreshed)
			-> void {
		const auto sendAs = action.options.sendAs;
		const auto finishOk = [=](const MTPUpdates &updates) {
			auto ids = QVector<MTPlong>();
			ids.reserve(requests.size());
			for (const auto &request : requests) {
				ids.push_back(MTP_long(request.randomId));
			}
			finish(MergeSendConfirmed(updates, ids)
				? Outcome::Sent
				: Outcome::Unknown);
		};
		const auto retryOrFail = [=](
				const MTP::Error &error,
				const MTP::Response &) {
			const auto recovery = AlbumMerge::Recover(
				error.code() == 400 && error.type().startsWith(u"FILE_REFERENCE_"_q),
				error.code() == 400 && error.type() == u"CHAT_FORWARDS_RESTRICTED"_q,
				ranges::any_of(requests, [](const MergeSendRequest &request) {
					return bool(request.media.origin);
				}),
				refreshed,
				fallback->attempted);
			if (recovery == AlbumMerge::Recovery::Stop) {
				failRequest(error);
			} else if (recovery == AlbumMerge::Recovery::Copy) {
				fallback->attempted = true;
				auto sources = MessageIdsList();
				for (const auto &request : requests) {
					sources.push_back(request.media.sourceId);
				}
				CopyMergeGroup(action, std::move(sources), [=](MergeFallbackResult result) {
					fallback->result = std::move(result);
					if (fallback->result.error) {
						failRequest(*fallback->result.error);
					} else if (fallback->result.media.size() != requests.size()) {
						failRequest(MTP::Error::Local(
							u"MERGE_FALLBACK_COPY_FAILED"_q,
							u"COPIED_MEDIA_COUNT_MISMATCH"_q));
					} else {
						repeatRequest(repeatRequest, true);
					}
				});
			} else {
				const auto left = std::make_shared<int>(int(requests.size()));
				for (const auto &request : requests) {
					api->refreshFileReference(request.media.origin, [=](const auto &) {
						if (!--*left) {
							repeatRequest(repeatRequest, true);
						}
					});
				}
			}
		};
		const auto tracked = fallback->attempted
			? action.progress->add(tr::lng_selected_action_fallback_merge(tr::now), 0)
			: action.progress->add(
				tr::lng_selected_action_merge(tr::now),
				int(requests.size()));
		if (!multi) {
			const auto &item = requests.front();
			const auto inputMedia = fallback->attempted
				? fallback->result.media.front()
				: PrepareMergeInputMedia(
				item.media,
				action.options.mediaSpoiler);
			const auto entities = EntitiesToMTP(
				session,
				item.caption.entities,
				ConvertOption::SkipLocal);
			auto sendFlags = MTPmessages_SendMedia::Flags(0);
			if (action.replyTo) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_reply_to;
			}
			if (ShouldSendSilent(peer, action.options)) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_silent;
			}
			if (!entities.v.isEmpty()) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_entities;
			}
			if (action.options.scheduled) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_schedule_date;
				if (action.options.scheduleRepeatPeriod) {
					sendFlags |= MTPmessages_SendMedia::Flag::f_schedule_repeat_period;
				}
			}
			if (action.options.shortcutId) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_quick_reply_shortcut;
			}
			if (sendAs) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_send_as;
			}
			if (action.options.effectId) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_effect;
			}
			if (action.options.suggest) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_suggested_post;
			}
			if (action.options.invertCaption) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_invert_media;
			}
			if (batchStarsPaid) {
				sendFlags |= MTPmessages_SendMedia::Flag::f_allow_paid_stars;
			}
			auto &histories = history->owner().histories();
			histories.sendPreparedMessage(
				history,
				action.replyTo,
				item.randomId,
				Data::Histories::PrepareMessage<MTPmessages_SendMedia>(
					MTP_flags(sendFlags),
					peer->input(),
					Data::Histories::ReplyToPlaceholder(),
					inputMedia,
					MTP_string(item.caption.text),
					MTP_long(item.randomId),
					MTPReplyMarkup(),
					entities,
					MTP_int(action.options.scheduled),
					MTP_int(action.options.scheduleRepeatPeriod),
					(sendAs ? sendAs->input() : MTP_inputPeerEmpty()),
					Data::ShortcutIdToMTP(session, action.options.shortcutId),
					MTP_long(action.options.effectId),
					MTP_long(batchStarsPaid),
					SuggestToMTP(action.options.suggest)
				), [=](const MTPUpdates &result, const MTP::Response &response) {
					finishOk(result);
				}, retryOrFail, tracked);
			return;
		}

		using Flag = MTPmessages_SendMultiMedia::Flag;
		const auto sendFlags = Flag(0)
			| (action.replyTo ? Flag::f_reply_to : Flag(0))
			| (ShouldSendSilent(peer, action.options)
				? Flag::f_silent
				: Flag(0))
			| (action.options.scheduled ? Flag::f_schedule_date : Flag(0))
			| (sendAs ? Flag::f_send_as : Flag(0))
			| (action.options.shortcutId
				? Flag::f_quick_reply_shortcut
				: Flag(0))
			| (action.options.effectId ? Flag::f_effect : Flag(0))
			| (action.options.invertCaption ? Flag::f_invert_media : Flag(0))
			| (batchStarsPaid ? Flag::f_allow_paid_stars : Flag(0));
		auto media = QVector<MTPInputSingleMedia>();
		media.reserve(int(requests.size()));
		for (auto i = 0; i != int(requests.size()); ++i) {
			const auto &item = requests[i];
			const auto entities = EntitiesToMTP(
				session,
				item.caption.entities,
				ConvertOption::SkipLocal);
			using SingleFlag = MTPDinputSingleMedia::Flag;
			media.push_back(MTP_inputSingleMedia(
				MTP_flags(!entities.v.isEmpty()
					? SingleFlag::f_entities
					: SingleFlag(0)),
				(fallback->attempted
					? fallback->result.media[i]
					: PrepareMergeInputMedia(item.media, action.options.mediaSpoiler)),
				MTP_long(item.randomId),
				MTP_string(item.caption.text),
				entities));
		}
		auto &histories = history->owner().histories();
		histories.sendPreparedMessage(
			history,
			action.replyTo,
			uint64(0),
			Data::Histories::PrepareMessage<MTPmessages_SendMultiMedia>(
				MTP_flags(sendFlags),
				peer->input(),
				Data::Histories::ReplyToPlaceholder(),
				MTP_vector<MTPInputSingleMedia>(media),
				MTP_int(action.options.scheduled),
				(sendAs ? sendAs->input() : MTP_inputPeerEmpty()),
				Data::ShortcutIdToMTP(session, action.options.shortcutId),
				MTP_long(action.options.effectId),
				MTP_long(batchStarsPaid)
			), [=](const MTPUpdates &result, const MTP::Response &response) {
				finishOk(result);
			}, retryOrFail, tracked);
	};
	performRequest(performRequest, false);
}

} // namespace

MergeAlbumKind ClassifyMergeAlbumKind(not_null<HistoryItem*> item) {
	if (item->forbidsSaving()) {
		return MergeAlbumKind::Skip;
	}
	const auto media = item->media();
	if (!media || !media->canBeGrouped() || media->ttlSeconds()) {
		return MergeAlbumKind::Skip;
	}
	if (media->photo()) {
		return MergeAlbumKind::PhotoVideo;
	}
	const auto document = media->document();
	if (!document
		|| document->sticker()
		|| document->isVideoMessage()
		|| document->isVoiceMessage()
		|| document->isGifv()) {
		return MergeAlbumKind::Skip;
	} else if (document->isVideoFile()) {
		return MergeAlbumKind::PhotoVideo;
	} else if (document->isAnimation()) {
		return MergeAlbumKind::Skip;
	} else if (document->isSong() || document->isAudioFile()) {
		return MergeAlbumKind::Music;
	}
	return MergeAlbumKind::File;
}

std::vector<MergeAlbumGroup> PackAlbumGroups(
		const std::vector<MergeAlbumKind> &kinds,
		int maxItems) {
	return AlbumMerge::Pack(kinds, {}, maxItems);
}

std::vector<MergeAlbumGroup> PackAlbumGroups(
		const std::vector<MergeAlbumKind> &kinds,
		const std::vector<PeerId> &sourcePeers,
		int maxItems) {
	auto peers = std::vector<uint64>();
	peers.reserve(sourcePeers.size());
	for (const auto peer : sourcePeers) {
		peers.push_back(peer.value);
	}
	return AlbumMerge::Pack(kinds, peers, maxItems);
}

std::shared_ptr<const MergeAlbumPlan> PrepareMergedAlbums(
		const std::vector<not_null<HistoryItem*>> &items,
		const TextWithTags &comment,
		bool sourceLinks) {
	auto result = std::make_shared<MergeAlbumPlan>();
	if (items.empty()) {
		return result;
	}
	auto &input = result->input;
	input.reserve(items.size());
	auto albums = base::flat_map<MessageGroupId, int>();
	auto selected = base::flat_set<FullMsgId>();
	for (const auto item : items) {
		selected.emplace(item->fullId());
	}
	const auto now = base::unixtime::now();
	for (const auto item : items) {
		const auto id = item->fullId();
		result->ids.push_back(id);
		auto &entry = input.emplace_back();
		entry.peer = id.peer.value;
		entry.message = id.msg.bare;
		entry.kind = ClassifyMergeAlbumKind(item);
		if (entry.kind == MergeAlbumKind::Skip) {
			if (!IsMergeAlbumTextItem(item)) {
				continue;
			}
		} else {
			const auto media = item->media();
			if (const auto photo = media->photo()) {
				entry.photoId = photo->id;
			} else {
				entry.documentId = media->document()->id;
			}
			if (const auto group = item->history()->owner().groups().find(item);
				group && ranges::all_of(group->items, [&](const auto &part) {
					return selected.contains(part->fullId());
				})) {
				entry.source = albums.emplace(item->groupId(), int(input.size()) - 1)
					.first->second;
			}
		}
		entry.text = item->originalText();
		if (sourceLinks && !CanCleanup(item, now, true)) {
			entry.link = SourceMessageLink(item);
		}
	}
	result->content = AlbumMerge::Prepare(
		input,
		Ui::MaxAlbumItems(),
		items.front()->history()->session().serverConfig().captionLengthMax,
		{ comment.text, TextUtilities::ConvertTextTagsToEntities(comment.tags) });
	return result;
}

QString SourceMessageLink(not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	const auto &session = item->history()->session();
	const auto post = QString::number(item->id.bare);
	if (const auto channel = peer->asChannel()) {
		const auto base = channel->hasUsername()
			? channel->username()
			: (u"c/"_q + QString::number(peerToChannel(channel->id).bare));
		return session.createInternalLinkFull(base + '/' + post);
	} else if (!peer->username().isEmpty()) {
		return session.createInternalLinkFull(peer->username() + '/' + post);
	} else if (const auto user = peer->asUser()) {
		return u"tg://openmessage?user_id=%1&message_id=%2"_q
			.arg(peerToUser(user->id).bare)
			.arg(item->id.bare);
	} else if (const auto chat = peer->asChat()) {
		return u"tg://openmessage?chat_id=%1&message_id=%2"_q
			.arg(peerToChat(chat->id).bare)
			.arg(item->id.bare);
	}
	return QString();
}

namespace {

TextWithEntities SourceLinkFooter(const std::vector<QString> &links) {
	auto result = TextWithEntities();
	if (links.empty()) {
		return result;
	}
	result.append(QChar(' '));
	for (auto i = 0; i != int(links.size()); ++i) {
		if (i) {
			result.append(u", "_q);
		}
		result.append(Ui::Text::Link(
			u"原消息%1"_q.arg(i + 1),
			links[i]));
	}
	return result;
}

TextWithEntities AppendSourceLinkFooter(
		TextWithEntities content,
		TextWithEntities footer) {
	if (footer.empty()) {
		return content;
	}
	if (!content.text.trimmed().isEmpty()
		&& !content.text.endsWith(u"\n\n"_q)) {
		content.append(content.text.endsWith(QChar('\n'))
			? u"\n"_q
			: u"\n\n"_q);
	}
	return content.append(std::move(footer));
}

[[nodiscard]] bool SameTarget(const SendAction &a, const SendAction &b) {
	return a.history == b.history
		&& a.replyTo.topicRootId == b.replyTo.topicRootId
		&& a.replyTo.monoforumPeerId == b.replyTo.monoforumPeerId;
}

struct MergeOperation final : std::enable_shared_from_this<MergeOperation> {
	std::shared_ptr<const MergeAlbumPlan> plan;
	std::vector<SendAction> targets;
	std::vector<AlbumMerge::Delivery> deliveries;
	std::shared_ptr<Ui::Show> show;
	SelectedActionPtr progress;
	QStringList destinations;
	Fn<void(MergeAlbumResult)> done;
	int pending = 0;
	bool active = true;

	~MergeOperation() {
		if (progress) {
			progress->cancel();
		}
	}

	[[nodiscard]] Main::Session &session() const {
		return targets.front().history->session();
	}

	[[nodiscard]] HistoryItem *source(int i) const {
		const auto item = session().data().message(plan->ids[i]);
		const auto &original = plan->input[i];
		if (!item || item->originalText() != original.text
			|| ClassifyMergeAlbumKind(item) != original.kind) {
			return nullptr;
		}
		if (original.kind == MergeAlbumKind::Skip) {
			return IsMergeAlbumTextItem(item) ? item : nullptr;
		}
		const auto media = item->media();
		const auto photo = media->photo();
		const auto document = media->document();
		return ((photo ? photo->id : 0) == original.photoId
			&& (document ? document->id : 0) == original.documentId)
			? item
			: nullptr;
	}

	[[nodiscard]] QString progressText() const {
		const auto &content = plan->content;
		const auto total = content.paidMessages();
		auto lines = QStringList();
		for (auto t = 0; t < int(targets.size()); ++t) {
			const auto status = deliveries[t].progress(content);
			lines.push_back(status.group
				? tr::lng_selected_action_merge_group(
					tr::now,
					lt_peer, destinations[t],
					lt_ready, QString::number(status.group),
					lt_total, QString::number(status.groups))
				: destinations[t]);
			if (status.sendingText) {
				lines.push_back(tr::lng_selected_action_text(tr::now));
			}
			lines.push_back(tr::lng_selected_action_progress(
				tr::now,
				lt_amount, QString::number(plan->ids.size()),
				lt_ready, QString::number(status.sent + status.failed),
				lt_total, QString::number(total)));
			lines.push_back(tr::lng_selected_action_batches(
				tr::now,
				lt_ready, QString::number(status.completed),
				lt_total, QString::number(content.parts.size())));
			lines.push_back(tr::lng_selected_action_results(
				tr::now,
				lt_amount, QString::number(status.sent),
				lt_failed, QString::number(status.failed),
				lt_skipped, QString::number(content.skipped)));
		}
		return lines.join(u'\n');
	}

	void start() {
		pending = int(targets.size());
		progress = SelectedAction::Start(
			&session(),
			show,
			tr::lng_selected_action_merge(tr::now),
			int(plan->ids.size()),
			[weak = weak_from_this()] {
				const auto self = weak.lock();
				return self ? self->progressText() : QString();
			});
		for (auto i = 0; i < int(targets.size()); ++i) {
			auto &target = targets[i];
			target.progress = progress;
			target.clearDraft = false;
			session().api().sendAction(target);
			sendNext(i);
		}
	}

	void sendNext(int target) {
		const auto &action = targets[target];
		const auto index = deliveries[target].next(plan->content);
		if (index < 0) {
			session().api().finishForwarding(action, false);
			if (!--pending) {
				finish();
			}
			return;
		}
		const auto finished = [self = shared_from_this(), target, index](
				Outcome result,
				int copies,
				int remaining) {
			self->deliveries[target].complete(index, result, copies, remaining);
			crl::on_main(&self->session(), [=] { self->sendNext(target); });
		};
		const auto &part = plan->content.parts[index];
		if (part.media.empty()) {
			auto message = MessageToSend(action);
			message.textWithTags = {
				part.text.text,
				TextUtilities::ConvertEntitiesToTextTags(part.text.entities),
			};
			message.webPage.removed = true;
			const auto failure = std::make_shared<Outcome>(Outcome::Failed);
			message.mergeError = [=](int code, const QString &type) {
				*failure = Failure(code, type);
			};
			session().api().sendMessage(std::move(message), std::nullopt, [=](bool ok) {
				finished(ok ? Outcome::Sent : *failure, 0, 0);
			});
			return;
		}
		auto media = std::vector<MergeAlbumMedia>();
		for (const auto i : part.media) {
			const auto item = source(i);
			if (!item) {
				finished(Outcome::Failed, 0, 0);
				return;
			}
			media.push_back({
				.photo = item->media()->photo(),
				.document = item->media()->document(),
				.origin = item->fullId(),
				.sourceId = item->fullId(),
			});
		}
		SendMergeGroup(action, std::move(media), part.text, finished);
	}

	void finish() {
		auto result = MergeAlbumResult{
			.progress = base::take(progress),
			.destinations = destinations,
			.targets = int(targets.size()),
		};
		auto ready = true;
		auto silent = false;
		for (auto t = 0; t < int(targets.size()); ++t) {
			const auto &delivery = deliveries[t];
			result.copies += delivery.copies;
			result.remaining += delivery.remaining;
			ready &= delivery.ready();
			auto text = 0;
			for (auto i = 0; i < int(delivery.states.size()); ++i) {
				const auto &part = plan->content.parts[i];
				const auto outcome = delivery.states[i];
				text += part.media.empty() ? 1 : 0;
				silent |= (outcome == Outcome::Silent);
				if (outcome != Outcome::Unknown
					&& (outcome != Outcome::Failed || !result.destination.isEmpty())) {
					continue;
				}
				result.destination = destinations[t];
				result.unknown = (outcome == Outcome::Unknown);
				result.text = part.media.empty() ? text : 0;
				result.group = part.group;
			}
		}
		if (!ready) {
			result.preserved = true;
			if (!result.destination.isEmpty()) {
				const auto self = shared_from_this();
				result.retry = crl::guard(&session(), [self] {
					if (self->pending) {
						return;
					}
					auto changed = false;
					for (auto &delivery : self->deliveries) {
						changed |= delivery.retry();
					}
					if (changed) {
						self->start();
					}
				});
			} else {
				active = false;
				if (silent && !result.remaining) {
					result.progress->cancel();
					return;
				}
			}
			done(std::move(result));
			return;
		}
		auto ids = MessageIdsList();
		for (const auto i : plan->content.sources) {
			if (source(i)) {
				ids.push_back(plan->ids[i]);
			} else {
				++result.retained;
			}
		}
		const auto cleanup = result.progress->startMergeCleanup(
			&session(),
			tr::lng_selected_action_delete(tr::now),
			int(ids.size()));
		CleanupMergedSources(&session(), ids, cleanup);
		cleanup->afterRequests([self = shared_from_this(), cleanup, result] {
			auto report = result;
			report.cleanupFailed = cleanup->unconfirmed();
			report.retained += cleanup->retained();
			self->active = false;
			self->done(std::move(report));
		});
		cleanup->finish();
	}
};

} // namespace

bool SendMergedAlbums(
		std::vector<SendAction> targets,
		std::shared_ptr<const MergeAlbumPlan> plan,
		std::shared_ptr<Ui::Show> show,
		Fn<void(MergeAlbumResult)> done) {
	if (targets.empty() || plan->content.parts.empty()) {
		return false;
	}
	static auto running = std::vector<std::weak_ptr<MergeOperation>>();
	std::erase_if(running, [](const auto &weak) { return weak.expired(); });
	const auto operation = std::make_shared<MergeOperation>();
	operation->plan = std::move(plan);
	operation->show = std::move(show);
	operation->done = std::move(done);
	auto keys = std::vector<AlbumMerge::Target>();
	for (const auto &target : targets) {
		if (!AlbumMerge::AddTarget(keys, {
				target.history->peer->id.value,
				target.replyTo.topicRootId.bare,
				target.replyTo.monoforumPeerId.value,
			})) {
			continue;
		}
		const auto matches = [&](const SendAction &other) {
			return SameTarget(target, other);
		};
		for (const auto &weak : running) {
			if (const auto other = weak.lock(); other && other->active
				&& other->plan->ids == operation->plan->ids
				&& ranges::any_of(other->targets, matches)) {
				return false;
			}
		}
		const auto peer = target.history->peer;
		auto name = peer->name();
		if (const auto topic = peer->forumTopicFor(target.replyTo.topicRootId)) {
			name += u" / "_q + topic->title();
		}
		operation->destinations.push_back(std::move(name));
		operation->targets.push_back(target);
		operation->deliveries.emplace_back(int(operation->plan->content.parts.size()));
	}
	running.push_back(operation);
	operation->start();
	return true;
}

namespace {

[[nodiscard]] base::flat_map<uint64, MsgId> MapSentMessageIds(
		const MTPUpdates &updates,
		const QVector<MTPlong> &randomIds) {
	auto mapped = base::flat_map<uint64, MsgId>();
	const auto takeUpdate = [&](const MTPUpdate &update) {
		update.match([&](const MTPDupdateMessageID &data) {
			mapped.emplace(uint64(data.vrandom_id().v), MsgId(data.vid().v));
		}, [](const auto &) {});
	};
	updates.match([&](const MTPDupdates &data) {
		for (const auto &update : data.vupdates().v) {
			takeUpdate(update);
		}
	}, [&](const MTPDupdatesCombined &data) {
		for (const auto &update : data.vupdates().v) {
			takeUpdate(update);
		}
	}, [&](const MTPDupdateShort &data) {
		takeUpdate(data.vupdate());
	}, [&](const MTPDupdateShortSentMessage &data) {
		if (randomIds.size() == 1) {
			mapped.emplace(uint64(randomIds.front().v), MsgId(data.vid().v));
		}
	}, [](const auto &) {});
	return mapped;
}

MessageIdsList SentMessageIds(
		const SendAction &action,
		const QVector<MTPlong> &randomIds,
		const MTPUpdates &updates) {
	const auto mapped = MapSentMessageIds(updates, randomIds);
	const auto session = &action.history->session();
	const auto peer = action.history->peer->id;
	auto result = MessageIdsList();
	result.reserve(randomIds.size());
	for (const auto &randomId : randomIds) {
		const auto i = mapped.find(uint64(randomId.v));
		auto item = static_cast<HistoryItem*>(nullptr);
		if (i != end(mapped)) {
			auto id = i->second;
			if (action.options.shortcutId) {
				id = session->data().shortcutMessages().localMessageId(id);
			} else if (action.options.scheduled) {
				const auto &scheduled = session->scheduledMessages();
				item = scheduled.lookupItem(peer, scheduled.localMessageId(id));
			}
			if (!action.options.scheduled) {
				item = session->data().message(FullMsgId(peer, id));
			}
		}
		result.push_back(item ? item->fullId() : FullMsgId());
	}
	return result;
}

} // namespace

bool MergeSendConfirmed(
		const MTPUpdates &updates,
		const QVector<MTPlong> &randomIds) {
	const auto mapped = MapSentMessageIds(updates, randomIds);
	return !randomIds.isEmpty() && ranges::all_of(randomIds, [&](const auto &id) {
		const auto i = mapped.find(uint64(id.v));
		return i != end(mapped) && i->second;
	});
}

SourceLinkTracker::SourceLinkTracker(
	not_null<Main::Session*> session,
	const std::vector<not_null<HistoryItem*>> &sources,
	std::shared_ptr<SelectedAction> progress)
: _session(session)
, _progress(std::move(progress)) {
	Expects(_progress != nullptr);
	for (const auto &item : sources) {
		_sources.emplace(item->fullId(), SourceMessageLink(item));
	}
}

void SourceLinkTracker::add(
		SendAction action,
		const MessageIdsList &sources,
		const QVector<MTPlong> &randomIds,
		const MTPUpdates &updates) {
	const auto destIds = SentMessageIds(action, randomIds, updates);
	const auto complete = !destIds.empty()
		&& sources.size() == destIds.size()
		&& ranges::all_of(destIds, [](const FullMsgId &id) {
			return bool(id.msg);
		});
	if (!complete) {
		const auto failed = _progress->add(
			tr::lng_selected_action_links(tr::now), 1);
		if (failed) {
			failed->fail(u"Destination messages missing from server response"_q);
		}
	}
	const auto n = std::min(int(sources.size()), int(destIds.size()));
	for (auto i = 0; i < n;) {
		const auto dest = _session->data().message(destIds[i]);
		if (!dest) {
			++i;
			continue;
		}
		auto target = Target{ action, destIds[i], { sources[i] } };
		auto till = i + 1;
		if (const auto groupId = dest->groupId()) {
			while (till < n) {
				const auto next = _session->data().message(destIds[till]);
				if (!next || next->groupId() != groupId) {
					break;
				}
				target.sources.push_back(sources[till++]);
			}
		}
		for (const auto &source : target.sources) {
			_copied.emplace(source);
		}
		_targets.push_back(std::move(target));
		i = till;
	}
}

void SourceLinkTracker::finish(bool deleteSources) {
	const auto self = shared_from_this();
	_progress->afterRequests([=] {
		if (!deleteSources || _progress->failed()) {
			_progress->skip(int(_copied.size()), u"Sources retained after incomplete send"_q);
			self->appendRetainedLinks();
			return;
		}
		CleanupMergedSources(
			_session,
			MessageIdsList(begin(_copied), end(_copied)),
			_progress,
			[self](const MessageIdsList &ids) {
				for (const auto &id : ids) {
					self->_deleted.emplace(id);
				}
			},
			false);
		_progress->afterRequests([self] {
			self->appendRetainedLinks();
		});
	});
}

void SourceLinkTracker::appendRetainedLinks() {
	for (const auto &target : _targets) {
		auto urls = std::vector<QString>();
		auto seen = base::flat_set<QString>();
		for (const auto &source : target.sources) {
			const auto i = _sources.find(source);
			if (_deleted.contains(source)
				|| i == end(_sources)
				|| i->second.isEmpty()
				|| !seen.emplace(i->second).second) {
				continue;
			}
			urls.push_back(i->second);
		}
		const auto footer = SourceLinkFooter(urls);
		if (footer.empty()) {
			continue;
		}
		const auto dest = _session->data().message(target.message);
		const auto tracked = TrackSelectedAction(
			_progress,
			tr::lng_selected_action_links(tr::now),
			1,
			SelectedActionPeer(target.action.history->peer));
		if (!dest) {
			if (tracked) {
				tracked->fail(u"Destination message no longer available"_q);
			}
			continue;
		}
		const auto combined = AppendSourceLinkFooter(dest->originalText(), footer);
		const auto media = dest->media();
		const auto captionLimit = _session->serverConfig().captionLengthMax;
		const auto now = base::unixtime::now();
		const auto canEdit = dest->allowsEdit(now);
		const auto captionable = media && media->allowsEditCaption();
		const auto textEditable = !media || media->webpage();
		auto action = target.action;
		action.progress = _progress;
		if (dest->isRegular()) {
			action.replyTo.messageId = target.message;
		}
		action.replyTo.topicRootId = dest->topicRootId();
		if (tracked) {
			tracked->start();
		}
		auto options = action.options;
		options.invertCaption = dest->invertMedia();
		if (canEdit
			&& captionable
			&& combined.text.size() <= captionLimit) {
			const auto requestId = EditCaption(dest, combined, options, [=] {
				if (tracked) {
					tracked->done();
				}
			}, [=](const QString &error) {
				if (tracked) {
					tracked->fail(error);
				}
				SendTextWithEntities(action, footer);
			});
			if (tracked) {
				tracked->observe(_session, requestId);
			}
		} else if (canEdit
			&& textEditable
			&& combined.text.size() <= AlbumMerge::kMessageLimit) {
			const auto requestId = EditTextMessage(
				dest,
				combined,
				Data::WebPageDraft{ .removed = true },
				options,
				[=](mtpRequestId) {
					if (tracked) {
						tracked->done();
					}
				},
				[=](const QString &error, mtpRequestId) {
					if (tracked) {
						tracked->fail(error);
					}
					SendTextWithEntities(action, footer);
				},
				false);
			if (tracked) {
				tracked->observe(_session, requestId);
			}
		} else {
			SendTextWithEntities(action, footer);
			if (tracked) {
				tracked->done();
			}
		}
	}
}

namespace {

void ForwardOneAsCopy(
		SendAction action,
		not_null<HistoryItem*> item,
		QString stage,
		Fn<void(FullMsgId, std::optional<MTP::Error>)> done) {
	const auto history = action.history;
	const auto peer = history->peer;
	const auto session = &history->session();
	const auto fromPeer = item->history()->peer;
	const auto sourceId = item->id;
	const auto sendAs = action.options.sendAs;
	using Flag = MTPmessages_ForwardMessages::Flag;
	auto sendFlags = MTPmessages_ForwardMessages::Flags(0);
	sendFlags |= Flag::f_drop_author;
	if (item->isEphemeral()) {
		sendFlags |= Flag::f_from_ephemeral;
	}
	if (sendAs) {
		sendFlags |= Flag::f_send_as;
	}
	if (ShouldSendSilent(peer, action.options)) {
		sendFlags |= Flag::f_silent;
	}
	if (action.options.scheduled) {
		sendFlags |= Flag::f_schedule_date;
		if (action.options.scheduleRepeatPeriod) {
			sendFlags |= Flag::f_schedule_repeat_period;
		}
	}
	if (action.options.shortcutId) {
		sendFlags |= Flag::f_quick_reply_shortcut;
	}
	if (action.options.effectId) {
		sendFlags |= Flag::f_effect;
	}
	const auto kGeneralId = Data::ForumTopic::kGeneralId;
	const auto topicRootId = action.replyTo.topicRootId;
	const auto monoforum = action.replyTo.monoforumPeerId;
	if (monoforum) {
		sendFlags |= Flag::f_reply_to;
	}
	const auto topMsgId = (topicRootId == kGeneralId)
		? MsgId(0)
		: topicRootId;
	if (topMsgId) {
		sendFlags |= Flag::f_top_msg_id;
	}
	const auto randomId = base::RandomValue<uint64>();
	history->owner().histories().sendPreparedMessage(
		history,
		FullReplyTo{ .topicRootId = topicRootId },
		uint64(0),
		[=](not_null<History*> history, FullReplyTo replyTo)
		-> Data::Histories::PreparedMessage {
			return MTPmessages_ForwardMessages(
				MTP_flags(sendFlags),
				fromPeer->input(),
				MTP_vector<MTPint>(1, MTP_int(sourceId)),
				MTP_vector<MTPlong>(1, MTP_long(randomId)),
				history->peer->input(),
				MTP_int(replyTo.topicRootId == kGeneralId ? MsgId() : replyTo.topicRootId),
				(monoforum
					? MTP_inputReplyToMonoForum(session->data().peer(monoforum)->input())
					: MTPInputReplyTo()),
				MTP_int(action.options.scheduled),
				MTP_int(action.options.scheduleRepeatPeriod),
				(sendAs ? sendAs->input() : MTP_inputPeerEmpty()),
				Data::ShortcutIdToMTP(session, action.options.shortcutId),
				MTP_long(action.options.effectId),
				MTPint(),
				MTP_long(0), // Temporary copies have no Stars spending approval.
				SuggestToMTP(action.options.suggest));
		},
		[=](const MTPUpdates &updates, const MTP::Response &) {
			const auto copied = SentMessageIds(
				action,
				{ MTP_long(randomId) },
				updates).front();
			if (!copied) {
				const auto error = MTP::Error::Local(
					u"COPY_MESSAGE_ID_MISSING"_q,
					u"Copy response did not identify the temporary message"_q);
				done(FullMsgId(), error);
				return;
			}
			done(copied, std::nullopt);
		},
		[=](const MTP::Error &error, const MTP::Response &) {
			done(FullMsgId(), error);
		}, action.progress->add(std::move(stage), 0));
}

void CopyMergeGroup(
		SendAction action,
		MessageIdsList sources,
		Fn<void(MergeFallbackResult)> done) {
	struct State {
		SendAction action;
		MessageIdsList sources;
		MergeFallbackResult result;
		int index = 0;
		Fn<void(MergeFallbackResult)> done;
	};
	const auto state = std::make_shared<State>(State{
		.action = std::move(action),
		.sources = std::move(sources),
		.done = std::move(done),
	});
	const auto session = &state->action.history->session();
	const auto sendNext = [=](const auto &self) -> void {
		if (state->result.error || state->index == int(state->sources.size())) {
			state->done(std::move(state->result));
			return;
		}
		const auto source = state->sources[state->index++];
		const auto item = session->data().message(source);
		if (!item || !item->allowsForward()) {
			state->result.error = MTP::Error::Local(
				u"SOURCE_UNAVAILABLE_OR_NOT_FORWARDABLE"_q,
				QString());
			state->done(std::move(state->result));
			return;
		}
		ForwardOneAsCopy(
			state->action,
			item,
			tr::lng_selected_action_fallback_copy(
				tr::now,
				lt_ready, QString::number(state->index),
				lt_total, QString::number(state->sources.size())),
			[=](FullMsgId id, std::optional<MTP::Error> error) {
			if (error) {
				state->result.error = std::move(error);
			} else {
				state->result.copies.push_back(id);
				const auto copied = session->data().message(id);
				const auto media = copied ? copied->media() : nullptr;
				if (!media || (!media->photo() && !media->document())) {
					state->result.error = MTP::Error::Local(
						u"COPIED_MEDIA_MISSING"_q,
						QString());
				} else {
					state->result.media.push_back(PrepareMergeInputMedia({
						.photo = media->photo(),
						.document = media->document(),
					}, state->action.options.mediaSpoiler));
				}
			}
			self(self);
		});
	};
	sendNext(sendNext);
}

} // namespace

void CleanupMergedSources(
		not_null<Main::Session*> session,
		const MessageIdsList &ids,
		std::shared_ptr<SelectedAction> progress,
		Fn<void(const MessageIdsList &)> deleted,
		bool includeBotChats) {
	auto byHistory = base::flat_map<not_null<History*>, QVector<MTPint>>();
	auto seen = base::flat_set<FullMsgId>();
	auto kept = 0;
	const auto now = base::unixtime::now();
	for (const auto &id : ids) {
		if (!seen.emplace(id).second) {
			continue;
		}
		const auto item = session->data().message(id);
		if (!item || !CanCleanup(item, now, includeBotChats)) {
			++kept;
			continue;
		}
		byHistory[item->history()].push_back(MTP_int(item->id));
	}
	for (const auto &[history, messageIds] : byHistory) {
		const auto peer = history->peer->id;
		session->data().histories().deleteMessages(
			history,
			messageIds,
			true,
			progress,
			QString(),
			[=](const QVector<MTPint> &confirmed) {
				auto ids = MessageIdsList();
				ids.reserve(confirmed.size());
				for (const auto &id : confirmed) {
					ids.emplace_back(peer, MsgId(id.v));
				}
				session->data().processMessagesDeleted(peer, confirmed);
				session->data().sendHistoryChangeNotifications();
				if (deleted) {
					deleted(ids);
				}
			});
	}
	if (progress) {
		progress->keepSources(kept);
	}
}

} // namespace Api
