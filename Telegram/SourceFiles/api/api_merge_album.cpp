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
#include "base/debug_log.h"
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

struct MergeAlbumMedia {
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
	Data::FileOrigin origin;
	FullMsgId sourceId;
};

struct MergeSendRequest {
	MergeAlbumMedia media;
	not_null<HistoryItem*> localItem;
	FullMsgId localId;
	uint64 randomId = 0;
	TextWithEntities caption;
};

struct MergeRefreshItem {
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
	Data::FileOrigin origin;
	QByteArray usedFileReference;
};

struct MergeFallbackResult {
	std::vector<MTPInputMedia> media;
	MessageIdsList copies;
	std::optional<MTP::Error> error;
};

void CopyMergeGroup(
	SendAction action,
	MessageIdsList sources,
	QString details,
	Fn<void(MergeFallbackResult)> done);

[[nodiscard]] QByteArray MediaFileReference(const MergeAlbumMedia &media) {
	if (media.photo) {
		return media.photo->fileReference();
	}
	return media.document ? media.document->fileReference() : QByteArray();
}

[[nodiscard]] QString DescribeMergeMedia(const MergeAlbumMedia &media) {
	auto result = u"src=%1/%2"_q.arg(
		media.sourceId.peer.value
	).arg(media.sourceId.msg.bare);
	const auto ref = MediaFileReference(media);
	if (media.photo) {
		result += u" photo=%1 ref=%2"_q.arg(media.photo->id).arg(ref.size());
	} else if (media.document) {
		result += u" doc=%1 video=%2 ref=%3"_q.arg(
			media.document->id
		).arg(media.document->isVideoFile() ? 1 : 0).arg(ref.size());
	}
	return result;
}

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

[[nodiscard]] std::vector<AlbumMerge::Batch> PrepareMergedAlbums(
		const std::vector<not_null<HistoryItem*>> &items) {
	if (items.empty()) {
		return {};
	}
	auto input = std::vector<AlbumMerge::Item>();
	input.reserve(items.size());
	auto albums = base::flat_map<MessageGroupId, int>();
	for (const auto item : items) {
		const auto kind = ClassifyMergeAlbumKind(item);
		auto &entry = input.emplace_back();
		entry.kind = kind;
		if (kind == MergeAlbumKind::Skip) {
			if (IsMergeAlbumTextItem(item)) {
				entry.text = item->originalText();
			}
			continue;
		}
		if (kind == MergeAlbumKind::PhotoVideo) {
			const auto media = item->media();
			if (const auto photo = media->photo()) {
				entry.photoId = photo->id;
			} else {
				entry.videoId = media->document()->id;
			}
		}
		if (const auto group = item->groupId()) {
			entry.source = albums.emplace(group, int(input.size()) - 1)
				.first->second;
		}
		entry.text = item->originalText();
	}
	return AlbumMerge::Prepare(
		input,
		Ui::MaxAlbumItems(),
		items.front()->history()->session().serverConfig().captionLengthMax);
}

void SendTextChunks(
		SendAction action,
		const std::vector<TextWithEntities> &chunks) {
	action.clearDraft = false;
	auto &api = action.history->session().api();
	for (const auto &chunk : chunks) {
		auto message = MessageToSend(action);
		message.textWithTags = {
			chunk.text,
			TextUtilities::ConvertEntitiesToTextTags(chunk.entities),
		};
		api.sendMessage(std::move(message), std::nullopt, [=](bool sent) {
			if (!sent && action.progress && !action.progress->failed()) {
				if (const auto failed = action.progress->add(
						tr::lng_selected_action_text(tr::now), 1)) {
					failed->fail(u"Album text was not sent"_q);
				}
			}
		});
	}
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
		QString details,
		MessageIdsList sources,
		std::shared_ptr<SourceLinkTracker> sourceLinks,
		Fn<void(QString)> done) {
	Expects(!items.empty());

	const auto history = action.history;
	const auto peer = history->peer;
	const auto session = &history->session();
	const auto api = &session->api();
	const auto multi = (items.size() > 1);
	LOG(("MergeAlbum: send dest=%1 method=%2 count=%3"
	).arg(peer->id.value
	).arg(multi ? "sendMultiMedia" : "sendMedia"
	).arg(items.size()));
	for (const auto &item : items) {
		LOG(("MergeAlbum:   %1").arg(DescribeMergeMedia(item)));
	}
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
		const auto localItem = items[i].photo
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
			.localItem = localItem,
			.localId = newId,
			.randomId = randomId,
			.caption = std::move(itemCaption),
		});
	}

	const auto tracked = TrackSelectedAction(action.progress,
		tr::lng_selected_action_merge(tr::now), int(items.size()),
		details);
	if (tracked) {
		tracked->start();
	}

	struct FallbackState {
		bool attempted = false;
		MergeFallbackResult result;
	};
	const auto fallback = std::make_shared<FallbackState>();
	const auto failRequest = [=](const MTP::Error &error, bool refreshed) {
		if (tracked) {
			tracked->fail(error);
		}
		if (action.progress && !fallback->result.copies.empty()) {
			action.progress->keepTemporaryCopies(
				int(fallback->result.copies.size()));
		}
		LOG(("MergeAlbum: fail dest=%1 method=%2 count=%3 error=%4 refreshed=%5"
		).arg(peer->id.value
		).arg(multi ? "sendMultiMedia" : "sendMedia"
		).arg(items.size()
		).arg(error.type()
		).arg(refreshed ? 1 : 0));
		for (const auto &item : requests) {
			if (tracked && fallback->attempted) {
				session->data().unregisterMessageRandomId(item.randomId);
				if (const auto local = session->data().message(item.localId)) {
					local->sendFailed();
					if (error.type() == u"TOPIC_CLOSED"_q) {
						if (const auto topic = local->topic()) {
							topic->setClosed(true);
						}
					}
				}
			} else {
				api->sendMessageFail(error, peer, item.randomId, item.localId);
			}
		}
		if (done) {
			done(error.type());
		}
	};

	auto refreshItems = std::vector<MergeRefreshItem>();
	refreshItems.reserve(requests.size());
	for (const auto &item : requests) {
		if (!item.media.origin) {
			continue;
		}
		refreshItems.push_back({
			.photo = item.media.photo,
			.document = item.media.document,
			.origin = item.media.origin,
			.usedFileReference = MediaFileReference(item.media),
		});
	}

	const auto performRequest = [=](const auto &repeatRequest, bool refreshed)
			-> void {
		const auto sendAs = action.options.sendAs;
		const auto finishOk = [=](const MTPUpdates &updates) {
			if (sourceLinks) {
				auto randomIds = QVector<MTPlong>();
				for (const auto &request : requests) {
					randomIds.push_back(MTP_long(request.randomId));
				}
				sourceLinks->add(action, sources, randomIds, updates, true);
			}
			if (fallback->attempted) {
				LOG(("MergeAlbum: fallback merged dest=%1 count=%2 cleanup=%3")
					.arg(peer->id.value).arg(requests.size())
					.arg(fallback->result.copies.size()));
				session->data().histories().deleteMessages(
					fallback->result.copies,
					true,
					action.progress,
					tr::lng_selected_action_fallback_cleanup(tr::now));
				if (tracked) {
					tracked->setStage(
						tr::lng_selected_action_fallback_cleanup(tr::now));
				}
			}
			if (tracked) {
				tracked->done();
			}
			LOG(("MergeAlbum: ok dest=%1 method=%2 count=%3 refreshed=%4"
			).arg(peer->id.value
			).arg(multi ? "sendMultiMedia" : "sendMedia"
			).arg(items.size()
			).arg(refreshed ? 1 : 0));
			if (done) {
				done(QString());
			}
		};
		const auto retryOrFail = [=](
				const MTP::Error &error,
				const MTP::Response &response) {
			if (fallback->attempted
				|| refreshed
				|| (error.code() != 400)
				|| !error.type().startsWith(u"FILE_REFERENCE_"_q)
				|| refreshItems.empty()) {
				const auto recoverable = (error.code() == 400)
					&& (error.type() == u"CHAT_FORWARDS_RESTRICTED"_q
						|| error.type().startsWith(u"FILE_REFERENCE_"_q));
				if (recoverable && !fallback->attempted) {
					fallback->attempted = true;
					if (tracked) {
						tracked->beginFallback(
							tr::lng_selected_action_fallback_prepare(tr::now));
						tracked->retry(error);
					}
					auto sources = MessageIdsList();
					for (const auto &request : requests) {
						sources.push_back(request.media.sourceId);
					}
					LOG(("MergeAlbum: fallback start dest=%1 count=%2 error=%3 context=%4")
						.arg(peer->id.value).arg(sources.size())
						.arg(error.type()).arg(details));
					CopyMergeGroup(
						action,
						std::move(sources),
						details,
						[=](MergeFallbackResult result) {
						fallback->result = std::move(result);
						if (fallback->result.error
							|| fallback->result.media.size() != requests.size()) {
							if (tracked) {
								tracked->setStage(
									tr::lng_selected_action_fallback_copy_failed(tr::now));
							}
							const auto error = fallback->result.error.value_or(
								MTP::Error::Local(
									u"MERGE_FALLBACK_COPY_FAILED"_q,
									u"COPIED_MEDIA_COUNT_MISMATCH"_q));
							failRequest(error, refreshed);
							return;
						}
						if (tracked) {
							tracked->setStage(
								tr::lng_selected_action_fallback_merge(tr::now));
						}
						LOG(("MergeAlbum: fallback retry dest=%1 count=%2")
							.arg(peer->id.value).arg(requests.size()));
						repeatRequest(repeatRequest, true);
					});
					return;
				}
				failRequest(error, refreshed);
				return;
			}
			if (tracked) {
				tracked->retry(error);
			}
			LOG(("MergeAlbum: file_reference retry dest=%1 error=%2 items=%3"
			).arg(peer->id.value
			).arg(error.type()
			).arg(refreshItems.size()));
			const auto changed = std::make_shared<bool>(false);
			const auto left = std::make_shared<int>(int(refreshItems.size()));
			for (const auto &refresh : refreshItems) {
				api->refreshFileReference(refresh.origin, [=](const auto &) {
					const auto now = refresh.photo
						? refresh.photo->fileReference()
						: refresh.document->fileReference();
					*changed = *changed || (now != refresh.usedFileReference);
					if (!--*left) {
						LOG(("MergeAlbum: file_reference result dest=%1 changed=%2"
						).arg(peer->id.value
						).arg(*changed ? 1 : 0));
						repeatRequest(repeatRequest, true);
					}
				});
			}
		};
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
				}, retryOrFail, tracked, false);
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
			}, retryOrFail, tracked, false);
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

MergeAlbumCounts CountMergedAlbums(
		const std::vector<not_null<HistoryItem*>> &items) {
	auto result = MergeAlbumCounts();
	for (const auto &group : PrepareMergedAlbums(items)) {
		++result.groups;
		result.media += int(group.media.size());
		result.texts += int(group.overflow.size());
	}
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

} // namespace

void SendMergedAlbums(
		SendAction action,
		const std::vector<not_null<HistoryItem*>> &items,
		Fn<void(MergeAlbumResult)> done,
		std::shared_ptr<SourceLinkTracker> sourceLinks) {
	action.clearDraft = false;
	struct Group {
		std::vector<MergeAlbumMedia> media;
		MessageIdsList sources;
		TextWithEntities caption;
		std::vector<TextWithEntities> overflow;
	};
	struct State {
		SendAction action;
		std::vector<Group> groups;
		MergeAlbumResult result;
		int index = 0;
		Fn<void(MergeAlbumResult)> done;
		std::shared_ptr<SourceLinkTracker> sourceLinks;
	};
	const auto state = std::make_shared<State>(State{
		.action = action,
		.done = std::move(done),
		.sourceLinks = std::move(sourceLinks),
	});
	auto skipped = int(items.size());
	auto mediaCount = 0;
	auto uniqueSources = base::flat_set<PeerId>();
	for (auto &batch : PrepareMergedAlbums(items)) {
		auto &group = state->groups.emplace_back();
		group.caption = std::move(batch.caption);
		group.overflow = std::move(batch.overflow);
		for (const auto i : batch.media) {
			const auto item = items[i];
			const auto media = item->media();
			group.media.push_back({
				.photo = media->photo(),
				.document = media->document(),
				.origin = item->fullId(),
				.sourceId = item->fullId(),
			});
		}
		for (const auto i : batch.sources) {
			const auto id = items[i]->fullId();
			group.sources.push_back(id);
			uniqueSources.emplace(id.peer);
		}
		mediaCount += int(group.media.size());
		skipped -= int(group.sources.size());
	}
	state->result.skipped = skipped;
	if (action.progress) {
		action.progress->skip(skipped, u"Unsupported media"_q);
	}
	LOG(("MergeAlbum: start dest=%1 selected=%2 media=%3 groups=%4 sources=%5 skipped=%6"
	).arg(action.history->peer->id.value
	).arg(items.size()
	).arg(mediaCount
	).arg(state->groups.size()
	).arg(int(uniqueSources.size())
	).arg(skipped));
	if (state->groups.empty()) {
		if (state->done) {
			state->done(std::move(state->result));
		}
		return;
	}
	state->action.history->session().api().sendAction(state->action);

	const auto sendNext = [=](const auto &self) -> void {
		if (state->index >= int(state->groups.size())) {
			state->action.history->session().api().finishForwarding(
				state->action);
			if (state->done) {
				state->done(std::move(state->result));
			}
			return;
		}
		const auto groupIndex = state->index++;
		auto &group = state->groups[groupIndex];
		const auto count = int(group.media.size());
		SendMergeGroup(
			state->action,
			std::move(group.media),
			std::move(group.caption),
			tr::lng_selected_action_merge_group(
				tr::now,
				lt_peer,
				SelectedActionPeer(state->action.history->peer),
				lt_ready,
				QString::number(groupIndex + 1),
				lt_total,
				QString::number(state->groups.size())),
			group.sources,
			state->sourceLinks,
			[=](QString error) {
			if (!error.isEmpty()) {
				LOG(("MergeAlbum: group fail dest=%1 index=%2/%3 error=%4"
				).arg(state->action.history->peer->id.value
				).arg(state->index
				).arg(state->groups.size()
				).arg(error));
				state->result.error = error;
				self(self);
				return;
			}
			state->result.sentMedia += count;
			if (count > 1) {
				++state->result.albumCount;
			}
			const auto &sent = state->groups[groupIndex];
			state->result.sentSourceIds.insert(
				state->result.sentSourceIds.end(),
				sent.sources.begin(),
				sent.sources.end());
			SendTextChunks(state->action, sent.overflow);
			self(self);
		});
	};
	sendNext(sendNext);
}

namespace {

MessageIdsList SentMessageIds(
		const SendAction &action,
		const QVector<MTPlong> &randomIds,
		const MTPUpdates &updates) {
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
		const MTPUpdates &updates,
		bool merged) {
	const auto destIds = SentMessageIds(action, randomIds, updates);
	const auto complete = !destIds.empty()
		&& (merged || sources.size() == destIds.size())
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
	if (merged) {
		_merged = true;
		for (const auto &id : destIds) {
			if (id.msg) {
				_targets.push_back({ action, id, sources });
				for (const auto &source : sources) {
					_copied.emplace(source);
				}
				break;
			}
		}
		return;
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
			_merged);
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

HistoryItem *FindCopiedMessage(
		const SendAction &action,
		const MTPUpdates &updates,
		uint64 randomId) {
	auto id = MsgId();
	const auto takeUpdate = [&](const MTPUpdate &update) {
		update.match([&](const MTPDupdateMessageID &data) {
			if (uint64(data.vrandom_id().v) == randomId) {
				id = MsgId(data.vid().v);
			}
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
	}, [](const auto &) {});
	if (!id) {
		return nullptr;
	}
	const auto session = &action.history->session();
	const auto peer = action.history->peer->id;
	if (action.options.shortcutId) {
		id = session->data().shortcutMessages().localMessageId(id);
	} else if (action.options.scheduled) {
		const auto &scheduled = session->scheduledMessages();
		return scheduled.lookupItem(peer, scheduled.localMessageId(id));
	}
	return session->data().message(FullMsgId(peer, id));
}

void ForwardOneAsCopy(
		SendAction action,
		not_null<HistoryItem*> item,
		QString stage,
		QString details,
		Fn<void(FullMsgId, std::optional<MTP::Error>)> done) {
	const auto history = action.history;
	const auto peer = history->peer;
	const auto session = &history->session();
	const auto fromPeer = item->history()->peer;
	const auto sourceId = item->id;
	const auto sendAs = action.options.sendAs;
	const auto tracked = TrackSelectedAction(
		action.progress,
		std::move(stage),
		1,
		std::move(details));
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
	const auto topMsgId = (topicRootId == kGeneralId)
		? MsgId(0)
		: topicRootId;
	if (topMsgId) {
		sendFlags |= Flag::f_top_msg_id;
	}
	const auto randomId = base::RandomValue<uint64>();
	const auto dest = peer->id;
	LOG(("MergeAlbum: copy dest=%1 src=%2/%3"
	).arg(dest.value
	).arg(item->history()->peer->id.value
	).arg(item->id.bare));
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
				MTP_int(replyTo.topicRootId),
				MTPInputReplyTo(),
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
			const auto copied = FindCopiedMessage(action, updates, randomId);
			if (!copied) {
				const auto error = MTP::Error::Local(
					u"COPY_MESSAGE_ID_MISSING"_q,
					u"Copy response did not identify the temporary message"_q);
				LOG(("MergeAlbum: copy fail dest=%1 src=%2/%3 error=%4")
					.arg(dest.value).arg(fromPeer->id.value)
					.arg(sourceId.bare).arg(error.type()));
				if (tracked) {
					tracked->fail(error);
				}
				done(FullMsgId(), error);
				return;
			}
			LOG(("MergeAlbum: copy ok dest=%1 src=%2/%3 copied=%4")
				.arg(dest.value).arg(fromPeer->id.value)
				.arg(sourceId.bare).arg(copied->id.bare));
			if (tracked) {
				tracked->done();
			}
			done(copied->fullId(), std::nullopt);
		},
		[=](const MTP::Error &error, const MTP::Response &) {
			const auto reason = u"%1 (%2): %3"_q.arg(error.type())
				.arg(error.code()).arg(error.description());
			LOG(("MergeAlbum: copy fail dest=%1 src=%2/%3 error=%4")
				.arg(dest.value).arg(fromPeer->id.value)
				.arg(sourceId.bare).arg(reason));
			if (tracked) {
				tracked->fail(error);
			}
			done(FullMsgId(), error);
		}, tracked, false);
}

void CopyMergeGroup(
		SendAction action,
		MessageIdsList sources,
		QString details,
		Fn<void(MergeFallbackResult)> done) {
	struct State {
		SendAction action;
		MessageIdsList sources;
		QString details;
		MergeFallbackResult result;
		int index = 0;
		Fn<void(MergeFallbackResult)> done;
	};
	const auto state = std::make_shared<State>(State{
		.action = std::move(action),
		.sources = std::move(sources),
		.details = std::move(details),
		.done = std::move(done),
	});
	const auto session = &state->action.history->session();
	const auto sendNext = [=](const auto &self) -> void {
		if (state->index == int(state->sources.size())) {
			state->done(std::move(state->result));
			return;
		}
		const auto source = state->sources[state->index++];
		const auto item = session->data().message(source);
		if (!item || !item->allowsForward()) {
			state->result.error = MTP::Error::Local(
				u"SOURCE_UNAVAILABLE_OR_NOT_FORWARDABLE"_q,
				u"%1/%2"_q.arg(source.peer.value).arg(source.msg.bare));
			LOG(("MergeAlbum: fallback source rejected dest=%1 error=%2")
				.arg(state->action.history->peer->id.value)
				.arg(state->result.error->type() + u": "_q
					+ state->result.error->description()));
			if (const auto rejected = TrackSelectedAction(
					state->action.progress,
					tr::lng_selected_action_fallback_copy_failed(tr::now),
					1,
					state->details)) {
				rejected->fail(*state->result.error);
			}
			self(self);
			return;
		}
		ForwardOneAsCopy(
			state->action,
			item,
			tr::lng_selected_action_fallback_copy(
				tr::now,
				lt_ready,
				QString::number(state->index),
				lt_total,
				QString::number(state->sources.size())),
			state->details + QChar(10) + SourceMessageLink(item),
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
						u"%1/%2"_q.arg(id.peer.value).arg(id.msg.bare));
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
		if (!item || !item->isRegular() || !item->canDelete()) {
			++kept;
			continue;
		}
		const auto peer = item->history()->peer;
		const auto user = peer->asUser();
		const auto botChat = includeBotChats
			&& user
			&& user->isBot()
			&& !user->isSupport()
			&& !user->isInaccessible();
		if (!peer->isChannel()
			&& !peer->isSelf()
			&& !botChat
			&& !item->canDeleteForEveryone(now)) {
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
