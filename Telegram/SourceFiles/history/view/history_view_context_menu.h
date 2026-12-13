/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/unique_qptr.h"
#include "data/data_types.h"
#include "history/view/history_view_element.h"

namespace Data {
class Session;
struct ReactionId;
} // namespace Data

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Ui::Menu {
class ItemBase;
} // namespace Ui::Menu

namespace Ui {
class PopupMenu;
class Show;
enum class ReportReason;
} // namespace Ui

namespace Window {
class SessionNavigation;
class SessionController;
} // namespace Main

namespace HistoryView {

enum class Context : char;
enum class PointState : char;
class ListWidget;
class Element;
struct SelectedItem;
using SelectedItems = std::vector<SelectedItem>;

struct ContextMenuRequest {
	explicit ContextMenuRequest(
		not_null<Window::SessionNavigation*> navigation);

	const not_null<Window::SessionNavigation*> navigation;
	ClickHandlerPtr link;
	Element *view = nullptr;
	HistoryItem *item = nullptr;
	SelectedItems selectedItems;
	TextForMimeData selectedText;
	SelectedQuote quote;
	TextSelection editSelection;
	bool overSelection = false;
	bool overBackground = false;
	bool showSpecialMpv = false;
	PointState pointState = PointState();
};

base::unique_qptr<Ui::PopupMenu> FillContextMenu(
	not_null<ListWidget*> list,
	const ContextMenuRequest &request);

[[nodiscard]] TextSelection ResolveEditSelectionByClickingEntity(
	Element *view,
	HistoryItem *item,
	QPoint point,
	const ClickHandlerPtr &link);
void PopupAtHighlightedMessage(
	not_null<Ui::PopupMenu*> menu,
	not_null<QWidget*> list,
	QRect messageBounds,
	bool rightAligned,
	std::optional<int> reactionTop = std::nullopt);

void InsertPollHiddenResultsLabel(not_null<Ui::PopupMenu*> menu);
void InsertPollVoteRestrictionsLabel(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	not_null<PollData*> poll);

void AddPostLinkAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	Context context,
	Fn<void()> copied = nullptr);

void QuickCopySelectedMessages(
	not_null<Window::SessionController*> controller,
	MessageIdsList ids,
	Fn<void()> done);

void CopyPostLink(
	not_null<Window::SessionController*> controller,
	FullMsgId itemId,
	Context context,
	std::optional<TimeId> videoTimestamp = {});
void CopyPostLink(
	std::shared_ptr<Main::SessionShow> show,
	FullMsgId itemId,
	Context context,
	std::optional<TimeId> videoTimestamp = {});
void ViewAsJSON(
	not_null<Window::SessionController*> controller,
	FullMsgId itemId);
void ViewAsJSON(
	std::shared_ptr<Main::SessionShow> show,
	FullMsgId itemId);
void ViewAsEnhancedJSON(
	not_null<Window::SessionController*> controller,
	FullMsgId itemId);
void ViewAsEnhancedJSON(
	std::shared_ptr<Main::SessionShow> show,
	FullMsgId itemId);
void CopyStoryLink(
	std::shared_ptr<Main::SessionShow> show,
	FullStoryId storyId);
void FillPollOptionPage(
	not_null<Ui::PopupMenu*> menu,
	not_null<Data::Session*> owner,
	FullMsgId itemId,
	const QByteArray &pollOption,
	not_null<Window::SessionController*> controller,
	Fn<void()> replyToOption = nullptr);

void AttachPollOptionTabs(
	not_null<Ui::PopupMenu*> menu,
	QPoint desiredPosition);

[[nodiscard]] std::optional<QString> CurrentVoiceTimecode(FullMsgId itemId);
[[nodiscard]] rpl::producer<QString> VoiceTimecodeUpdates(FullMsgId itemId);

void AddPollActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<PollData*> poll,
	not_null<HistoryItem*> item,
	Context context,
	not_null<Window::SessionController*> controller,
	bool skipRetractVote = false,
	bool skipViewStats = false);
void AddGiftMessageAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	not_null<Window::SessionController*> controller);
void AddSaveSoundForNotifications(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	not_null<DocumentData*> document,
	not_null<Window::SessionController*> controller);
enum class WhoReactedMenuPart {
	Combined,
	WithoutReactions,
	ReactionsOnly,
};

void AddWhoReactedAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<QWidget*> context,
	not_null<HistoryItem*> item,
	not_null<Window::SessionController*> controller,
	WhoReactedMenuPart part = WhoReactedMenuPart::Combined);
void AddMessageDetailsAction(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item,
	Element *view,
	not_null<Window::SessionController*> controller);
void AddVideoPlaybackActions(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item,
	DocumentData *document,
	not_null<Window::SessionController*> controller,
	bool afterCopyLink = false);
[[nodiscard]] QString ContextMenuActionLabel(const QString &text);
[[nodiscard]] bool ContextMenuCopyShortcut(const QString &text);
void ApplyContextMenuShortcut(
	not_null<Ui::PopupMenu*> menu,
	not_null<Ui::Menu::ItemBase*> action,
	Qt::Key key);
void MaybeAddWhenEditedForwardedAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	not_null<Window::SessionController*> controller);
void ShowWhoReactedMenu(
	not_null<base::unique_qptr<Ui::PopupMenu>*> menu,
	QPoint position,
	not_null<QWidget*> context,
	not_null<HistoryItem*> item,
	const Data::ReactionId &id,
	not_null<Window::SessionController*> controller,
	rpl::lifetime &lifetime);
void ShowTagInListMenu(
	not_null<base::unique_qptr<Ui::PopupMenu>*> menu,
	QPoint position,
	not_null<QWidget*> context,
	const Data::ReactionId &id,
	not_null<Window::SessionController*> controller);
void AddCopyFilename(
	not_null<Ui::PopupMenu*> menu,
	not_null<DocumentData*> document,
	Fn<bool()> showCopyRestrictionForSelected);

enum class EmojiPacksSource {
	Message,
	Reaction,
	Tag,
	PollOption,
};
[[nodiscard]] std::vector<StickerSetIdentifier> CollectEmojiPacks(
	not_null<HistoryItem*> item,
	EmojiPacksSource source);
void AddEmojiPacksAction(
	not_null<Ui::PopupMenu*> menu,
	std::vector<StickerSetIdentifier> packIds,
	EmojiPacksSource source,
	not_null<Window::SessionController*> controller);
void AddEmojiPacksAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	EmojiPacksSource source,
	not_null<Window::SessionController*> controller);
void AddSelectRestrictionAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	bool addIcon);
void AddStickerSetOwnerActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<DocumentData*> document,
	HistoryItem* item);
void AddEphemeralMessageActions(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Ui::Show> show,
	not_null<HistoryItem*> item);
void AddEphemeralAboutAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item);

[[nodiscard]] TextWithEntities TransribedText(not_null<HistoryItem*> item);

[[nodiscard]] bool ItemHasTtl(HistoryItem *item);

} // namespace HistoryView
