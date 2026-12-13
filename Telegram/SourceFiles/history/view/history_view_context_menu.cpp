/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_context_menu.h"

#include "api/api_attached_stickers.h"
#include "api/api_common.h"
#include "api/api_editing.h"
#include "api/api_global_privacy.h"
#include "api/api_merge_album.h"
#include "api/api_polls.h"
#include "api/api_report.h"
#include "api/api_ringtones.h"
#include "api/api_selected_action.h"
#include "api/api_sending.h"
#include "api/api_stickers_creator.h"
#include "api/api_suggest_post.h"
#include "api/api_toggling_media.h" // Api::ToggleFavedSticker
#include "api/api_transcribes.h"
#include "api/api_who_reacted.h"
#include "apiwrap.h"
#include "base/platform/base_platform_info.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "boxes/delete_messages_box.h"
#include "boxes/moderate_messages_box.h"
#include "boxes/pin_messages_box.h"
#include "boxes/report_messages_box.h"
#include "boxes/star_gift_box.h"
#include "boxes/sticker_set_box.h"
#include "boxes/stickers_box.h"
#include "boxes/translate_box.h"
#include "chat_helpers/message_field.h" // FactcheckFieldIniter.
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/enhanced_settings.h"
#include "core/file_utilities.h"
#include "core/mime_type.h"
#include "core/shortcuts.h"
#include "data/components/ephemeral_messages.h"
#include "data/components/factchecks.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_file_click_handler.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_messages.h"
#include "data/data_message_reactions.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "data/data_user.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/media/menu/history_view_poll_menu.h"
#include "history/view/media/history_view_media.h"
#include "history/view/media/history_view_save_document_action.h"
#include "history/view/media/history_view_web_page.h"
#include "history/view/reactions/history_view_reactions_list.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/history_view_reaction_preview.h"
#include "history/view/history_view_schedule_box.h"
#include "history/view/history_view_visit_actions.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/history_item_text.h"
#include "info/statistics/info_statistics_widget.h"
#include "info/info_memento.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_rich_message_html_export.h"
#include "lang/lang_keys.h"
#include "main/session/send_as_peers.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "media/streaming/media_streaming_boost.h"
#include "media/streaming/media_streaming_mpv.h"
#include "menu/menu_item_download_files.h"
#include "menu/menu_item_rate_transcribe.h"
#include "menu/menu_item_rate_transcribe_session.h"
#include "menu/menu_send.h"
#include "menu/menu_timecode_action.h"
#include "mtproto/details/mtproto_dump_to_json.h"
#include "settings/sections/settings_premium.h"
#include "iv/iv_instance.h"
#include "facades.h"
#include "tgw/tgw_log_box.h"
#include "tgw/tgw_selection.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/edit_factcheck_box.h"
#include "ui/boxes/report_box_graphics.h"
#include "ui/boxes/show_or_premium_box.h"
#include "ui/controls/delete_message_context_action.h"
#include "ui/controls/who_reacted_context_action.h"
#include "ui/effects/ripple_animation.h"
#include "ui/image/image.h"
#include "ui/layers/generic_box.h"
#include "ui/text/format_song_document_name.h"
#include "ui/text/format_values.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/menu/menu_common.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/widgets/menu/menu_multiline_action.h"
#include "ui/widgets/menu/menu_separator.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/pill_tabs.h"
#include "ui/widgets/popup_menu.h"
#include "ui/delayed_activation.h"
#include "ui/dynamic_image.h"
#include "ui/dynamic_thumbnails.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/rect.h"
#include "ui/ui_utility.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_peer_menu_contact.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QtEvents>

#include "data/data_saved_sublist.h"

namespace HistoryView {
namespace {

constexpr auto kBotApiChannelPrefix = uint64(1000000000000);

[[nodiscard]] PeerData *ResolveQuickCopyTarget(
		Main::Session &session,
		const QString &token) {
	const auto trimmed = token.trimmed();
	if (trimmed.compare(u"Saved Messages"_q, Qt::CaseInsensitive) == 0) {
		return session.user().get();
	}
	auto ok = false;
	auto peerId = PeerId();
	if (trimmed.startsWith('-')) {
		const auto absolute = trimmed.mid(1).toULongLong(&ok);
		if (!ok || !absolute) {
			return nullptr;
		}
		if (trimmed.startsWith(u"-100"_q)) {
			if (absolute <= kBotApiChannelPrefix) {
				return nullptr;
			}
			peerId = peerFromChannel(ChannelId(
				absolute - kBotApiChannelPrefix));
		} else {
			peerId = peerFromChat(ChatId(absolute));
		}
	} else {
		const auto userId = trimmed.toULongLong(&ok);
		if (!ok || !userId) {
			return nullptr;
		}
		peerId = peerFromUser(UserId(userId));
	}
	return session.data().peerLoaded(peerId);
}

[[nodiscard]] std::vector<not_null<Data::Thread*>> ResolveQuickCopyTargets(
		Main::Session &session,
		const QString &targets,
		int &skipped) {
	auto result = std::vector<not_null<Data::Thread*>>();
	auto added = std::vector<PeerId>();
	for (const auto &part : targets.split(QChar(','), Qt::SkipEmptyParts)) {
		const auto peer = ResolveQuickCopyTarget(session, part);
		if (!peer) {
			++skipped;
			continue;
		}
		auto duplicate = false;
		for (const auto &id : added) {
			if (id == peer->id) {
				duplicate = true;
				break;
			}
		}
		if (duplicate) {
			continue;
		}
		added.push_back(peer->id);
		result.push_back(peer->owner().history(peer));
	}
	return result;
}

class ContextMenuShortcutFilter final : public QObject {
public:
	ContextMenuShortcutFilter(
		not_null<Ui::PopupMenu*> menu,
		not_null<Ui::Menu::ItemBase*> action,
		Qt::Key key);

	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	const not_null<Ui::PopupMenu*> _menu;
	const not_null<Ui::Menu::ItemBase*> _action;
	const Qt::Key _key;

};

ContextMenuShortcutFilter::ContextMenuShortcutFilter(
		not_null<Ui::PopupMenu*> menu,
		not_null<Ui::Menu::ItemBase*> action,
		Qt::Key key)
: QObject(action)
, _menu(menu)
, _action(action)
, _key(key) {
}

bool ContextMenuShortcutFilter::eventFilter(QObject *watched, QEvent *event) {
	if (watched == nullptr || event->type() != QEvent::KeyPress) {
		return false;
	}
	const auto keyEvent = static_cast<QKeyEvent*>(event);
	const auto modifiers = keyEvent->modifiers() & ~Qt::KeypadModifier;
	if (keyEvent->isAutoRepeat()
		|| modifiers != Qt::NoModifier
		|| keyEvent->key() != _key
		|| !_action->isEnabled()
		|| !ranges::contains(_menu->menu()->items(), _action)) {
		return false;
	}
	_action->setClicked(Ui::Menu::TriggeredSource::Keyboard);
	return true;
}

} // namespace

void QuickCopySelectedMessages(
		not_null<Window::SessionController*> controller,
		MessageIdsList ids,
		Fn<void()> done) {
	const auto session = &controller->session();
	const auto show = controller->uiShow();
	if (ids.empty()) {
		return;
	}
	const auto first = session->data().message(ids[0]);
	if (!first) {
		return;
	}
	const auto targetsText = GetEnhancedString("quick_copy_targets").trimmed();
	if (targetsText.isEmpty()) {
		Api::ReportSelectedActionError(
			session,
			show,
			tr::lng_selected_quick_copy_to(tr::now),
			tr::lng_quick_copy_targets_none(tr::now));
		return;
	}

	auto skipped = 0;
	const auto targets = ResolveQuickCopyTargets(
		*session,
		targetsText,
		skipped);
	if (targets.empty()) {
		Api::ReportSelectedActionError(
			session,
			show,
			tr::lng_selected_quick_copy_to(tr::now),
			tr::lng_quick_copy_targets_none(tr::now));
		return;
	}

	const auto sourceHistory = first->history();
	const auto resolved = sourceHistory->resolveForwardDraft({
		.ids = ids,
		.options = Data::ForwardOptions::NoSenderNames,
	});
	if (resolved.items.empty()) {
		return;
	}

	auto sendTargets = std::vector<not_null<Data::Thread*>>();
	for (const auto &thread : targets) {
		const auto error = GetErrorForSending(
			thread,
			{ .forward = &resolved.items });
		if (error) {
			Api::ReportSelectedActionError(
				session,
				show,
				tr::lng_selected_quick_copy_to(tr::now),
				error.text);
			++skipped;
			continue;
		}
		sendTargets.push_back(thread);
	}
	if (sendTargets.empty()) {
		Api::ReportSelectedActionError(
			session,
			show,
			tr::lng_selected_quick_copy_to(tr::now),
			tr::lng_quick_copy_targets_none(tr::now));
		return;
	}

	const auto progress = Api::SelectedAction::Start(
		session,
		show,
		tr::lng_selected_quick_copy_to(tr::now),
		int(ids.size()));
	progress->skip(skipped, u"Unavailable destinations"_q);
	struct QuickCopyState {
		int requestsLeft = 0;
	};
	const auto state = std::make_shared<QuickCopyState>();
	state->requestsLeft = int(sendTargets.size());

	const auto sourceLinks = std::make_shared<Api::SourceLinkTracker>(
		session,
		resolved.items,
		progress);
	sourceLinks->finish(!skipped
		&& ranges::none_of(resolved.items, [](not_null<HistoryItem*> item) {
			return item->isSavedMusicItem();
		}));

	for (const auto &thread : sendTargets) {
		auto action = Api::SendAction(thread);
		action.clearDraft = false;
		action.generateLocal = false;
		action.progress = progress;
		auto copy = Data::ResolvedForwardDraft{
			.items = resolved.items,
			.options = resolved.options,
		};
		session->api().forwardMessages(
			std::move(copy),
			action,
			[=] {
				if (--state->requestsLeft) {
					return;
				}
				if (done) {
					done();
				}
				progress->finish();
			},
			sourceLinks);
	}
}

QString ContextMenuActionLabel(const QString &text) {
	const auto index = text.indexOf(QChar('\t'));
	return (index < 0) ? text : text.left(index);
}

bool ContextMenuCopyShortcut(const QString &text) {
	return (text == tr::lng_context_copy_link(tr::now))
		|| (text == tr::lng_context_copy_hashtag(tr::now));
}

void ApplyContextMenuShortcut(
		not_null<Ui::PopupMenu*> menu,
		not_null<Ui::Menu::ItemBase*> action,
		Qt::Key key) {
	action->setText(action->text() + u"\t"_q + QChar(int(key)));
	const auto filter = new ContextMenuShortcutFilter(
		menu,
		action,
		key);
	menu->installEventFilter(filter);
	menu->menu()->installEventFilter(filter);
}

namespace {

constexpr auto kRescheduleLimit = 20;
constexpr auto kTagNameLimit = 12;
constexpr auto kPublicPostLinkToastDuration = 4 * crl::time(1000);

const TextParseOptions kMenuTextOptions = {
	TextParseLinks,
	0,
	0,
	Qt::LayoutDirectionAuto,
};

/*
void LogDetailsMenuEvent(
		not_null<QEvent*> event,
		const char *target,
		not_null<Ui::PopupMenu*> root,
		not_null<Ui::PopupMenu*> submenu) {
	const auto type = event->type();
	if (type == QEvent::MouseButtonPress
		|| type == QEvent::MouseButtonRelease
		|| type == QEvent::MouseButtonDblClick) {
		if (root->isHidden() || submenu->isHidden()) {
			return;
		}
		const auto mouse = static_cast<QMouseEvent*>(event.get());
		const auto global = mouse->globalPosition().toPoint();
		const auto local = submenu->mapFromGlobal(global);
		const auto selected = submenu->menu()->findSelectedAction();
		LOG(("Message details: phase=input target=%1 type=%2 button=%3 "
			"source=%4 spontaneous=%5 accepted=%6 local=%7,%8 "
			"inside=%9 selected=%10 moved=%11 frozen=%12"
			).arg(target
			).arg(int(type)
			).arg(int(mouse->button())
			).arg(int(mouse->source())
			).arg(event->spontaneous()
			).arg(event->isAccepted()
			).arg(local.x()
			).arg(local.y()
			).arg(submenu->inner().contains(local)
			).arg(selected ? selected->index() : -1
			).arg(submenu->menu()->hasMouseMoved(global)
			).arg(submenu->menu()->mouseSelectionFrozen()));
	} else if (type == QEvent::Show
		|| type == QEvent::Hide
		|| type == QEvent::FocusOut
		|| type == QEvent::WindowDeactivate) {
		LOG(("Message details: phase=visibility target=%1 type=%2 "
			"root_hidden=%3 submenu_hidden=%4"
			).arg(target
			).arg(int(type)
			).arg(root->isHidden()
			).arg(submenu->isHidden()));
	}
}

void ObserveDetailsMenu(
		not_null<Ui::PopupMenu*> root,
		not_null<Ui::PopupMenu*> submenu) {
	LOG(("Message details: phase=setup diagnostics=1 rows=%1"
		).arg(submenu->actions().size()));
	const auto observe = [=](
			not_null<Ui::RpWidget*> widget,
			const char *target,
			bool visibility = false) {
		widget->events() | rpl::on_next([=](not_null<QEvent*> event) {
			const auto type = event->type();
			if (visibility
				|| type == QEvent::MouseButtonPress
				|| type == QEvent::MouseButtonRelease
				|| type == QEvent::MouseButtonDblClick) {
				LogDetailsMenuEvent(event, target, root, submenu);
			}
		}, submenu->lifetime());
	};
	observe(root, "root", true);
	observe(root->menu(), "root_inner");
	observe(submenu, "submenu", true);
	observe(submenu->menu(), "submenu_inner");
	base::install_event_filter(
		submenu,
		QCoreApplication::instance(),
		[=](not_null<QEvent*> event) {
			const auto type = event->type();
			if (type == QEvent::MouseButtonPress
				|| type == QEvent::MouseButtonRelease
				|| type == QEvent::MouseButtonDblClick) {
				LogDetailsMenuEvent(event, "application", root, submenu);
			}
			return base::EventFilterResult::Continue;
		});
	for (const auto action : submenu->actions()) {
		if (action->isSeparator()) {
			continue;
		}
		const auto row = submenu->menu()->itemForAction(action);
		if (!row) {
			continue;
		}
		observe(row, "row");
		row->clicks() | rpl::on_next([=](const Ui::Menu::CallbackData &data) {
			LOG(("Message details: phase=activate index=%1 source=%2"
				).arg(data.index).arg(int(data.source)));
		}, row->lifetime());
		const auto index = row->index();
		QObject::connect(action.get(), &QAction::triggered, submenu.get(), [=] {
			LOG(("Message details: phase=trigger index=%1").arg(index));
		});
	}
}
*/

void CopyDetailsValue(const QString &value) {
	const auto clipboard = QGuiApplication::clipboard();
	clipboard->setText(value);
	/*
	LOG(("Message details: phase=copy matched=%1"
		).arg(clipboard->text() == value));
	*/
	Ui::Toast::Show(tr::lng_text_copied(tr::now));
}

class TwoTextAction final : public Ui::Menu::ItemBase {
public:
	TwoTextAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const QString &text1,
		const QString &text2,
		Fn<void()> callback,
		const style::icon *icon,
		const style::icon *iconOver)
	: ItemBase(parent, st)

	, _st(st)
	, _icon(icon)
	, _iconOver(iconOver)
	, _text2(text2)
	, _height(st::ttlItemPadding.top()
		+ _st.itemStyle.font->height
		+ st::ttlItemTimerFont->height
		+ st::ttlItemPadding.bottom()) {
		setText(text1);
		setActionTriggered(std::move(callback));
		setAcceptBoth(true);
		fitToMenuWidth();

		paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(this);
			paint(p);
		}, lifetime());

		enableMouseSelecting();
		prepare(text1);
	}

	[[nodiscard]] bool isEnabled() const override {
		return true;
	}

	void handleKeyPress(not_null<QKeyEvent*> e) override {
		if (!isSelected()) {
			return;
		}
		const auto key = e->key();
		if (key == Qt::Key_Enter || key == Qt::Key_Return) {
			setClicked(Ui::Menu::TriggeredSource::Keyboard);
		}
	}

private:
	// void mousePressEvent(QMouseEvent *e) override;
	// void mouseReleaseEvent(QMouseEvent *e) override;

	[[nodiscard]] QPoint prepareRippleStartPosition() const override {
		return mapFromGlobal(QCursor::pos());
	}

	[[nodiscard]] QImage prepareRippleMask() const override {
		return Ui::RippleAnimation::RectMask(size());
	}

	[[nodiscard]] int contentHeight() const override {
		return _height;
	}

	void paint(QPainter &p) {
		const auto selected = isSelected();
		if (selected && _st.itemBgOver->c.alpha() < 255) {
			p.fillRect(0, 0, width(), _height, _st.itemBg);
		}
		p.fillRect(
			0,
			0,
			width(),
			_height,
			selected ? _st.itemBgOver : _st.itemBg);
		if (isEnabled()) {
			paintRipple(p, 0, 0);
		}

		const auto normalHeight = _st.itemPadding.top()
			+ _st.itemStyle.font->height
			+ _st.itemPadding.bottom();
		const auto deltaHeight = _height - normalHeight;
		if (const auto icon = selected ? _iconOver : _icon) {
			icon->paint(
				p,
				_st.itemIconPosition + QPoint(0, deltaHeight / 2),
				width());
		}

		p.setPen(selected ? _st.itemFgOver : _st.itemFg);
		_text1.drawLeftElided(
			p,
			_st.itemPadding.left(),
			st::ttlItemPadding.top(),
			_textWidth1,
			width());

		p.setFont(st::ttlItemTimerFont);
		p.setPen(selected ? _st.itemFgShortcutOver : _st.itemFgShortcut);
		Ui::DrawTextLeft(
			p,
			_st.itemPadding.left(),
			st::ttlItemPadding.top() + _st.itemStyle.font->height,
			width(),
			_text2);
	}

	void prepare(const QString &text1) {
		_text1.setMarkedText(_st.itemStyle, { text1 }, kMenuTextOptions);
		const auto textWidth1 = _text1.maxWidth();
		const auto textWidth2 = st::ttlItemTimerFont->width(_text2);
		const auto &padding = _st.itemPadding;
		const auto goodWidth = padding.left()
			+ std::max(textWidth1, textWidth2)
			+ padding.right();
		const auto w = std::clamp(
			goodWidth,
			_st.widthMin,
			_st.widthMax);
		_textWidth1 = w - (goodWidth - textWidth1);
		setMinWidth(w);
		update();
	}

	const style::Menu &_st;
	const style::icon *_icon;
	const style::icon *_iconOver;
	Ui::Text::String _text1;
	QString _text2;
	int _textWidth1 = 0;
	const int _height;

};

/*
void TwoTextAction::mousePressEvent(QMouseEvent *e) {
	LOG(("Message details: phase=row_press index=%1 button=%2 "
		"selected=%3 inside=%4"
		).arg(index()
		).arg(int(e->button())
		).arg(isSelected()
		).arg(rect().contains(e->pos())));
	ItemBase::mousePressEvent(e);
}

void TwoTextAction::mouseReleaseEvent(QMouseEvent *e) {
	LOG(("Message details: phase=row_release index=%1 button=%2"
		).arg(index()).arg(int(e->button())));
	ItemBase::mouseReleaseEvent(e);
}
*/

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> CreateTwoTextAction(
		not_null<Ui::Menu::Menu*> menu,
		const style::icon *icon,
		const QString &text1,
		const QString &text2,
		Fn<void()> callback = nullptr) {
	if (!callback) {
		const auto copy = text2;
		callback = [=] {
			CopyDetailsValue(copy);
		};
	}
	return base::make_unique_q<TwoTextAction>(
		menu,
		menu->st(),
		text1,
		text2,
		[callback = std::move(callback)] {
			// LOG(("Message details: phase=callback"));
			callback();
		},
		icon,
		icon);
}

[[nodiscard]] bool IsDetailsActionText(const QString &text) {
	return text == tr::lng_context_details(tr::now);
}

[[nodiscard]] bool IsPostLinkActionText(const QString &text) {
	const auto label = ContextMenuActionLabel(text);
	return (label == tr::lng_context_copy_message_link(tr::now))
		|| (label == tr::lng_context_copy_post_link(tr::now));
}

[[nodiscard]] int RateTranscribeInsertIndex(not_null<Ui::PopupMenu*> menu) {
	const auto &actions = menu->items();
	if (actions.empty()) {
		return 0;
	}
	if (IsPostLinkActionText(actions.front()->text())) {
		return (actions.size() > 1 && IsDetailsActionText(actions[1]->text()))
			? 2
			: 1;
	}
	return IsDetailsActionText(actions.front()->text()) ? 1 : 0;
}

[[nodiscard]] QString FormatDetailsDateTime(const QDateTime &date) {
	return date.isValid() ? Ui::FormatDateTime(date) : QString();
}

[[nodiscard]] QString DatacenterName(int dc) {
	const auto name = [=] {
		switch (dc) {
		case 1:
		case 3: return u"Miami FL, USA"_q;
		case 2:
		case 4: return u"Amsterdam, NL"_q;
		case 5: return u"Singapore, SG"_q;
		default: return u"UNKNOWN"_q;
		}
	}();
	return (dc < 1)
		? u"DC_UNKNOWN"_q
		: QString(u"DC%1, %2"_q).arg(dc).arg(name);
}

[[nodiscard]] int64 MediaSizeBytes(not_null<HistoryItem*> item) {
	const auto media = item->media();
	if (!media) {
		return -1;
	}
	const auto document = media->document();
	const auto photo = media->photo();
	if (document) {
		return document->size;
	} else if (photo && photo->hasVideo()) {
		auto size = int64(photo->videoByteSize(Data::PhotoSize::Large));
		if (size == 0) {
			size = photo->videoByteSize(Data::PhotoSize::Small);
		}
		if (size == 0) {
			size = photo->videoByteSize(Data::PhotoSize::Thumbnail);
		}
		return size;
	} else if (photo) {
		auto size = int64(photo->imageByteSize(Data::PhotoSize::Large));
		if (size == 0) {
			size = photo->imageByteSize(Data::PhotoSize::Small);
		}
		if (size == 0) {
			size = photo->imageByteSize(Data::PhotoSize::Thumbnail);
		}
		return size;
	}
	return -1;
}

[[nodiscard]] QString MediaUploadDate(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	if (!media) {
		return {};
	}
	const auto document = media->document();
	const auto photo = media->photo();
	const auto date = document && document->date
		? TimeId(document->date)
		: photo
		? photo->date()
		: TimeId(0);
	return date
		? FormatDetailsDateTime(base::unixtime::parse(date))
		: QString();
}

[[nodiscard]] QString MediaSizeText(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto size = MediaSizeBytes(not_null(item));
	return (size >= 0) ? Ui::FormatSizeText(size) : QString();
}

[[nodiscard]] QString MediaMime(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	if (!media) {
		return {};
	}
	if (const auto document = media->document()) {
		return document->mimeString();
	} else if (const auto photo = media->photo()) {
		return photo->hasVideo() ? u"video/mp4"_q : u"image/jpeg"_q;
	}
	return {};
}

[[nodiscard]] QString MediaName(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return document ? document->filename() : QString();
}

[[nodiscard]] QString MediaDocumentId(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return (document && document->id)
		? QString::number(quint64(document->id))
		: QString();
}

[[nodiscard]] QString ShortenFileName(const QString &name) {
	constexpr auto kMaxChars = 20;
	if (name.size() <= kMaxChars) {
		return name;
	}
	const auto ellipsis = u"…"_q;
	const auto lastDot = name.lastIndexOf(u'.');
	const auto hasExtension = (lastDot > 0) && (lastDot + 1 < name.size());
	const auto extension = hasExtension ? name.mid(lastDot) : QString();
	const auto prefixLen = kMaxChars - extension.size();
	if (prefixLen < 1) {
		return name.left(kMaxChars) + ellipsis;
	}
	return name.left(prefixLen) + ellipsis + extension;
}

[[nodiscard]] QString FormatResolution(QSize size) {
	return (size.isValid() && !size.isEmpty())
		? QString(u"%1x%2"_q).arg(size.width()).arg(size.height())
		: QString();
}

[[nodiscard]] QString MediaResolution(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	if (!media) {
		return {};
	}
	if (const auto document = media->document()) {
		return FormatResolution(document->dimensions);
	} else if (const auto photo = media->photo()) {
		auto size = photo->size(Data::PhotoSize::Large);
		if (!size) {
			size = photo->size(Data::PhotoSize::Small);
		}
		if (!size) {
			size = photo->size(Data::PhotoSize::Thumbnail);
		}
		return size ? FormatResolution(*size) : QString();
	}
	return {};
}

[[nodiscard]] QString MediaDC(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	if (!media) {
		return {};
	}
	if (const auto document = media->document()) {
		return DatacenterName(document->getDC());
	} else if (const auto photo = media->photo()) {
		return DatacenterName(photo->getDC());
	}
	return {};
}

[[nodiscard]] QString VideoCodec(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	const auto video = document ? document->video() : nullptr;
	return (document && document->isVideoFile() && video)
		? video->codec
		: QString();
}

[[nodiscard]] QString AverageVideoBitrate(HistoryItem *item) {
	if (!item) {
		return {};
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	if (!document
		|| (!document->isVideoFile() && !document->isVideoMessage())) {
		return {};
	}
	const auto bytesPerSecond = ::Media::Streaming::AveragePlaybackBytesPerSecond(
		document->size,
		document->duration());
	if (!bytesPerSecond) {
		return {};
	}
	const auto megabitsPerSecond = double(bytesPerSecond) * 8. / 1000000.;
	return u"%1 Mbps"_q.arg(QString::number(
		megabitsPerSecond,
		'f',
		(megabitsPerSecond < 10.) ? 2 : 1));
}

[[nodiscard]] uint64 UserIdFromPackId(uint64 id) {
	auto ownerId = id >> 32;
	if ((id >> 16) & 0xFF) {
		if (((id >> 16) & 0xFF) == 0x3F) {
			ownerId |= 0x80000000;
		}
	}
	if ((id >> 24) & 0xFF) {
		ownerId += 0x100000000;
	}
	return ownerId;
}

void AddPackOwnerRow(
		not_null<Ui::PopupMenu*> menu,
		uint64 packId,
		not_null<Window::SessionController*> controller) {
	if (!packId) {
		return;
	}
	const auto ownerId = UserIdFromPackId(packId);
	const auto peer = controller->session().data().peerLoaded(PeerId(ownerId));
	const auto value = peer
		? peer->name()
		: QString::number(ownerId);
	menu->addAction(CreateTwoTextAction(
		menu->menu(),
		&st::menuIconStickers,
		tr::lng_context_details_pack_owner(tr::now),
		value,
		[=] {
			if (peer) {
				controller->showPeerInfo(peer);
			} else {
				QGuiApplication::clipboard()->setText(QString::number(ownerId));
				Ui::Toast::Show(tr::lng_code_copied(tr::now));
			}
		}));
}

void FillDetailsSubmenu(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item,
		Element *view,
		not_null<Window::SessionController*> controller) {
	if (!item) {
		return;
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	const auto views = item->Get<HistoryMessageViews>();
	const auto forwarded = item->Get<HistoryMessageForwarded>();
	const auto edited = item->Get<HistoryMessageEdited>();
	const auto emojiPacks = CollectEmojiPacks(not_null(item), EmojiPacksSource::Message);
	const auto singleEmojiPackId = (emojiPacks.size() == 1)
		? emojiPacks.front().id
		: uint64(0);
	const auto messageId = QString::number(item->id.bare);
	const auto messageDate = base::unixtime::parse(item->date());
	const auto messageEditTime = view
		? view->displayedEditDate()
		: (edited ? edited->date : TimeId(0));
	const auto messageForwardTime = forwarded ? forwarded->originalDate : TimeId(0);
	const auto messageEditDate = messageEditTime
		? FormatDetailsDateTime(base::unixtime::parse(messageEditTime))
		: QString();
	const auto messageForwardDate = messageForwardTime
		? FormatDetailsDateTime(base::unixtime::parse(messageForwardTime))
		: QString();
	const auto messageViews = (item->hasViews() && item->viewsCount() > 0)
		? QString::number(item->viewsCount())
		: QString();
	const auto messageShares = (views && views->forwardsCount > 0)
		? QString::number(views->forwardsCount)
		: QString();
	const auto mediaUploadDate = MediaUploadDate(item);
	const auto mediaSize = MediaSizeText(item);
	const auto mediaMime = MediaMime(item);
	const auto mediaMimeName = [&] {
		if (mediaMime.isEmpty()) {
			return QString();
		}
		const auto mime = Core::MimeTypeForName(mediaMime);
		return mime.name().isEmpty() ? mediaMime : mime.name();
	}();
	const auto mediaName = MediaName(item);
	const auto mediaDocumentId = MediaDocumentId(item);
	const auto mediaResolution = MediaResolution(item);
	const auto mediaDC = MediaDC(item);
	const auto videoCodec = VideoCodec(item);
	const auto averageVideoBitrate = AverageVideoBitrate(item);
	const auto hasAnyPostField = !messageViews.isEmpty() || !messageShares.isEmpty();
	const auto hasAnyMediaField = !mediaUploadDate.isEmpty()
		|| !mediaSize.isEmpty()
		|| !mediaMimeName.isEmpty()
		|| !mediaName.isEmpty()
		|| !mediaDocumentId.isEmpty()
		|| !mediaResolution.isEmpty()
		|| !mediaDC.isEmpty()
		|| !videoCodec.isEmpty()
		|| !averageVideoBitrate.isEmpty();
	if (hasAnyPostField) {
		if (!messageViews.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconShowInChat,
				tr::lng_context_details_views(tr::now),
				messageViews));
		}
		if (!messageShares.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconViewReplies,
				tr::lng_context_details_shares(tr::now),
				messageShares));
		}
		menu->addSeparator(&st::expandedMenuSeparator);
	}
	menu->addAction(CreateTwoTextAction(
		menu->menu(),
		&st::menuIconInfo,
		tr::lng_context_details_id(tr::now),
		messageId));
	menu->addAction(CreateTwoTextAction(
		menu->menu(),
		&st::menuIconSchedule,
		tr::lng_context_details_date(tr::now),
		FormatDetailsDateTime(messageDate)));
	if (!messageEditDate.isEmpty()) {
		menu->addAction(CreateTwoTextAction(
			menu->menu(),
			&st::menuIconEdit,
			tr::lng_context_details_edit_date(tr::now),
			messageEditDate));
	}
	if (!messageForwardDate.isEmpty()) {
		menu->addAction(CreateTwoTextAction(
			menu->menu(),
			&st::menuIconTTL,
			tr::lng_context_details_forward_date(tr::now),
			messageForwardDate));
	}
	if (media && hasAnyMediaField) {
		menu->addSeparator(&st::expandedMenuSeparator);
		if (!mediaUploadDate.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconSchedule,
				tr::lng_context_details_upload_date(tr::now),
				mediaUploadDate));
		}
		if (!mediaSize.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconDownload,
				tr::lng_context_details_file_size(tr::now),
				mediaSize));
		}
		if (!mediaMimeName.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconShowAll,
				tr::lng_context_details_mime_type(tr::now),
				mediaMimeName));
		}
		if (!mediaName.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconEdit,
				tr::lng_context_details_file_name(tr::now),
				ShortenFileName(mediaName),
				[=] {
					CopyDetailsValue(mediaName);
				}));
		}
		if (!mediaDocumentId.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconInfo,
				tr::lng_context_details_file_id(tr::now),
				mediaDocumentId));
		}
		if (!mediaResolution.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconStats,
				tr::lng_context_details_resolution(tr::now),
				mediaResolution));
		}
		if (!videoCodec.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconShowAll,
				tr::lng_context_details_video_codec(tr::now),
				videoCodec));
		}
		if (!averageVideoBitrate.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconStats,
				tr::lng_context_details_average_bitrate(tr::now),
				averageVideoBitrate));
		}
		if (!mediaDC.isEmpty()) {
			menu->addAction(CreateTwoTextAction(
				menu->menu(),
				&st::menuIconBoosts,
				tr::lng_context_details_datacenter(tr::now),
				mediaDC));
		}
		if (document && document->sticker() && document->sticker()->set.id) {
			AddPackOwnerRow(menu, document->sticker()->set.id, controller);
		}
	}
	if (singleEmojiPackId
		&& (!document
			|| !document->sticker()
			|| document->sticker()->set.id != singleEmojiPackId)) {
		AddPackOwnerRow(menu, singleEmojiPackId, controller);
	}
}

void AddRateTranscribeAction(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item) {
	if (!item || !Menu::HasRateTranscribeItem(item) || menu->empty()) {
		return;
	}
	menu->insertAction(
		RateTranscribeInsertIndex(menu),
		base::make_unique_q<Menu::RateTranscribe>(
			menu,
			menu->st().menu,
			Menu::RateTranscribeCallbackFactory(item)));
}


class RevertAction final : public Ui::Menu::ItemBase {
public:
	RevertAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		Fn<void()> callback);

	void handleKeyPress(not_null<QKeyEvent*> e) override;

private:
	QPoint prepareRippleStartPosition() const override;
	QImage prepareRippleMask() const override;

	int contentHeight() const override;

	void prepare();
	[[nodiscard]] int countAboutWidth(int outerWidth) const;
	void resizeToMenuWidth(int width);
	void paint(QPainter &p);

	const style::Menu &_st;

	Ui::Text::String _text;
	Ui::Text::String _about = { 1 };
	int _textWidth = 0;
	int _aboutWidth = 0;
	int _height = 0;

};

RevertAction::RevertAction(
	not_null<Ui::Menu::Menu*> parent,
	const style::Menu &st,
	Fn<void()> callback)
: ItemBase(parent, st)
, _st(st) {
	setAcceptBoth(true);
	prepare();
	setActionTriggered(std::move(callback));

	parent->widthValue(
	) | rpl::on_next([=](int width) {
		if (width > 0) {
			resizeToMenuWidth(width);
		}
	}, lifetime());

	paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(this);
		paint(p);
	}, lifetime());

	enableMouseSelecting();
}

void RevertAction::prepare() {
	_text.setText(
		_st.itemStyle,
		tr::lng_ephemeral_revert(tr::now),
		kPlainTextOptions);
	_about.setText(
		st::historyRevertItemAboutStyle,
		tr::lng_ephemeral_revert_about(tr::now),
		kPlainTextOptions);

	const auto &padding = _st.itemPadding;
	const auto added = padding.left() + padding.right();
	const auto goodWidth = added
		+ std::max(_text.maxWidth(), countAboutWidth(_st.widthMax));
	const auto w = std::clamp(goodWidth, _st.widthMin, _st.widthMax);
	setMinWidth(w);
	resizeToMenuWidth(w);
}

int RevertAction::countAboutWidth(int outerWidth) const {
	const auto &padding = _st.itemPadding;
	const auto added = padding.left() + padding.right();
	const auto available = std::max(outerWidth - added, 1);
	return Ui::Text::CountOptimalTextSize(
		_about,
		std::min(std::max(_st.widthMin - added, 1), available),
		available).width();
}

void RevertAction::resizeToMenuWidth(int width) {
	const auto &padding = _st.itemPadding;
	const auto added = padding.left() + padding.right();
	_textWidth = std::max(width - added, 1);
	_aboutWidth = countAboutWidth(width);
	_height = st::ttlItemPadding.top()
		+ _st.itemStyle.font->height
		+ _about.countHeight(_aboutWidth)
		+ st::ttlItemPadding.bottom();
	resize(width, contentHeight());
	update();
}

void RevertAction::paint(QPainter &p) {
	const auto selected = isSelected();
	if (selected && _st.itemBgOver->c.alpha() < 255) {
		p.fillRect(0, 0, width(), _height, _st.itemBg);
	}
	p.fillRect(0, 0, width(), _height, selected ? _st.itemBgOver : _st.itemBg);
	if (isEnabled()) {
		paintRipple(p, 0, 0);
	}

	const auto normalHeight = _st.itemPadding.top()
		+ _st.itemStyle.font->height
		+ _st.itemPadding.bottom();
	const auto deltaHeight = _height - normalHeight;
	st::menuIconRestoreAttention.paint(
		p,
		_st.itemIconPosition + QPoint(0, deltaHeight / 2),
		width());

	p.setPen(selected ? _st.itemFgOver : _st.itemFg);
	_text.drawLeftElided(
		p,
		_st.itemPadding.left(),
		st::ttlItemPadding.top(),
		_textWidth,
		width());
	_about.drawLeft(
		p,
		_st.itemPadding.left(),
		st::ttlItemPadding.top() + _st.itemStyle.font->height,
		_aboutWidth,
		width());
}

QPoint RevertAction::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos());
}

QImage RevertAction::prepareRippleMask() const {
	return Ui::RippleAnimation::RectMask(size());
}

int RevertAction::contentHeight() const {
	return _height;
}

void RevertAction::handleKeyPress(not_null<QKeyEvent*> e) {
	if (!isSelected()) {
		return;
	}
	const auto key = e->key();
	if (key == Qt::Key_Enter || key == Qt::Key_Return) {
		setClicked(Ui::Menu::TriggeredSource::Keyboard);
	}
}

bool HasEditMessageAction(
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	const auto item = request.item;
	const auto context = list->elementContext();
	if (!item
		|| item->isSending()
		|| item->hasFailed()
		|| item->isEditingMedia()
		|| !request.selectedItems.empty()
		|| (context != Context::History
			&& context != Context::Replies
			&& context != Context::ShortcutMessages
			&& context != Context::WelcomeMessages
			&& context != Context::ScheduledTopic
			&& context != Context::Monoforum)) {
		return false;
	}
	const auto peer = item->history()->peer;
	if (const auto channel = peer->asChannel()) {
		if (!channel->isMegagroup() && !channel->canEditMessages()) {
			return false;
		}
	}
	return true;
}

void SavePhotoToFile(not_null<PhotoData*> photo) {
	const auto media = photo->activeMediaView();
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	}

	const auto image = media->image(Data::PhotoSize::Large)->original(); // clazy:exclude=unused-non-trivial-variable
	FileDialog::GetWritePath(
		Core::App().getFileDialogParent(),
		tr::lng_save_photo(tr::now),
		u"JPEG Image (*.jpg);;"_q + FileDialog::AllFilesFilter(),
		filedialogDefaultName(u"photo"_q, u".jpg"_q),
		crl::guard(&photo->session(), [=](const QString &result) {
			if (!result.isEmpty()) {
				media->saveToFile(result);
			}
		}));
}

void CopyImage(not_null<PhotoData*> photo) {
	const auto media = photo->activeMediaView();
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	}
	media->setToClipboard();
}

void ShowStickerPackInfo(
		not_null<DocumentData*> document,
		not_null<ListWidget*> list) {
	StickerSetBox::Show(list->controller()->uiShow(), document);
}

void ToggleFavedSticker(
		not_null<Window::SessionController*> controller,
		not_null<DocumentData*> document,
		FullMsgId contextId) {
	Api::ToggleFavedSticker(controller->uiShow(), document, contextId);
}

void AddPhotoActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<PhotoData*> photo,
		HistoryItem *item,
		not_null<ListWidget*> list) {
	const auto contextId = item ? item->fullId() : FullMsgId();
	if (!list->hasCopyMediaRestriction(item)) {
		menu->addAction(
			tr::lng_context_save_image(tr::now),
			base::fn_delayed(
				st::defaultDropdownMenu.menu.ripple.hideDuration,
				&photo->session(),
				[=] { SavePhotoToFile(photo); }),
			&st::menuIconSaveImage);
		menu->addAction(tr::lng_context_copy_image(tr::now), [=] {
			const auto item = photo->owner().message(contextId);
			if (item && !list->showCopyMediaRestriction(item)) {
				CopyImage(photo);
			}
		}, &st::menuIconCopy);
	}
	if (photo->hasAttachedStickers()) {
		const auto controller = list->controller();
		auto callback = [=] {
			auto &attached = photo->session().api().attachedStickers();
			attached.requestAttachedStickerSets(controller, photo);
		};
		menu->addAction(
			tr::lng_context_attached_stickers(tr::now),
			std::move(callback),
			&st::menuIconStickers);
	}
}

void SaveGif(
		not_null<Window::SessionController*> controller,
		FullMsgId itemId) {
	if (const auto item = controller->session().data().message(itemId)) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				Api::ToggleSavedGif(
					controller->uiShow(),
					document,
					item->fullId(),
					true);
			}
		}
	}
}

void OpenGif(not_null<ListWidget*> list, FullMsgId itemId) {
	const auto controller = list->controller();
	if (const auto item = controller->session().data().message(itemId)) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				list->elementOpenDocument(document, itemId, true);
			}
		}
	}
}

void ShowInFolder(not_null<DocumentData*> document) {
	const auto filepath = document->filepath(true);
	if (!filepath.isEmpty()) {
		File::ShowInFolder(filepath);
	}
}

void AddDocumentActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<DocumentData*> document,
		HistoryItem *item,
		not_null<ListWidget*> list) {
	if (document->loading()) {
		menu->addAction(tr::lng_context_cancel_download(tr::now), [=] {
			document->cancel();
		}, &st::menuIconCancel);
		return;
	}
	const auto controller = list->controller();
	const auto contextId = item ? item->fullId() : FullMsgId();
	const auto session = &document->session();
	if (item && document->isGifv()) {
		const auto notAutoplayedGif = !Data::AutoDownload::ShouldAutoPlay(
			document->session().settings().autoDownload(),
			item->history()->peer,
			document);
		if (notAutoplayedGif) {
			const auto weak = base::make_weak(list.get());
			menu->addAction(tr::lng_context_open_gif(tr::now), [=] {
				if (const auto strong = weak.get()) {
					OpenGif(strong, contextId);
				}
			}, &st::menuIconShowInChat);
		}
		if (!list->hasCopyMediaRestriction(item)) {
			menu->addAction(tr::lng_context_save_gif(tr::now), [=] {
				SaveGif(list->controller(), contextId);
			}, &st::menuIconGif);
		}
	}
	if (document->sticker() && document->sticker()->set) {
		menu->addAction(
			(document->isStickerSetInstalled()
				? tr::lng_context_pack_info(tr::now)
				: tr::lng_context_pack_add(tr::now)),
			[=] { ShowStickerPackInfo(document, list); },
			&st::menuIconStickers);
	}
	const auto sending = item && item->isSending();
	if (!sending && document->sticker() && !document->sticker()->set) {
		Api::AddAddToOwnedSetAction(
			Ui::Menu::CreateAddActionCallback(menu),
			controller->uiShow(),
			document);
	}
	if (!sending && document->sticker()) {
		const auto isFaved = document->owner().stickers().isFaved(document);
		menu->addAction(
			(isFaved
				? tr::lng_faved_stickers_remove(tr::now)
				: tr::lng_faved_stickers_add(tr::now)),
			[=] { ToggleFavedSticker(controller, document, contextId); },
			isFaved ? &st::menuIconUnfave : &st::menuIconFave);
	}
	if (!document->filepath(true).isEmpty()) {
		menu->addAction(
			(Platform::IsMac()
				? tr::lng_context_show_in_finder(tr::now)
				: tr::lng_context_show_in_folder(tr::now)),
			[=] { ShowInFolder(document); },
			&st::menuIconShowInFolder);
	}
	if (document->hasAttachedStickers()) {
		const auto controller = list->controller();
		auto callback = [=] {
			auto &attached = session->api().attachedStickers();
			attached.requestAttachedStickerSets(controller, document);
		};
		menu->addAction(
			tr::lng_context_attached_stickers(tr::now),
			std::move(callback),
			&st::menuIconStickers);
	}
	if (item && !list->hasCopyMediaRestriction(item)) {
		const auto controller = list->controller();
		AddSaveSoundForNotifications(menu, item, document, controller);
	}
	AddSaveDocumentAction(menu, item, document, list);
	AddCopyFilename(
		menu,
		document,
		[=] { return list->showCopyRestrictionForSelected(); });
}

void AddPostLinkAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_message_context_copy_link")) {
		return;
	}
	const auto item = request.item;
	if (!item
		|| !item->hasDirectLink()
		|| IsAnchoredEphemeral(item)
		|| request.pointState == PointState::Outside) {
		return;
	} else if (request.link
		&& !request.link->copyToClipboardContextItemText().isEmpty()) {
		return;
	}
	const auto itemId = item->fullId();
	AddPostLinkAction(
		menu,
		request.navigation->parentController(),
		item,
		(request.view ? request.view->context() : Context::History),
		[=] { ReportVisitPostLinkCopy(list, itemId); });
}

MessageIdsList ExtractIdsList(const SelectedItems &items) {
	return ranges::views::all(
		items
	) | ranges::views::transform(
		&SelectedItem::msgId
	) | ranges::to_vector;
}

bool AddForwardSelectedAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_forward")) {
			return false;
		}
		if (!request.overSelection || request.selectedItems.empty()) {
			return false;
		}
	if (!ranges::all_of(request.selectedItems, &SelectedItem::canForward)) {
		return false;
	}

	menu->addAction(tr::lng_context_forward_selected(tr::now), [=] {
		const auto weak = base::make_weak(list);
		Window::ShowNewForwardMessagesBox(
			request.navigation,
			ExtractIdsList(request.selectedItems),
			false,
			[=] {
				if (const auto strong = weak.get()) {
					strong->cancelSelection();
				}
			});
	}, &st::menuIconForward);
	menu->addAction(tr::lng_context_forward_selected_no_quote(tr::now), [=] {
		const auto weak = base::make_weak(list);
		Window::ShowNewForwardMessagesBox(
				request.navigation,
				ExtractIdsList(request.selectedItems),
				true,
				[=] {
					if (const auto strong = weak.get()) {
						strong->cancelSelection();
					}
				});
	}, &st::menuIconForward);
	menu->addAction(tr::lng_forward_to_saved_message(tr::now), [=] {
		const auto weak = base::make_weak(list);
		const auto items = ExtractIdsList(request.selectedItems);
		const auto item = request.navigation->session().data().message(items[0]);
		const auto api = &item->history()->peer->session().api();
		const auto session = &item->history()->peer->session();
		const auto self = api->session().user()->asUser();
		auto msgItems = session->data().idsToItems(items);

		auto action = Api::SendAction(item->history()->peer->owner().history(self));
		action.clearDraft = false;
		action.generateLocal = false;

		const auto history = item->history()->peer->owner().history(self);
		auto resolved = history->resolveForwardDraft(Data::ForwardDraft{ .ids = items });

		api->forwardMessages(std::move(resolved), action, [=] {
			Ui::Toast::Show(tr::lng_share_done(tr::now));

			if (const auto strong = weak.get()) {
				strong->cancelSelection();
			}
		});
	}, &st::menuIconFave);
	return true;
}

bool AddForwardMessageAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_message_context_forward")) {
		return false;
	}
	const auto item = request.item;
	if (!request.selectedItems.empty()) {
		return false;
	} else if (!item
		|| !item->allowsForward()
		|| IsAnchoredEphemeral(item)) {
		return false;
	}
	const auto owner = &item->history()->owner();
	const auto asGroup = (request.pointState != PointState::GroupPart);
	if (asGroup) {
		if (const auto group = owner->groups().find(item)) {
			if (!ranges::all_of(group->items, &HistoryItem::allowsForward)) {
				return false;
			}
		}
	}
	const auto itemId = item->fullId();
	auto fwdSubmenu = std::make_unique<Ui::PopupMenu>(list, st::popupMenuWithIcons);
	fwdSubmenu->addAction(tr::lng_context_forward_msg_old(tr::now), [=] {
		if (const auto item = owner->message(itemId)) {
			const auto weak = base::make_weak(list);
			Window::ShowForwardMessagesBox(
				request.navigation,
				(asGroup
					? owner->itemOrItsGroup(item)
					: MessageIdsList{ 1, itemId }),
				[=] {
					if (const auto strong = weak.get()) {
						strong->cancelSelection();
					}
				});
		}
		}, &st::menuIconForward);
	fwdSubmenu->addAction(tr::lng_context_forward_msg(tr::now), [=] {
		if (const auto item = owner->message(itemId)) {
			const auto weak = base::make_weak(list);
			Window::ShowNewForwardMessagesBox(
				request.navigation,
				(asGroup
					? owner->itemOrItsGroup(item)
					: MessageIdsList{ 1, itemId }), false,
				[=] {
					if (const auto strong = weak.get()) {
						strong->cancelSelection();
					}
				});
		}
	}, &st::menuIconForward);
	fwdSubmenu->addAction(tr::lng_context_forward_msg_no_quote(tr::now), [=] {
		if (const auto item = owner->message(itemId)) {
			const auto weak = base::make_weak(list);
			Window::ShowNewForwardMessagesBox(
					request.navigation,
					(asGroup
					 ? owner->itemOrItsGroup(item)
					 : MessageIdsList{ 1, itemId }),
					true, 
					[=] {
					if (const auto strong = weak.get()) {
						strong->cancelSelection();
					}
				});
		}
	}, &st::menuIconForward);
	if (item->allowsForward()) {
		fwdSubmenu->addAction(tr::lng_forward_to_saved_message(tr::now), [=] {
			if (item->id <= 0) return;
			const auto api = &item->history()->peer->session().api();
			auto action = Api::SendAction(item->history()->peer->owner().history(api->session().user()->asUser()));
			action.clearDraft = false;
			action.generateLocal = false;

			const auto history = item->history()->peer->owner().history(api->session().user()->asUser());
			auto resolved = history->resolveForwardDraft(Data::ForwardDraft{ .ids = MessageIdsList(1, itemId) });

			api->forwardMessages(std::move(resolved), action, [] {
				Ui::Toast::Show(tr::lng_share_done(tr::now));
				});
			}, &st::menuIconFave);
	}
	if (!fwdSubmenu->empty()) {
		menu->addAction(tr::lng_context_forward(tr::now), std::move(fwdSubmenu), &st::menuIconForward);
	}
	return true;
}

void AddMsgsFromUserAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest& request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_show_messages_from")) {
			return;
		}
		const auto item = request.item;
		if (!request.selectedItems.empty() || !item) {
			return;
	}
	const auto peer = item->history()->peer;
	if (peer->isChat() || peer->isMegagroup()) {
		const auto msgSigned = item->Get<HistoryMessageSigned>();
		if (msgSigned) {
			menu->addAction(tr::lng_context_show_messages_from(tr::now), [=] {
				App::searchByHashtag(msgSigned->author, peer, item->from());
			}, &st::menuIconInfo);
		} else {
			menu->addAction(tr::lng_context_show_messages_from(tr::now), [=] {
				App::searchByHashtag(QString(), peer, item->from());
			}, &st::menuIconInfo);
		}
	}
}

Api::SendAction prepareSendAction(
		History *history, Api::SendOptions options) {
	auto result = Api::SendAction(history, options);
	result.replyTo = FullReplyTo();
	if (history->peer->isUser()) {
		result.options.sendAs = nullptr;
	}
	return result;
}

void AddRepeaterAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest& request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_repeater")) {
			return;
		}
		const auto item = request.item;
		if (!request.selectedItems.empty() || !item) {
			return;
	}
	const auto itemId = item->fullId();
	const auto _history = item->history();
	auto repeatSubmenu = std::make_unique<Ui::PopupMenu>(list, st::popupMenuWithIcons);
	if ((item->history()->peer->isMegagroup() || item->history()->peer->isChat() || item->history()->peer->isUser())) {
		if (GetEnhancedBool("show_repeater_option")) {
			if (item->allowsForward()) {
				repeatSubmenu->addAction(tr::lng_context_repeat_msg(tr::now), [=] {
					if (item->id <= 0) return;
					const auto api = &item->history()->peer->session().api();
					auto action = Api::SendAction(item->history()->peer->owner().history(item->history()->peer), Api::SendOptions{ .sendAs = _history->session().sendAsPeers().resolveChosen(_history->peer) });
					action.clearDraft = false;
					if (item->history()->peer->isUser() || item->history()->peer->isChat() || item->history()->peer->isMonoforum()) {
						action.options.sendAs = nullptr;
					}

					if (item->topic()) {
						action.replyTo = FullReplyTo{
											.messageId = item->fullId(),
											.topicRootId = item->topicRootId(),
										};
					}

					if (const auto sublist = item->savedSublist()) {
						action.replyTo.monoforumPeerId = sublist->monoforumPeerId();
					}

					const auto history = item->history()->peer->owner().history(item->history()->peer);
					auto resolved = history->resolveForwardDraft(Data::ForwardDraft{ .ids = MessageIdsList(1, itemId) });

					api->forwardMessages(std::move(resolved), action, [] {
						Ui::Toast::Show(tr::lng_share_done(tr::now));
					});
				}, &st::menuIconDiscussion);
			}
			if (!item->isService() && !item->emptyText() && item->media() == nullptr) {
				repeatSubmenu->addAction(tr::lng_context_repeat_msg_no_fwd(tr::now), [=] {
					if (item->id <= 0) return;
					const auto api = &item->history()->peer->session().api();
					auto message = ApiWrap::MessageToSend(prepareSendAction(_history->peer->owner().history(item->history()->peer), Api::SendOptions{ .sendAs = _history->session().sendAsPeers().resolveChosen(_history->peer) }));
					message.textWithTags = { item->originalText().text,TextUtilities::ConvertEntitiesToTextTags(item->originalText().entities) };
					if (item->history()->peer->isUser() || item->history()->peer->isChat() || item->history()->peer->isMonoforum()) {
						message.action.options.sendAs = nullptr;
					}
					if (item->topic()) {
						message.action.replyTo = FullReplyTo{
													.messageId = item->fullId(),
													.topicRootId = item->topicRootId(),
												};
					}
					if (GetEnhancedBool("repeater_reply_to_orig_msg")) {
						message.action.replyTo.messageId = item->fullId();
					}
					if (const auto sublist = item->savedSublist()) {
						message.action.replyTo.monoforumPeerId = sublist->monoforumPeerId();
					}
					api->sendMessage(std::move(message));
				}, &st::menuIconDiscussion);
			}
			else if (!item->isService() && item->media()->document() != nullptr && item->media()->document()->sticker() != nullptr) {
				if (item->allowsForward()) {
					repeatSubmenu->addAction(tr::lng_context_repeat_msg_no_fwd(tr::now), [=] {
						if (item->id <= 0) return;
						const auto api = &item->history()->peer->session().api();
						auto action = Api::SendAction(item->history()->peer->owner().history(item->history()->peer), Api::SendOptions{ .sendAs = _history->session().sendAsPeers().resolveChosen(_history->peer) });
						action.clearDraft = false;
						if (item->history()->peer->isUser() || item->history()->peer->isChat() || item->history()->peer->isMonoforum()) {
							action.options.sendAs = nullptr;
						}
						if (item->topic()) {
							action.replyTo = FullReplyTo{
												.messageId = item->fullId(),
												.topicRootId = item->topicRootId(),
											};
						}
						if (GetEnhancedBool("repeater_reply_to_orig_msg")) {
							action.replyTo.messageId = item->fullId();
						}
						if (const auto sublist = item->savedSublist()) {
							action.replyTo.monoforumPeerId = sublist->monoforumPeerId();
						}

						const auto history = item->history()->peer->owner().history(item->history()->peer);
						auto resolved = history->resolveForwardDraft(Data::ForwardDraft{ .ids = MessageIdsList(1, itemId), .options = Data::ForwardOptions::NoSenderNames });

						api->forwardMessages(std::move(resolved), action, [] {
							Ui::Toast::Show(tr::lng_share_done(tr::now));
						});
						}, &st::menuIconDiscussion);
				}
				else {
					repeatSubmenu->addAction(tr::lng_context_repeat_msg_no_fwd(tr::now), [=] {
						if (item->id <= 0) return;
						const auto document = item->media()->document();
						const auto history = item->history()->peer->owner().history(item->history()->peer);
						auto message = ApiWrap::MessageToSend(prepareSendAction(history, Api::SendOptions{ .sendAs = _history->session().sendAsPeers().resolveChosen(_history->peer) }));
						if (item->history()->peer->isUser() || item->history()->peer->isChat() || item->history()->peer->isMonoforum()) {
							message.action.options.sendAs = nullptr;
						}
						if (item->topic()) {
							message.action.replyTo = FullReplyTo{
														.messageId = item->fullId(),
														.topicRootId = item->topicRootId(),
													};
						}
						if (const auto sublist = item->savedSublist()) {
							message.action.replyTo.monoforumPeerId = sublist->monoforumPeerId();
						}
						Api::SendExistingDocument(std::move(message), document);
					}, &st::menuIconDiscussion);
				}
			}
			if (GetEnhancedBool("show_repeater_option") && !repeatSubmenu->empty()) {
				menu->addAction(tr::lng_context_repeater(tr::now), std::move(repeatSubmenu), &st::menuIconDiscussion);
			}
		}
	}
}

void AddForwardAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	AddForwardSelectedAction(menu, request, list);
	AddForwardMessageAction(menu, request, list);
}

void AddOfferAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	const auto item = request.item;
	if (!request.selectedItems.empty()) {
		return;
	} else if (!item || !CanAddOfferToMessage(item)) {
		return;
	}
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_context_add_offer(tr::now), crl::guard(controller, [=] {
		Api::AddOfferToMessage(controller->uiShow(), itemId);
	}), &st::menuIconTagSell);
}

bool AddSendNowSelectedAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_send_now")) {
			return false;
		}
		if (!request.overSelection || request.selectedItems.empty()) {
			return false;
		}
	if (!ranges::all_of(request.selectedItems, &SelectedItem::canSendNow)) {
		return false;
	}

	const auto session = &request.navigation->session();
	auto histories = ranges::views::all(
		request.selectedItems
	) | ranges::views::transform([&](const SelectedItem &item) {
		return session->data().message(item.msgId);
	}) | ranges::views::filter([](HistoryItem *item) {
		return item != nullptr;
	}) | ranges::views::transform(
		&HistoryItem::history
	);
	if (histories.begin() == histories.end()) {
		return false;
	}
	const auto history = *histories.begin();

	menu->addAction(tr::lng_context_send_now_selected(tr::now), [=] {
		const auto weak = base::make_weak(list);
		const auto callback = [=] {
			request.navigation->showBackFromStack();
		};
		Window::ShowSendNowMessagesBox(
			request.navigation,
			history,
			ExtractIdsList(request.selectedItems),
			callback);
	}, &st::menuIconSend);
	return true;
}

bool AddSendNowMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_send_now")) {
			return false;
		}
		const auto item = request.item;
		if (!request.selectedItems.empty()) {
			return false;
	} else if (!item || !item->allowsSendNow()) {
		return false;
	}
	const auto owner = &item->history()->owner();
	const auto asGroup = (request.pointState != PointState::GroupPart);
	if (asGroup) {
		if (const auto group = owner->groups().find(item)) {
			if (!ranges::all_of(group->items, &HistoryItem::allowsSendNow)) {
				return false;
			}
		}
	}
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_context_send_now_msg(tr::now), [=] {
		if (const auto item = owner->message(itemId)) {
			Window::ShowSendNowMessagesBox(
				request.navigation,
				item->history(),
				(asGroup
					? owner->itemOrItsGroup(item)
					: MessageIdsList{ 1, itemId }));
		}
	}, &st::menuIconSend);
	return true;
}

bool AddRescheduleAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_reschedule")) {
			return false;
		}
		const auto owner = &request.navigation->session().data();

	const auto goodSingle = HasEditMessageAction(request, list)
		&& request.item->allowsReschedule();
	const auto goodMany = [&] {
		if (goodSingle) {
			return false;
		}
		const auto &items = request.selectedItems;
		if (!request.overSelection || items.empty()) {
			return false;
		}
		if (items.size() > kRescheduleLimit) {
			return false;
		}
		return ranges::all_of(items, &SelectedItem::canReschedule);
	}();
	if (!goodSingle && !goodMany) {
		return false;
	}
	auto ids = goodSingle
		? MessageIdsList{ request.item->fullId() }
		: ExtractIdsList(request.selectedItems);
	ranges::sort(ids, [&](const FullMsgId &a, const FullMsgId &b) {
		const auto itemA = owner->message(a);
		const auto itemB = owner->message(b);
		return (itemA && itemB) && (itemA->position() < itemB->position());
	});

	auto text = ((ids.size() == 1)
		? tr::lng_context_reschedule
		: tr::lng_context_reschedule_selected)(tr::now);

	menu->addAction(std::move(text), [=] {
		const auto firstItem = owner->message(ids.front());
		if (!firstItem) {
			return;
		}
		const auto callback = [=](Api::SendOptions options) {
			list->cancelSelection();
			auto groupedIds = std::vector<MessageGroupId>();
			for (const auto &id : ids) {
				const auto item = owner->message(id);
				if (!item || !item->isScheduled()) {
					continue;
				}
				if (const auto groupId = item->groupId()) {
					if (ranges::contains(groupedIds, groupId)) {
						continue;
					}
					groupedIds.push_back(groupId);
				}
				Api::RescheduleMessage(item, options);
				// Increase the scheduled date by 1s to keep the order.
				options.scheduled += 1;
			}
		};

		const auto peer = firstItem->history()->peer;
		const auto sendMenuType = !peer
			? SendMenu::Type::Disabled
			: peer->starsPerMessageChecked()
			? SendMenu::Type::SilentOnly
			: peer->isSelf()
			? SendMenu::Type::Reminder
			: HistoryView::CanScheduleUntilOnline(peer)
			? SendMenu::Type::ScheduledToUser
			: SendMenu::Type::Disabled;

		const auto itemDate = firstItem->date();
		const auto date = (itemDate == Api::kScheduledUntilOnlineTimestamp)
			? HistoryView::DefaultScheduleTime()
			: itemDate + (firstItem->isScheduled() ? 0 : crl::time(600));
		const auto repeatPeriod = firstItem->scheduleRepeatPeriod();

		const auto topic = firstItem->topic();
		const auto box = request.navigation->parentController()->show(
			HistoryView::PrepareScheduleBox(
				&request.navigation->session(),
				request.navigation->uiShow(),
				{
					.type = sendMenuType,
					.barePeerId = firstItem->history()->peer->id.value,
					.bareTopicRootId = topic ? topic->rootId().bare : 0,
					.effectAllowed = false,
				},
				callback,
				{ .scheduleRepeatPeriod = repeatPeriod },
				date));

		owner->itemRemoved(
		) | rpl::on_next([=](not_null<const HistoryItem*> item) {
			if (ranges::contains(ids, item->fullId())) {
				box->closeBox();
			}
		}, box->lifetime());
	}, &st::menuIconReschedule);
	return true;
}

void AddViewJSONAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest& request,
		not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_json") || !request.showSpecialMpv) {
			return;
		}
		const auto item = request.item;
		if (item == nullptr) {
			return;
		}
	if (!request.selectedItems.empty()) {
		return;
	}
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_context_view_as_json(tr::now), [=] {
		HistoryView::ViewAsJSON(controller, itemId);
	}, &st::menuIcon64gJson);
}

void AddViewEnhancedJSONAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest& request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_enhanced_json") || !request.showSpecialMpv) {
		return;
	}
	const auto item = request.item;
	if (item == nullptr) {
		return;
	}
	if (!request.selectedItems.empty()) {
		return;
	}
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_context_view_as_json(tr::now), [=] {
		HistoryView::ViewAsEnhancedJSON(controller, itemId);
	}, &st::menuIcon64gJson);
}

bool AddReplyToMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_reply")) {
			return false;
		}
		const auto context = list->elementContext();
		const auto item = request.quote.item
			? request.quote.item
		: request.item;
	const auto topic = item ? item->topic() : nullptr;
	const auto peer = item ? item->history()->peer.get() : nullptr;
	if (!item
		|| (!item->isRegular() && !CanReplyToEphemeral(item))
		|| IsAnchoredEphemeral(item)
		|| (context != Context::History
			&& context != Context::Replies
			&& context != Context::Monoforum)) {
		return false;
	}
	const auto canSendReply = topic
		? Data::CanSendAnything(topic)
		: Data::CanSendAnything(peer);
	const auto canReply = canSendReply || item->allowsForward();
	if (!canReply) {
		return false;
	}

	const auto todoListTaskId = request.link
		? request.link->property(kTodoListItemIdProperty).toInt()
		: 0;
	const auto &quote = request.quote;
	auto text = (todoListTaskId
		? tr::lng_context_reply_to_task
		: !quote
		? tr::lng_context_reply_msg
		: tr::lng_context_quote_and_reply)(
			tr::now,
			Ui::Text::FixAmpersandInAction);
	menu->addAction(std::move(text), [=, itemId = item->fullId()] {
		list->replyToMessageRequestNotify({
			.messageId = itemId,
			.quote = quote.highlight.quote,
			.quoteOffset = quote.highlight.quoteOffset,
			.todoItemId = todoListTaskId,
			.richQuote = quote.highlight.richQuote,
		}, base::IsCtrlPressed());
	}, &st::menuIconReply);
	return true;
}

bool AddTodoListAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
	const auto context = list->elementContext();
	const auto item = request.item;
	if (!item
		|| !Window::PeerMenuShowAddTodoListTasks(item)
		|| (context != Context::History
			&& context != Context::Replies
			&& context != Context::Monoforum
			&& context != Context::Pinned)) {
		return false;
		}
		const auto itemId = item->fullId();
		const auto controller = list->controller();
		auto added = false;
		if (GetEnhancedBool("show_message_context_edit")) {
			ApplyContextMenuShortcut(menu, menu->addAction(
				tr::lng_context_edit_msg(tr::now),
				[=] {
					if (const auto item = controller->session().data().message(itemId)) {
						Window::PeerMenuEditTodoList(controller, item);
					}
				},
				&st::menuIconEdit), Qt::Key_E);
			added = true;
		}
		if (GetEnhancedBool("show_message_context_add_task")) {
			menu->addAction(tr::lng_todo_add_title(tr::now), [=] {
				if (const auto item = controller->session().data().message(itemId)) {
					Window::PeerMenuAddTodoListTasks(controller, item);
				}
			}, &st::menuIconAdd);
			added = true;
		}
		return added;
	}

bool AddViewRepliesAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_view_replies")) {
			return false;
		}
		const auto context = list->elementContext();
		const auto item = request.item;
	if (!item
		|| !item->isRegular()
		|| (context != Context::History && context != Context::Pinned)) {
		return false;
	}
	const auto topicRootId = item->history()->isForum()
		? item->topicRootId()
		: 0;
	const auto repliesCount = item->repliesCount();
	const auto withReplies = (repliesCount > 0);
	if (!withReplies || !item->history()->peer->isMegagroup()) {
		if (!topicRootId) {
			return false;
		}
	}
	const auto rootId = topicRootId
		? topicRootId
		: repliesCount
		? item->id
		: item->replyToTop();
	const auto highlightId = topicRootId ? item->id : 0;
	const auto phrase = topicRootId
		? tr::lng_replies_view_topic(tr::now)
		: tr::lng_replies_view(
			tr::now,
			lt_count,
			repliesCount);
	const auto controller = list->controller();
	const auto history = item->history();
	menu->addAction(phrase, crl::guard(controller, [=] {
		controller->showRepliesForMessage(
			history,
			rootId,
			highlightId);
	}), &st::menuIconViewReplies);
	return true;
}

} // namespace

TextSelection ResolveEditSelectionByClickingEntity(
		Element *view,
		HistoryItem *item,
		QPoint point,
		const ClickHandlerPtr &link) {
	if (!view || !item || !link) {
		return {};
	} else if (view->data().get() != item) {
		const auto state = view->textState(point, StateRequest());
		if (state.itemId != item->fullId() || state.link != link) {
			return {};
		}
	}
	return view->selectionForEditTextByClickHandler(link);
}

namespace {

bool AddEditMessageAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_message_context_edit")
		|| !HasEditMessageAction(request, list)) {
		return false;
	}
	if (request.overSelection
		&& request.view
		&& !request.view->textItem()
		&& !request.quote.item) {
		return false;
	}
	const auto item = [&]() -> HistoryItem* {
		const auto base = request.item;
		const auto view = (request.overSelection && base->groupId())
			? request.view
			: nullptr;
		if (!view) {
			return base;
		} else if (const auto quoteItem = request.quote.item) {
			return quoteItem;
		} else if (const auto textItem = view->textItem()) {
			return textItem;
		}
		return base;
	}();
	if (!item->allowsEdit(base::unixtime::now())) {
		return false;
	}
	const auto owner = &item->history()->owner();
	const auto itemId = item->fullId();
	ApplyContextMenuShortcut(menu, menu->addAction(
		tr::lng_context_edit_msg(tr::now),
		[=] {
			const auto item = owner->message(itemId);
			if (!item) {
				return;
			}
			if (item->richPage()
				|| Iv::Editor::HasEditWindowFor(&owner->session(), itemId)) {
				Ui::PreventDelayedActivation();
			}
			list->editMessageRequestNotify(
				item->fullId(),
				request.editSelection);
		},
		&st::menuIconEdit), Qt::Key_E);
	return true;
}

void AddFactcheckAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_factcheck")) {
			return;
		}
		const auto item = request.item;
		if (!item || !item->history()->session().factchecks().canEdit(item)) {
			return;
	}
	const auto itemId = item->fullId();
	const auto text = item->factcheckText();
	const auto session = &item->history()->session();
	const auto phrase = text.empty()
		? tr::lng_context_add_factcheck(tr::now)
		: tr::lng_context_edit_factcheck(tr::now);
	menu->addAction(phrase, [=] {
		const auto limit = session->factchecks().lengthLimit();
		const auto controller = request.navigation->parentController();
		controller->show(Box(EditFactcheckBox, text, limit, [=](
				TextWithEntities result) {
			const auto show = controller->uiShow();
			session->factchecks().save(itemId, text, result, show);
		}, FactcheckFieldIniter(controller->uiShow())));
	}, &st::menuIconFactcheck);
}

bool AddPinMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_pin")
			|| !request.showSpecialMpv) {
			return false;
		}
		const auto context = list->elementContext();
		const auto item = request.item;
	if (!item || !item->isRegular()) {
		return false;
	}
	const auto topic = item->topic();
	const auto sublist = item->savedSublist();
	if (context != Context::History && context != Context::Pinned) {
		if ((context != Context::Replies || !topic)
			&& (context != Context::Monoforum
				|| !sublist
				|| !item->history()->amMonoforumAdmin())) {
			return false;
		}
	}
	const auto controller = list->controller();
	if (request.overSelection && !request.selectedItems.empty()) {
		const auto selected = ExtractIdsList(request.selectedItems);
		const auto addedPin = AddPinSelectedMessagesAction(
			menu,
			controller,
			selected,
			crl::guard(list, [=] { list->cancelSelection(); }));
		auto ids = Window::MessagesToUnpin(&controller->session(), selected);
		if (!ids.empty()) {
			menu->addAction(
				tr::lng_context_unpin_selected(tr::now),
				crl::guard(controller, [=] {
					const auto clear = crl::guard(list, [=] {
						list->cancelSelection();
					});
					Window::UnpinMessages(controller, ids, clear);
				}),
				&st::menuIconUnpin);
			return true;
		} else if (addedPin) {
			return true;
		}
	}
	const auto group = item->history()->owner().groups().find(item);
	const auto pinItem = ((item->canPin() && item->isPinned()) || !group)
		? item
		: group->items.front().get();
	if (!pinItem->canPin()) {
		return false;
	}
	const auto pinItemId = pinItem->fullId();
	const auto isPinned = pinItem->isPinned();
	menu->addAction(isPinned ? tr::lng_context_unpin_msg(tr::now) : tr::lng_context_pin_msg(tr::now), crl::guard(controller, [=] {
		Window::ToggleMessagePinned(controller, pinItemId, !isPinned);
	}), isPinned ? &st::menuIconUnpin : &st::menuIconPin);
	return true;
}

bool AddGoToMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_go_to_message")) {
			return false;
		}
		const auto context = list->elementContext();
		const auto view = request.view;
	if (!view
		|| !view->data()->isRegular()
		|| (context != Context::Pinned
			&& context != Context::ChatPreview)
		|| (context == Context::Pinned && !view->hasOutLayout())) {
		return false;
	}
	const auto itemId = view->data()->fullId();
	const auto controller = list->controller();
	menu->addAction(tr::lng_context_to_msg(tr::now), crl::guard(controller, [=] {
		if (const auto item = controller->session().data().message(itemId)) {
			controller->showMessage(item);
		}
	}), &st::menuIconShowInChat);
	return true;
}

void AddSendNowAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	AddSendNowSelectedAction(menu, request, list);
	AddSendNowMessageAction(menu, request, list);
}

bool AddDeleteSelectedAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_delete")) {
			return false;
		}
		if (!request.overSelection || request.selectedItems.empty()) {
			return false;
		}
	if (!ranges::all_of(request.selectedItems, &SelectedItem::canDelete)) {
		return false;
	}

	menu->addAction(tr::lng_context_delete_selected(tr::now), [=] {
		const auto clear = crl::guard(list, [=] { list->cancelSelection(); });
		if (ranges::all_of(request.selectedItems, &SelectedItem::ephemeral)) {
			const auto owner = &request.navigation->session().data();
			auto items = std::vector<not_null<HistoryItem*>>();
			items.reserve(request.selectedItems.size());
			for (const auto &selected : request.selectedItems) {
				if (const auto item = owner->message(selected.msgId)) {
					items.push_back(item);
				}
			}
			ConfirmDeleteSelectedEphemeral(
				request.navigation->uiShow(),
				std::move(items),
				clear);
			return;
		}
		auto items = ExtractIdsList(request.selectedItems);
		auto box = Box<DeleteMessagesBox>(
			&request.navigation->session(),
			std::move(items));
		box->setDeleteConfirmedCallback(clear);
		request.navigation->parentController()->show(std::move(box));
	}, &st::menuIconDelete);
	return true;
}

bool AddDeleteMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_delete")) {
			return false;
		}
		const auto item = request.item;
		if (!request.selectedItems.empty()) {
			return false;
	} else if (!item || !item->canDelete()) {
		return false;
	}
	const auto owner = &item->history()->owner();
	const auto asGroup = (request.pointState != PointState::GroupPart);
	if (asGroup) {
		if (const auto group = owner->groups().find(item)) {
			if (ranges::any_of(group->items, [](auto item) {
				return item->isLocal() || !item->canDelete();
			})) {
				return false;
			}
		}
	}
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	const auto callback = crl::guard(controller, [=] {
		if (const auto item = owner->message(itemId)) {
			if (asGroup) {
				if (const auto group = owner->groups().find(item)) {
					controller->show(Box<DeleteMessagesBox>(
						&owner->session(),
						owner->itemsToIds(group->items)));
					return;
				}
			}
			if (item->isUploading()) {
				controller->cancelUploadLayer(item);
				return;
			}
			const auto list = HistoryItemsList{ item };
			if (CanCreateModerateMessagesBox(list)) {
				const auto opt = DefaultModerateMessagesBoxOptions();
				controller->show(Box(
					CreateModerateMessagesBox,
					ModerateMessagesBoxEntry{ .items = list },
					nullptr,
					opt));
			} else {
				controller->show(Box<DeleteMessagesBox>(item));
			}
		}
	});
	if (item->isUploading()) {
		if (item->media() && item->media()->allowsEditCaption()) {
			menu->addAction(
				tr::lng_context_upload_edit_caption(tr::now),
				crl::guard(controller, [=] {
					if (const auto item = owner->message(itemId)) {
						list->showEditCaptionUploadLayer(item);
					}
				}),
				&st::menuIconEdit);
		}
		menu->addAction(
			tr::lng_context_cancel_upload(tr::now),
			callback,
			&st::menuIconCancel);
		return true;
	}
	menu->addAction(Ui::DeleteMessageContextAction(
		menu->menu(),
		callback,
		item->ttlDestroyAt(),
		[=] { delete menu; }));
	return true;
}

void AddDeleteAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!AddDeleteSelectedAction(menu, request, list)) {
		AddDeleteMessageAction(menu, request, list);
	}
}

void AddDownloadFilesAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_save_as")) {
			return;
		}
		if (!request.overSelection
			|| request.selectedItems.empty()
			|| list->hasCopyRestrictionForSelected()) {
		return;
	}
	Menu::AddDownloadFilesAction(
		menu,
		request.navigation->parentController(),
		request.selectedItems,
		list);
}

void AddSaveRichHtmlAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!request.overSelection || request.selectedItems.empty()) {
		return;
	}
	Iv::AddSaveRichMessageHtmlAction(
		menu,
		request.navigation->parentController(),
		request.selectedItems,
		list);
}

void AddReportAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_message_context_report")) {
		return;
	}
	const auto item = request.item;
	if (!request.selectedItems.empty()) {
		return;
	} else if (!item
		|| !item->suggestReport()
		|| item->history()->peer->isRepliesChat()) {
		return;
	}
	const auto owner = &item->history()->owner();
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	const auto callback = crl::guard(controller, [=] {
		if (const auto item = owner->message(itemId)) {
			const auto group = owner->groups().find(item);
			const auto ids = group
				? (ranges::views::all(
					group->items
				) | ranges::views::transform([](const auto &i) {
					return i->fullId().msg;
				}) | ranges::to_vector)
				: std::vector<MsgId>{ 1, itemId.msg };
			const auto peer = item->history()->peer;
			ShowReportMessageBox(controller->uiShow(), peer, ids, {});
		}
	});
	menu->addAction(
		tr::lng_context_report_msg(tr::now),
		callback,
		&st::menuIconReport);
}

void AddBlockSenderAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	const auto item = request.item;
	if (!request.selectedItems.empty()) {
		return;
	} else if (!item || !item->history()->peer->isRepliesChat()) {
		return;
	}
	const auto owner = &item->history()->owner();
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_profile_block_user(tr::now), crl::guard(controller, [=] {
		if (owner->message(itemId)) {
			controller->show(
				Box(Window::BlockSenderFromRepliesBox, controller, itemId));
		}
	}), &st::menuIconBlock);
}

bool AddClearSelectionAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list) {
		if (!GetEnhancedBool("show_message_context_select")) {
			return false;
		}
		if (!request.overSelection || request.selectedItems.empty()) {
			return false;
		}
	menu->addAction(tr::lng_context_clear_selection(tr::now), [=] {
		list->cancelSelection();
	}, &st::menuIconSelect);
	return true;
}

bool AddSelectMessageAction(
			not_null<Ui::PopupMenu*> menu,
			const ContextMenuRequest &request,
			not_null<ListWidget*> list,
			bool separate = false) {
		if (!GetEnhancedBool("show_message_context_select")) {
			return false;
		}
		const auto item = request.item;
		if (request.overSelection && !request.selectedItems.empty()) {
			return false;
	} else if (!item
		|| (item->isLocal() && !item->isEphemeral())
		|| item->isService()
		|| IsAnchoredEphemeral(item)
		|| list->hasSelectRestriction()) {
		return false;
	}
	const auto owner = &item->history()->owner();
	const auto itemId = item->fullId();
	const auto asGroup = (request.pointState != PointState::GroupPart);
	if (separate && !menu->empty()) {
		menu->addSeparator(&st::expandedMenuSeparator);
	}
	menu->addAction(tr::lng_context_select_msg(tr::now), [=] {
		if (const auto item = owner->message(itemId)) {
			if (asGroup) {
				list->selectItemAsGroup(item);
			} else {
				list->selectItem(item);
			}
		}
	}, &st::menuIconSelect);
	if (!request.selectedItems.empty() && list->canSelectItemsUpTo(item)) {
		menu->addAction(tr::lng_context_select_msg_bulk(tr::now), [=] {
			if (const auto item = owner->message(itemId)) {
				list->selectItemsUpTo(item);
			}
		}, &st::menuIconSelect);
	}
	return true;
}

void AddSelectionAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!AddClearSelectionAction(menu, request, list)) {
		AddSelectMessageAction(menu, request, list);
	}
}

bool AddViewStatisticsAction(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (!GetEnhancedBool("show_message_stats") || !request.showSpecialMpv) {
		return false;
	}
	const auto item = request.item;
	if (!item || !item->isRegular() || item->isService()) {
		return false;
	}
	const auto peer = item->history()->peer;
	const auto channel = peer->asChannel();
	if (!channel || channel->isMegagroup()) {
		return false;
	}
	constexpr auto kMinViewsCount = 10;
	const auto can = (channel->flags() & ChannelDataFlag::CanGetStatistics)
		|| (channel->canPostMessages()
			&& item->viewsCount() >= kMinViewsCount);
	if (!can) {
		return false;
	}
	const auto controller = list->controller();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_stats_title(tr::now), crl::guard(controller, [=] {
		controller->showSection(Info::Statistics::Make(channel, itemId, {}));
	}), &st::menuIconStats);
	return true;
}

void AddTopMessageActions(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	if (request.item && IsAnchoredEphemeral(request.item)) {
		return;
	}
	AddGoToMessageAction(menu, request, list);
	AddViewRepliesAction(menu, request, list);
	AddEditMessageAction(menu, request, list);
	AddFactcheckAction(menu, request, list);
	AddPinMessageAction(menu, request, list);
	AddViewStatisticsAction(menu, request, list);
}

void AddMessageActions(
		not_null<Ui::PopupMenu*> menu,
		const ContextMenuRequest &request,
		not_null<ListWidget*> list) {
	const auto before = menu->items().size();
	AddPostLinkAction(menu, request, list);
	const auto item = request.item;
	const auto viewMedia = request.view ? request.view->media() : nullptr;
	const auto viewDocument = viewMedia ? viewMedia->getDocument() : nullptr;
	const auto linkDocument = request.link
		? reinterpret_cast<DocumentData*>(
			request.link->property(kDocumentLinkMediaProperty).toULongLong())
		: nullptr;
	const auto document = linkDocument
		? linkDocument
		: viewDocument
		? viewDocument
		: (item && item->media())
		? item->media()->document()
		: nullptr;
	AddVideoPlaybackActions(
		menu,
		item,
		document,
		list->controller(),
		(menu->items().size() > before));
	AddMsgsFromUserAction(menu, request, list);
	AddForwardAction(menu, request, list);
	AddRepeaterAction(menu, request, list);
	AddOfferAction(menu, request, list);
	AddSendNowAction(menu, request, list);
	AddDeleteAction(menu, request, list);
	AddDownloadFilesAction(menu, request, list);
	AddSaveRichHtmlAction(menu, request, list);
	AddReportAction(menu, request, list);
	AddBlockSenderAction(menu, request, list);
	if (request.item && request.selectedItems.empty()) {
		AddEphemeralMessageActions(
			menu,
			list->controller()->uiShow(),
			request.item);
	}
	AddSelectionAction(menu, request, list);
	if (request.item && request.selectedItems.empty()) {
		AddEphemeralAboutAction(menu, request.item);
	}
	AddRescheduleAction(menu, request, list);
	AddViewJSONAction(menu, request, list);
	AddViewEnhancedJSONAction(menu, request, list);
}

void AddCopyLinkAction(
		not_null<Ui::PopupMenu*> menu,
		const ClickHandlerPtr &link) {
	if (!link) {
		return;
	}
	const auto action = link->copyToClipboardContextItemText();
	if (action.isEmpty()) {
		return;
	}
	const auto text = link->copyToClipboardText();
	const auto copyAction = menu->addAction(
		action,
		[=] { QGuiApplication::clipboard()->setText(text); },
		&st::menuIconCopy);
	if (ContextMenuCopyShortcut(action)) {
		ApplyContextMenuShortcut(menu, copyAction, Qt::Key_C);
	}
}

void EditTagBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		const Data::ReactionId &id) {
	const auto owner = &controller->session().data();
	const auto title = owner->reactions().myTagTitle(id);
	box->setTitle(title.isEmpty()
		? tr::lng_context_tag_add_name()
		: tr::lng_context_tag_edit_name());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		tr::lng_edit_tag_about(),
		st::editTagAbout));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::editTagField,
		tr::lng_edit_tag_name(),
		title));
	field->setMaxLength(kTagNameLimit * 2);
	box->setFocusCallback([=] {
		field->setFocusFast();
	});

	struct State {
		std::unique_ptr<Ui::Text::CustomEmoji> custom;
		QImage image;
	};
	const auto state = field->lifetime().make_state<State>();

	if (const auto customId = id.custom()) {
		state->custom = owner->customEmojiManager().create(
			customId,
			[=] { field->update(); });
	} else {
		owner->reactions().preloadReactionImageFor(id);
	}
	field->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(field);
		const auto top = st::editTagField.textMargins.top();
		if (const auto custom = state->custom.get()) {
			const auto inactive = !field->window()->isActiveWindow();
			custom->paint(p, {
				.textColor = st::windowFg->c,
				.now = crl::now(),
				.position = QPoint(0, top),
				.paused = inactive || On(PowerSaving::kEmojiChat),
			});
		} else {
			if (state->image.isNull()) {
				state->image = owner->reactions().resolveReactionImageFor(
					id);
			}
			if (!state->image.isNull()) {
				const auto size = st::reactionInlineSize;
				const auto skip = (size - st::reactionInlineImage) / 2;
				p.drawImage(skip, top + skip, state->image);
			}
		}
	}, field->lifetime());

	Ui::AddLengthLimitLabel(field, kTagNameLimit);

	const auto save = [=] {
		const auto text = field->getLastText();
		if (text.size() > kTagNameLimit) {
			field->showError();
			return;
		}
		const auto weak = base::make_weak(box);
		controller->session().data().reactions().renameTag(id, text);
		if (const auto strong = weak.get()) {
			strong->closeBox();
		}
	};

	field->submits(
	) | rpl::on_next(save, field->lifetime());

	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

[[nodiscard]] Fn<void(Ui::WhoReadParticipant)> MakeModerateReactionChosen(
		not_null<Window::SessionController*> controller,
		FullMsgId itemId,
		not_null<PeerData*> peer,
		Fn<void()> hideMenu) {
	if (!Reactions::CanModerateReactionByDeleteMessages(peer)) {
		return {};
	}
	return [=, hideMenu = std::move(hideMenu)](Ui::WhoReadParticipant who) {
		if (who.id == 0 || who.customEntityData.isEmpty()) {
			return;
		}
		const auto item = controller->session().data().message(itemId);
		if (!item) {
			return;
		}
		const auto participant = item->history()->peer->owner().peer(
			PeerId(who.id));
		if (participant->isSelf()) {
			return;
		}
		if (hideMenu) {
			hideMenu();
		}
		Reactions::ShowModerateReactionBox(
			controller,
			item->history()->peer,
			itemId.msg,
			participant,
			who.reaction);
	};
}

[[nodiscard]] rpl::producer<not_null<UserData*>> LookupMessageAuthor(
		not_null<HistoryItem*> item) {
	struct Author {
		UserData *user = nullptr;
		std::vector<Fn<void(UserData*)>> callbacks;
	};
	struct Authors {
		base::flat_map<FullMsgId, Author> map;
	};
	static auto Cache = base::flat_map<not_null<Main::Session*>, Authors>();

	const auto channel = item->history()->peer->asChannel();
	const auto session = &channel->session();
	const auto id = item->fullId();
	if (!Cache.contains(session)) {
		Cache.emplace(session);
		session->lifetime().add([session] {
			Cache.remove(session);
		});
	}

	return [channel, id](auto consumer) {
		const auto session = &channel->session();
		auto &map = Cache[session].map;
		auto i = map.find(id);
		if (i == end(map)) {
			i = map.emplace(id).first;
			const auto finishWith = [=](UserData *user) {
				auto &entry = Cache[session].map[id];
				entry.user = user;
				for (const auto &callback : base::take(entry.callbacks)) {
					callback(user);
				}
			};
			session->api().request(MTPchannels_GetMessageAuthor(
				channel->inputChannel(),
				MTP_int(id.msg.bare)
			)).done([=](const MTPUser &result) {
				finishWith(session->data().processUser(result));
			}).fail([=] {
				finishWith(nullptr);
			}).send();
		} else if (const auto user = i->second.user
			; user || i->second.callbacks.empty()) {
			if (user) {
				consumer.put_next(not_null(user));
			}
			return rpl::lifetime();
		}

		auto lifetime = rpl::lifetime();
		const auto done = [=](UserData *result) {
			if (result) {
				consumer.put_next(not_null(result));
			}
		};
		const auto guard = lifetime.make_state<base::has_weak_ptr>();
		i->second.callbacks.push_back(crl::guard(guard, done));
		return lifetime;
	};
}

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> MakeMessageAuthorAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<Window::SessionController*> controller) {
	const auto parent = menu->menu();
	const auto user = std::make_shared<UserData*>(nullptr);
	auto result = base::make_unique_q<Ui::Menu::Action>(
		parent,
		st::whoSentItem,
		tr::lng_contacts_loading(tr::now),
		[=] { if (*user) { controller->showPeerInfo(*user); } },
		nullptr,
		nullptr);
	const auto action = result.get();
	action->setEnabled(false);
	LookupMessageAuthor(
		item
	) | rpl::on_next([=](not_null<UserData*> author) {
		action->setText(
			tr::lng_context_sent_by(tr::now, lt_user, author->name()));
		action->setEnabled(true);
		*user = author;
	}, result->lifetime());
	return result;
}

} // namespace

void AddPostLinkAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		Context context,
		Fn<void()> copied) {
	if (!GetEnhancedBool("show_message_context_copy_link")
		|| !item->hasDirectLink()
		|| IsAnchoredEphemeral(item)) {
		return;
	}
	const auto itemId = item->fullId();
	ApplyContextMenuShortcut(menu, menu->insertAction(
		0,
		base::make_unique_q<Ui::Menu::Action>(
			menu->menu(),
			menu->st().menu,
			(item->history()->peer->isMegagroup()
				? tr::lng_context_copy_message_link
				: tr::lng_context_copy_post_link)(tr::now),
			[=] {
				CopyPostLink(controller, itemId, context);
				if (copied) {
					copied();
				}
			},
			&st::menuIconLink,
			&st::menuIconLink)), Qt::Key_C);
}

std::optional<QString> CurrentVoiceTimecode(FullMsgId itemId) {
	const auto state = ::Media::Player::instance()->getState(
		AudioMsgId::Type::Voice);
	if (state.id.contextId() == itemId
		&& !::Media::Player::IsStoppedOrStopping(state.state)
		&& state.frequency > 0) {
		return Ui::FormatDurationText(state.position / state.frequency);
	}
	return std::nullopt;
}

rpl::producer<QString> VoiceTimecodeUpdates(FullMsgId itemId) {
	return ::Media::Player::instance()->updatedNotifier(
	) | rpl::filter([=](const ::Media::Player::TrackState &state) {
		return (state.id.type() == AudioMsgId::Type::Voice)
			&& (state.id.contextId() == itemId);
	}) | rpl::filter([](const ::Media::Player::TrackState &state) {
		return !::Media::Player::IsStoppedOrStopping(state.state)
			&& state.frequency > 0;
	}) | rpl::map([](const ::Media::Player::TrackState &state) {
		return Ui::FormatDurationText(state.position / state.frequency);
	}) | rpl::distinct_until_changed();
}

void InsertPollMenuLabel(
		not_null<Ui::PopupMenu*> menu,
		TextWithEntities text,
		const style::MenuSeparator &separatorSt) {
	auto label = base::make_unique_q<Ui::Menu::MultilineAction>(
		menu->menu(),
		menu->st().menu,
		st::historyHasCustomEmoji,
		st::historyHasCustomEmojiPosition,
		std::move(text));
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	menu->insertAction(0, std::move(label));
	auto separator = base::make_unique_q<Ui::Menu::Separator>(
		menu->menu(),
		menu->st().menu,
		separatorSt);
	menu->insertAction(1, std::move(separator));
}

void InsertPollHiddenResultsLabel(not_null<Ui::PopupMenu*> menu) {
	InsertPollMenuLabel(
		menu,
		tr::lng_polls_context_ends(tr::now, tr::rich),
		menu->st().menu.separator);
}

[[nodiscard]] TextWithEntities PollVoteRestrictionsLabelText(
		not_null<HistoryItem*> item,
		not_null<PollData*> poll) {
	auto result = TextWithEntities();
	if (poll->subscribersOnly()) {
		const auto peer = item->history()->peer.get();
		const auto channel = peer->isBroadcast()
			? peer->name()
			: QString();
		result = channel.isEmpty()
			? tr::lng_polls_vote_restricted_subscribers_recent(
				tr::now,
				tr::rich)
			: tr::lng_polls_vote_restricted_subscribers_channel(
				tr::now,
				lt_channel,
				tr::bold(channel),
				tr::rich);
	}
	if (!poll->countries.empty()) {
		auto countriesText = PollCountriesRestrictionText(poll->countries);
		if (result.text.isEmpty()) {
			result = std::move(countriesText);
		} else {
			result.append('\n').append(std::move(countriesText));
		}
	}
	return result;
}

void InsertPollVoteRestrictionsLabel(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<PollData*> poll) {
	auto text = PollVoteRestrictionsLabelText(item, poll);
	if (text.text.isEmpty()) {
		return;
	}
	InsertPollMenuLabel(menu, std::move(text), st::expandedMenuSeparator);
}

void PopupAtHighlightedMessage(
		not_null<Ui::PopupMenu*> menu,
		not_null<QWidget*> list,
		QRect messageBounds,
		bool rightAligned,
		std::optional<int> reactionTop) {
	const auto listOrigin = list->mapToGlobal(QPoint());
	const auto anchor = messageBounds.translated(listOrigin);
	const auto below = anchor.top() + anchor.height();
	const auto center = rect::center(anchor).x();
	if (!menu->prepareGeometryFor(QPoint(center, below))) {
		return;
	}
	const auto margins = menu->preparedMargins();
	const auto size = menu->rect().marginsRemoved(margins).size();
	const auto area = menu->screen()->availableGeometry();
	const auto body = menu->inner();
	const auto bodyLeftInset = body.x() - margins.left();
	const auto bodyRightInset = size.width() - body.width() - bodyLeftInset;
	const auto leftEdge = anchor.x()
		- st::historyFastShareLeft
		- body.width();
	const auto rightStart = anchor.right() + 1 + st::historyFastShareLeft;
	const auto rightEdge = rightStart + body.width();
	const auto screenLeft = leftEdge >= area.left() + bodyLeftInset;
	const auto screenRight = rightEdge <= area.right() + 1 - bodyRightInset;
	const auto gap = st::historyMessageMenuVerticalSkip;
	const auto roomBelow = area.bottom() + 1 - below - gap;
	const auto roomAbove = anchor.top() - area.top() - gap;
	const auto visibleTop = reactionTop.value_or(margins.top());
	const auto heightBelow = size.height() - (visibleTop - margins.top());
	const auto needsScreenWidth = roomBelow < heightBelow
		&& roomAbove < size.height();
	const auto fitsLeft = screenLeft
		&& (needsScreenWidth || leftEdge >= listOrigin.x());
	const auto fitsRight = screenRight
		&& (needsScreenWidth || rightEdge <= listOrigin.x() + list->width());
	const auto fitsBeside = fitsLeft || fitsRight;
	const auto sideLeft = fitsLeft && (!fitsRight || rightAligned)
		? leftEdge
		: rightStart;
	const auto down = fitsBeside
		|| (roomBelow >= heightBelow)
		|| (roomAbove < size.height() && roomBelow > roomAbove);
	const auto desiredLeft = fitsBeside
		? sideLeft - bodyLeftInset
		: center - size.width() / 2;
	const auto left = std::clamp(
		desiredLeft,
		area.left(),
		std::max(area.left(), area.right() + 1 - size.width()));
	menu->setForcedVerticalOrigin(down
		? Ui::PopupMenu::VerticalOrigin::Top
		: Ui::PopupMenu::VerticalOrigin::Bottom);
	const auto top = fitsBeside
		? anchor.top()
		: down
		? below + gap + menu->preparedPadding().top() - visibleTop
		: anchor.top() - gap;
	const auto x = style::RightToLeft() ? left + size.width() : left;
	if (menu->prepareGeometryFor(QPoint(x, top))) {
		menu->move(left - margins.left(), menu->y());
		Shortcuts::SetHighlightedMenuShortcut(menu, true);
		Shortcuts::Requests(
		) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
			if (menu->isVisible()
				&& menu->isActiveWindow()
				&& request->check(
					Shortcuts::Command::ShowHighlightedMessageMenu,
					3)) {
				request->handle([=] {
					menu->hideMenu(true);
					return true;
				});
			}
		}, menu->lifetime());
		menu->popupPrepared();
	}
}

ContextMenuRequest::ContextMenuRequest(
	not_null<Window::SessionNavigation*> navigation)
: navigation(navigation) {
}

void FillContextMenuItems(
		not_null<Ui::PopupMenu*> result,
		not_null<ListWidget*> list,
		const ContextMenuRequest &request,
		bool skipWhoReacted = false) {
	const auto link = request.link;
	const auto view = request.view;
	const auto item = request.item;
	const auto itemId = item ? item->fullId() : FullMsgId();
	const auto lnkPhoto = link
		? reinterpret_cast<PhotoData*>(
			link->property(kPhotoLinkMediaProperty).toULongLong())
		: nullptr;
	const auto lnkDocument = link
		? reinterpret_cast<DocumentData*>(
			link->property(kDocumentLinkMediaProperty).toULongLong())
		: nullptr;
	const auto poll = item
		? (item->media() ? item->media()->poll() : nullptr)
		: nullptr;
	const auto hasSelection = !request.selectedItems.empty()
		|| !request.selectedText.empty();
	auto hasWhoReactedItem = item
		&& Api::WhoReactedExists(item, Api::WhoReactedList::All);

	AddMessageDetailsAction(result, item, view, list->controller());
	if (!skipWhoReacted) {
		if (hasWhoReactedItem) {
			const auto part = item->history()->peer->isUser()
				? WhoReactedMenuPart::Combined
				: WhoReactedMenuPart::WithoutReactions;
			AddWhoReactedAction(
				result,
				list,
				item,
				list->controller(),
				part);
		} else if (item) {
			MaybeAddWhenEditedForwardedAction(
				result,
				item,
				list->controller());
		}
	}

	AddReplyToMessageAction(result, request, list);
	if (item) {
		const auto media = item->media();
		const auto document = media ? media->document() : nullptr;
		const auto topic = item->topic();
		const auto peer = item->history()->peer.get();
		const auto canSendText = topic
			? Data::CanSendAnything(topic)
			: Data::CanSendAnything(peer);
		if (canSendText
			&& (item->isRegular() || CanReplyToEphemeral(item))
			&& document
			&& document->isVoiceMessage()) {
			const auto msgId = item->fullId();
			if (const auto timecode = CurrentVoiceTimecode(msgId)) {
				const auto weak = base::make_weak(list.get());
				Menu::AddTimecodeAction(
					result,
					*timecode,
					VoiceTimecodeUpdates(msgId),
					[=] {
						const auto tc = CurrentVoiceTimecode(msgId);
						if (const auto strong = weak.get()) {
							strong->replyToMessageRequestNotify(
								{ .messageId = msgId },
								base::IsCtrlPressed());
							strong->insertTextAtCursor(
								tc.value_or(*timecode));
						}
					});
			}
		}
	}
	AddTodoListAction(result, request, list);

	if ((request.overSelection || (item && list->hasWidgetSelection(item)))
		&& !list->hasCopyRestrictionForSelected()
		&& !list->getSelectedText().empty()) {
		const auto text = request.selectedItems.empty()
			? tr::lng_context_copy_selected(tr::now)
			: tr::lng_context_copy_selected_items(tr::now);
		result->addAction(text, [=] {
			list->copySelectedText();
		}, &st::menuIconCopy);
	}
	if (request.overSelection
		&& view
		&& !Ui::SkipTranslate(list->getSelectedText().rich)) {
		const auto owner = &view->history()->owner();
		ApplyContextMenuShortcut(result, result->addAction(
			tr::lng_context_translate_selected(tr::now),
			[=] {
				if (const auto item = owner->message(itemId)) {
					list->controller()->show(Box(
						Ui::TranslateBox,
						item->history()->peer,
						MsgId(),
						list->getSelectedText().rich,
						list->hasCopyRestrictionForSelected()));
				}
			},
			&st::menuIconTranslate), Qt::Key_T);
	}

	AddTopMessageActions(result, request, list);
	if (lnkPhoto && request.selectedItems.empty()) {
		AddPhotoActions(result, lnkPhoto, item, list);
	} else if (lnkDocument) {
		AddDocumentActions(result, lnkDocument, item, list);
	} else if (poll) {
		const auto context = list->elementContext();
		AddPollActions(
			result,
			poll,
			item,
			context,
			list->controller(),
			skipWhoReacted);
	} else if (!request.overSelection && view && !hasSelection) {
		const auto owner = &view->history()->owner();
		const auto media = view->media();
		const auto mediaHasTextForCopy = media && media->hasTextForCopy();
		const auto itemMedia = view->data()->media();
		if (const auto contact = itemMedia
			? itemMedia->sharedContact()
			: nullptr) {
			if (view->data()->allowsForward()
				&& !list->hasCopyRestriction(view->data())
				&& !contact->vcard.isEmpty()) {
				const auto share = [=] {
					const auto item = owner->message(itemId);
					const auto media = item
						? item->media()
						: nullptr;
					const auto card = media
						? media->sharedContact()
						: nullptr;
					if (card) {
						PeerMenuShareContactBox(
							list->controller(),
							*card);
					}
				};
				result->addAction(
					tr::lng_info_share_contact(tr::now),
					share);
			}
			const auto phone = contact->phoneNumber;
			result->addAction(tr::lng_profile_copy_phone(tr::now), [=] {
				QGuiApplication::clipboard()->setText(phone);
			}, &st::menuIconCopy);
		} else if (itemMedia && itemMedia->gift()) {
			AddGiftMessageAction(result, view->data(), list->controller());
		}
		if (view->data()->isRegular()
			&& view->data()->Has<HistoryServiceGramTransfer>()) {
			if (const auto user = view->data()->history()->peer->asUser()) {
				Window::AddSendMoneyAction(
					list->controller(),
					user,
					Ui::Menu::CreateAddActionCallback(result));
			}
		}
		if (const auto document = media ? media->getDocument() : nullptr) {
			AddDocumentActions(result, document, view->data(), list);
		}
		if (!link && (view->hasVisibleText() || mediaHasTextForCopy)) {
			if (!list->hasCopyRestriction(view->data())) {
				const auto asGroup = (request.pointState != PointState::GroupPart);
				result->addAction(tr::lng_context_copy_text(tr::now), [=] {
					if (const auto item = owner->message(itemId)) {
						if (!list->showCopyRestriction(item)) {
							if (asGroup) {
								if (const auto group = owner->groups().find(item)) {
									TextUtilities::SetClipboardText(HistoryGroupText(group));
									return;
								}
							}
							Iv::SetRichBlocksClipboard(
								HistoryItemText(item),
								HistoryItemRichBlocks(item),
								&item->history()->session());
						}
					}
				}, &st::menuIconCopy);
			}

			const auto transcribed = mediaHasTextForCopy && view->textItem();
			const auto translate = transcribed
				? (HistoryView::TransribedText(item)
					.append('\n')
					.append(item->originalText()))
				: item->originalText();
			if ((!item->translation() || !item->history()->translatedTo())
				&& !translate.text.isEmpty()
				&& !Ui::SkipTranslate(translate)) {
				ApplyContextMenuShortcut(result, result->addAction(
					tr::lng_context_translate(tr::now),
					[=] {
						if (const auto item = owner->message(itemId)) {
							list->controller()->show(Box(
								Ui::TranslateBox,
								item->history()->peer,
								transcribed
									? MsgId()
									: item->fullId().msg,
								translate,
								list->hasCopyRestriction(item)));
						}
					},
					&st::menuIconTranslate), Qt::Key_T);
			}
		}
		Tgw::AddLogAction(result, view, list->controller()->uiShow());
	}

	AddCopyLinkAction(result, link);
	AddMessageActions(result, request, list);
	AddRateTranscribeAction(result, item);

	const auto wasAmount = result->items().size();
	const auto textItem = (view && view->textItem()) ? view->textItem() : item;
	if (textItem) {
		AddEmojiPacksAction(
			result,
			textItem,
			HistoryView::EmojiPacksSource::Message,
			list->controller());
	}
	if (item) {
		const auto added = (result->items().size() > wasAmount);
		AddSelectRestrictionAction(result, item, !added);
	}
}

base::unique_qptr<Ui::PopupMenu> FillContextMenu(
		not_null<ListWidget*> list,
		const ContextMenuRequest &request) {
	const auto link = request.link;
	const auto item = request.item;
	const auto itemId = item ? item->fullId() : FullMsgId();
	const auto pollOption = link
		? link->property(kPollOptionProperty).toByteArray()
		: QByteArray();
	const auto hasPollOption = !pollOption.isEmpty() && item;

	auto result = base::make_unique_q<Ui::PopupMenu>(
		list,
		st::popupMenuWithIcons);

	if (request.overBackground
		&& list->elementContext() == Context::Replies) {
		result->addAction(tr::lng_jump_to_top(tr::now), [=] {
			list->showAtPosition(Data::MinMessagePosition, {});
		}, &st::menuIconJumpToTop);
	}
	if (request.overBackground
		&& list->delegate()->listFillBackgroundMenu(result)) {
		AddSelectMessageAction(result, request, list, true);
		return result;
	}

	// Build the full message menu.
	FillContextMenuItems(result, list, request, hasPollOption);

	if (item) {
		const auto media = item->media();
		const auto poll = media ? media->poll() : nullptr;
		if (poll && !poll->closed()) {
			if (poll->hideResultsUntilClose()) {
				InsertPollHiddenResultsLabel(result.get());
			}
			InsertPollVoteRestrictionsLabel(result.get(), item, poll);
		}
	}

	if (hasPollOption) {
		const auto raw = result.get();
		const auto owner = &item->history()->owner();
		const auto controller = list->controller();
		raw->stashContent([=](not_null<Ui::PopupMenu*> menu) {
			FillPollOptionPage(
				menu,
				owner,
				itemId,
				pollOption,
				controller,
				[=] {
					list->replyToMessageRequestNotify({
						.messageId = itemId,
						.pollOption = pollOption,
					}, base::IsCtrlPressed());
				});
		});
	}
	if (item
		&& !hasPollOption
		&& !item->history()->peer->isUser()
		&& Api::WhoReactedExists(item, Api::WhoReactedList::All)) {
		AddWhoReactedAction(
			result,
			list,
			item,
			list->controller(),
			WhoReactedMenuPart::ReactionsOnly);
	}
	return result;
}

void AddMessageDetailsAction(
			not_null<Ui::PopupMenu*> menu,
			HistoryItem *item,
			Element *view,
			not_null<Window::SessionController*> controller) {
		if (!GetEnhancedBool("show_message_context_details")) {
			return;
		}
		if (!item) {
			return;
		}
	Ui::Menu::CreateAddActionCallback(menu)(Window::PeerMenuCallback::Args{
		.text = tr::lng_context_details(tr::now),
		.handler = nullptr,
		.icon = &st::menuIconInfo,
		.fillSubmenu = [=](not_null<Ui::PopupMenu*> submenu) {
			FillDetailsSubmenu(submenu, item, view, controller);
			// ObserveDetailsMenu(menu, submenu);
		},
		});
	}

	void AddVideoPlaybackActions(
			not_null<Ui::PopupMenu*> menu,
			HistoryItem *item,
			DocumentData *document,
			not_null<Window::SessionController*> controller,
			bool afterCopyLink) {
		if (!::Media::Streaming::Mpv::CanOpenVideoMessageInMpv(item, document)
			|| !GetEnhancedBool("show_message_context_stream_in_mpv")) {
			return;
		}
		const auto itemId = item->fullId();
		const auto fallbackDocument = document;
		const auto insertIndex = std::min<int>(
			afterCopyLink ? 1 : 0,
			int(menu->items().size()));
		const auto addAction = [&](const QString &text, auto handler) {
			const auto action = menu->insertAction(
				insertIndex,
				base::make_unique_q<Ui::Menu::Action>(
					menu->menu(),
					menu->st().menu,
					text,
					[=] {
						const auto resolvedItem = controller->session().data().message(itemId);
						const auto resolvedDocument = fallbackDocument
							? fallbackDocument
							: (resolvedItem && resolvedItem->media())
							? resolvedItem->media()->document()
							: nullptr;
						handler(resolvedItem, resolvedDocument);
					},
					&st::menuIconLink,
					&st::menuIconLink));
			return action;
		};
		ApplyContextMenuShortcut(menu, addAction(
			tr::lng_context_stream_in_mpv(tr::now),
			[=](HistoryItem *resolvedItem, DocumentData *resolvedDocument) {
				const auto result = ::Media::Streaming::Mpv::OpenVideoMessageInMpv(
					resolvedItem,
					resolvedDocument);
				if (result == ::Media::Streaming::Mpv::OpenResult::PlayerNotFound) {
					controller->showToast(
						tr::lng_context_stream_in_mpv_not_found(tr::now));
				} else if (result == ::Media::Streaming::Mpv::OpenResult::Failed) {
					controller->showToast(
						tr::lng_context_stream_in_mpv_failed(tr::now));
				}
			}), Qt::Key_V);
	}

	void CopyPostLink(
			not_null<Window::SessionController*> controller,
		FullMsgId itemId,
		Context context,
		std::optional<TimeId> videoTimestamp) {
	CopyPostLink(controller->uiShow(), itemId, context, videoTimestamp);
}

void CopyPostLink(
		std::shared_ptr<Main::SessionShow> show,
		FullMsgId itemId,
		Context context,
		std::optional<TimeId> videoTimestamp) {
	const auto item = show->session().data().message(itemId);
	if (!item || !item->hasDirectLink()) {
		return;
	}
	const auto inRepliesContext = (context == Context::Replies);
	const auto forceNonPublicLink = !videoTimestamp && base::IsCtrlPressed();
	QGuiApplication::clipboard()->setText(
		item->history()->session().api().exportDirectMessageLink(
			item,
			inRepliesContext,
			forceNonPublicLink,
			videoTimestamp));

	const auto isPublicLink = [&] {
		if (forceNonPublicLink) {
			return false;
		}
		const auto channel = item->history()->peer->asChannel();
		Assert(channel != nullptr);
		if (const auto rootId = item->replyToTop()) {
			const auto root = item->history()->owner().message(
				channel->id,
				rootId);
			const auto sender = root
				? root->discussionPostOriginalSender()
				: nullptr;
			if (sender && sender->hasUsername()) {
				return true;
			}
		}
		return channel->hasUsername();
	}();
	if (isPublicLink && !videoTimestamp) {
		show->showToast({
			.text = tr::lng_channel_public_link_copied(
				tr::now, tr::bold
			).append('\n').append(Platform::IsMac()
				? tr::lng_public_post_private_hint_cmd(tr::now)
				: tr::lng_public_post_private_hint_ctrl(tr::now)),
			.iconLottie = u"toast/voip_invite"_q,
			.iconLottieSize = st::toastLottieIconSize,
			.duration = kPublicPostLinkToastDuration,
		});
	} else if (isPublicLink) {
		show->showToast({
			.text = { tr::lng_channel_public_link_copied(tr::now) },
			.iconLottie = u"toast/voip_invite"_q,
			.iconLottieSize = st::toastLottieIconSize,
		});
	} else {
		show->showToast(tr::lng_context_about_private_link(tr::now));
	}
}

void ViewAsJSON(
	not_null<Window::SessionController*> controller,
	FullMsgId itemId) {
	ViewAsJSON(controller->uiShow(), itemId);
}

void ViewAsJSON(
	std::shared_ptr<Main::SessionShow> show,
	FullMsgId itemId) {
	const auto item = show->session().data().message(itemId);
	if (!item) {
		return;
	}
	item->history()->session().api().exportMessageAsBase64(item,
		crl::guard(show, [=](const QString& base64) {
			Core::App().iv().showTLViewer(MTP::details::kCurrentLayer, base64);
		}),
		crl::guard(show, [=] {
			show->showToast(u"error"_q);
		}));
}

namespace {

void EnhancedJsonBox(
		not_null<Ui::GenericBox*> box,
		const QString &json) {
	box->setTitle(tr::lng_context_view_as_json());
	box->setWidth(st::boxWideWidth);
	box->setMaxHeight(st::boxMaxListHeight);
	const auto label = box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		json,
		st::boxLabel));
	label->setSelectable(true);
	label->setBreakEverywhere(true);
	box->addButton(tr::lng_context_copy_text(), [=] {
		QGuiApplication::clipboard()->setText(json);
		box->showToast(tr::lng_text_copied(tr::now));
	});
	box->addLeftButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

} // namespace

void ViewAsEnhancedJSON(
		not_null<Window::SessionController*> controller,
		FullMsgId itemId) {
	ViewAsEnhancedJSON(controller->uiShow(), itemId);
}

void ViewAsEnhancedJSON(
		std::shared_ptr<Main::SessionShow> show,
		FullMsgId itemId) {
	const auto item = show->session().data().message(itemId);
	if (!item) {
		return;
	}
	item->history()->session().api().exportMessageTl(
		item,
		crl::guard(show, [=](
				const mtpBuffer &buffer,
				const MTPmessages_Messages &result) {
			auto packed = mtpBuffer();
			const auto packFirst = [&](const QVector<MTPMessage> &list) {
				if (!list.isEmpty()) {
					list.front().write(packed);
				}
			};
			result.match([&](const MTPDmessages_messages &data) {
				packFirst(data.vmessages().v);
			}, [&](const MTPDmessages_messagesSlice &data) {
				packFirst(data.vmessages().v);
			}, [&](const MTPDmessages_channelMessages &data) {
				packFirst(data.vmessages().v);
			}, [&](const MTPDmessages_messagesNotModified &) {
			});
			const auto dump = [](const mtpBuffer &data) {
				if (data.isEmpty()) {
					return QString();
				}
				const auto *from = data.constData();
				return MTP::details::DumpToJson(from, from + data.size());
			};
			auto json = dump(packed);
			if (json.isEmpty()) {
				json = dump(buffer);
			}
			if (json.isEmpty()) {
				LOG(("JSON dump failed, reply primes: %1, packed primes: %2"
					).arg(buffer.size()
					).arg(packed.size()));
				if (!buffer.isEmpty()) {
					LOG(("JSON dump first cons 0x%1"
						).arg(uint32(buffer.front()), 8, 16, QChar('0')));
				}
				show->showToast(u"error"_q);
				return;
			}
			show->show(Box(EnhancedJsonBox, json));
		}),
		crl::guard(show, [=] {
			LOG(("JSON dump: getMessages failed."));
			show->showToast(u"error"_q);
		}));
}

void CopyStoryLink(
		std::shared_ptr<Main::SessionShow> show,
		FullStoryId storyId) {
	const auto session = &show->session();
	const auto maybeStory = session->data().stories().lookup(storyId);
	if (!maybeStory) {
		return;
	}
	const auto story = *maybeStory;
	QGuiApplication::clipboard()->setText(
		session->api().exportDirectStoryLink(story));
	show->showToast({
		.text = { tr::lng_channel_public_link_copied(tr::now) },
		.iconLottie = u"toast/voip_invite"_q,
		.iconLottieSize = st::toastLottieIconSize,
	});
}

void FillPollOptionPage(
		not_null<Ui::PopupMenu*> menu,
		not_null<Data::Session*> owner,
		FullMsgId itemId,
		const QByteArray &pollOption,
		not_null<Window::SessionController*> controller,
		Fn<void()> replyToOption) {
	const auto item = owner->message(itemId);
	if (!item) {
		return;
	}
	const auto media = item->media();
	const auto poll = media ? media->poll() : nullptr;
	if (!poll) {
		return;
	}
	if (!poll->closed()
		&& !poll->quiz()
		&& poll->voted()
		&& !poll->revotingDisabled()) {
		menu->addAction(
			tr::lng_polls_retract(tr::now),
			[=] { poll->session().api().polls().sendVotes(itemId, {}); },
			&st::menuIconRetractVote);
	}
	if (replyToOption) {
		menu->addAction(
			tr::lng_context_reply_to_poll_option(
				tr::now,
				Ui::Text::FixAmpersandInAction),
			std::move(replyToOption),
			&st::menuIconReply);
	}
	const auto a = poll->answerByOption(pollOption);
	if (!a) {
		return;
	}
	auto text = a->text;
	menu->addAction(
		tr::lng_context_copy_poll_option(tr::now),
		[text = TextForMimeData::Rich(std::move(text))] {
			TextUtilities::SetClipboardText(text);
		},
		&st::menuIconCopy);
	if (item->hasDirectLink()) {
		const auto link = item->history()->session().api()
			.exportDirectMessageLink(item, false);
		const auto separator = (link.indexOf('?') >= 0) ? u'&' : u'?';
		const auto optionLink = link
			+ separator
			+ u"option="_q
			+ PollOptionToLink(pollOption);
		menu->addAction(
			tr::lng_context_copy_poll_option_link(tr::now),
			[optionLink] {
				QGuiApplication::clipboard()->setText(optionLink);
			},
			&st::menuIconLink);
	}
	const auto canDelete = [&] {
		if (!a->addedDate) {
			return false;
		}
		if (poll->creator()) {
			return true;
		}
		if (a->addedBy && a->addedBy->isSelf()) {
			const auto period = poll->session()
				.appConfig()
				.pollAnswerDeletePeriod();
			return (base::unixtime::now() - a->addedDate) < period;
		}
		return false;
	}();
	if (canDelete) {
		menu->addAction(
			tr::lng_context_delete_poll_option(tr::now),
			[=] {
				if (const auto item = owner->message(itemId)) {
					if (const auto media = item->media()) {
						if (const auto poll = media->poll()) {
							poll->session().api().polls()
								.deleteAnswer(itemId, pollOption);
						}
					}
				}
			},
			&st::menuIconDelete);
	}
	if (const auto addedBy = a->addedBy) {
		menu->addSeparator(&st::expandedMenuSeparator);
		const auto date = a->addedDate
			? Ui::FormatDateTime(
				base::unixtime::parse(a->addedDate))
			: QString();
		auto action = base::make_unique_q<Ui::WhoReactedEntryAction>(
			menu->menu(),
			nullptr,
			menu->menu()->st(),
			Ui::WhoReactedEntryData());
		const auto raw = action.get();
		const auto thumbnail = Ui::MakeUserpicThumbnail(addedBy);
		const auto size = st::defaultWhoRead.photoSize;
		const auto refresh = [=] {
			raw->setData({
				.text = tr::lng_polls_option_added_by(
					tr::now,
					lt_user,
					addedBy->shortName()),
				.date = date,
				.type = Ui::WhoReactedType::RefRecipient,
				.userpic = thumbnail->image(size),
				.callback = [=] { controller->showPeerInfo(addedBy); },
			});
		};
		thumbnail->subscribeToUpdates(refresh);
		refresh();
		menu->lifetime().add([=] {
			thumbnail->subscribeToUpdates(nullptr);
		});
		menu->addAction(std::move(action));
	}
	{
		auto packIds = std::vector<StickerSetIdentifier>();
		for (const auto &entity : a->text.entities) {
			if (entity.type() == EntityType::CustomEmoji) {
				const auto id = Data::ParseCustomEmojiData(entity.data());
				if (const auto set = owner->document(id)->sticker()) {
					if (set->set.id
						&& !ranges::contains(
							packIds,
							set->set.id,
							&StickerSetIdentifier::id)) {
						packIds.push_back(set->set);
					}
				}
			}
		}
		AddEmojiPacksAction(
			menu,
			std::move(packIds),
			EmojiPacksSource::PollOption,
			controller);
	}
}

void AttachPollOptionTabs(
		not_null<Ui::PopupMenu*> menu,
		QPoint desiredPosition) {
	if (!menu->hasStashedContent()) {
		return;
	}
	const auto &tabsSt = st::popupMenuPillTabs;
	const auto tabs = Ui::CreateChild<Ui::PillTabs>(
		menu.get(),
		std::vector<QString>{
			tr::lng_context_poll_option_tab(tr::now),
			tr::lng_context_poll_message_tab(tr::now),
		},
		0,
		tabsSt);

	const auto height = tabsSt.height;
	const auto margin = tabsSt.margin;
	tabs->setShadow(st::defaultBoxShadow);
	tabs->show();

	// Reserve space for tabs by increasing additional padding top.
	{
		auto padding = menu->additionalMenuPadding();
		auto margins = menu->additionalMenuMargins();
		padding.setTop(padding.top() + height + margin);
		menu->setAdditionalMenuPadding(padding, margins);
		menu->prepareGeometryFor(desiredPosition);
	}

	// Position tabs just above _inner (in the reserved padding space).
	const auto reposition = [=] {
		const auto inner = menu->inner();
		tabs->setGeometry(tabs->shadowExtend()
			+ QRect(
				inner.x(),
				inner.y() - height - margin,
				inner.width(),
				height));
	};
	reposition();

	// Wire tab changes to swap stashed content.
	tabs->activeIndexChanges(
	) | rpl::on_next([=](int index) {
		const auto direction = (index > 0)
			? Ui::PopupMenu::SwitchDirection::LeftToRight
			: Ui::PopupMenu::SwitchDirection::RightToLeft;
		crl::on_main(menu, [=] {
			menu->swapStashed(direction);
		});
	}, tabs->lifetime());

	// Reposition after geometry is prepared.
	menu->animatePhaseValue(
	) | rpl::on_next([=](Ui::PopupMenu::AnimatePhase phase) {
		if (phase == Ui::PopupMenu::AnimatePhase::StartShow) {
			reposition();
		}
	}, tabs->lifetime());

	menu->showStateValue(
	) | rpl::on_next([=](Ui::PopupMenu::ShowState showState) {
		if (showState.appearing) {
			tabs->show();
			tabs->raise();
			const auto raw = showState.widthProgress;
			const auto delayed = std::clamp(
				(raw - 0.4) / 0.6,
				0.,
				1.);
			tabs->setShowProgress(
				delayed,
				showState.opacity * delayed);
		} else if (showState.toggling) {
			tabs->setShowProgress(1., showState.opacity);
		} else {
			tabs->show();
			tabs->setShowProgress(1., 1.);
			reposition();
		}
	}, tabs->lifetime());
}

void AddGiftMessageAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<Window::SessionController*> controller) {
	const auto media = item->media();
	const auto gift = media ? media->gift() : nullptr;
	if (!gift || gift->type == Data::GiftType::BirthdaySuggest) {
		return;
	}
	const auto peer = item->history()->peer;
	const auto user = peer->asUser();
	const auto isGift = gift->slug.isEmpty() || !gift->channel;
	if (!isGift
		|| (user
			&& (user->isInaccessible() || user->isNotificationsUser()))) {
		return;
	}
	const auto starGiftUpgrade = gift->upgrade
		&& (gift->type == Data::GiftType::StarGift);
	const auto out = item->out();
	const auto outgoingGift = starGiftUpgrade ? !out : out;
	if (!outgoingGift
		&& (gift->type == Data::GiftType::ChatTheme
			|| gift->type == Data::GiftType::GiftOffer
			|| !Ui::CanSendStarGiftTo(peer))) {
		return;
	}
	menu->addAction(
		(outgoingGift
			? tr::lng_context_gift_send(tr::now)
			: tr::lng_gift_send_title(tr::now)),
		crl::guard(controller, [=] {
			Ui::ShowStarGiftBox(controller, peer);
		}),
		&st::menuIconGiftPremium);
}

void AddPollActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<PollData*> poll,
		not_null<HistoryItem*> item,
		Context context,
		not_null<Window::SessionController*> controller,
		bool skipRetractVote,
		bool skipViewStats) {
	const auto itemId = item->fullId();
	{
		constexpr auto kRadio = "\xf0\x9f\x94\x98";
		const auto radio = QString::fromUtf8(kRadio);
		auto text = poll->question;
		for (const auto &answer : poll->answers) {
			text.append('\n').append(radio).append(answer.text);
		}
		if (!Ui::SkipTranslate(text)) {
			ApplyContextMenuShortcut(menu, menu->addAction(
				tr::lng_context_translate(tr::now),
				[=] {
					if (const auto item = poll->owner().message(itemId)) {
					controller->show(Box(
						Ui::TranslateBox,
						item->history()->peer,
						MsgId(),
						std::move(text),
						item->forbidsForward()));
					}
				},
				&st::menuIconTranslate), Qt::Key_T);
		}
	}
	if ((context != Context::History)
		&& (context != Context::Replies)
		&& (context != Context::Pinned)
		&& (context != Context::ScheduledTopic)
		&& (context != Context::ChatPreview)) {
		return;
	}
	if (poll->canViewStats() && item->isRegular() && !skipViewStats) {
		menu->addAction(tr::lng_polls_view_stats(tr::now), [=] {
			ShowPollStatsBox(controller, itemId);
		}, &st::menuIconStats);
	}
	if (poll->closed()) {
		return;
	}
	if (!skipRetractVote
		&& poll->voted()
		&& !poll->quiz()
		&& !poll->revotingDisabled()) {
		menu->addAction(tr::lng_polls_retract(tr::now), [=] {
			poll->session().api().polls().sendVotes(itemId, {});
		}, &st::menuIconRetractVote);
	}
	if (item->canStopPoll()) {
		menu->addAction(tr::lng_polls_stop(tr::now), [=] {
			controller->show(Ui::MakeConfirmBox({
				.text = tr::lng_polls_stop_warning(),
				.confirmed = [=](Fn<void()> &&close) {
					close();
					if (const auto item = poll->owner().message(itemId)) {
						controller->session().api().polls().close(item);
					}
				},
				.confirmText = tr::lng_polls_stop_sure(),
				.cancelText = tr::lng_cancel(),
			}));
		}, &st::menuIconRemove);
	}
}

void AddSaveSoundForNotifications(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<DocumentData*> document,
		not_null<Window::SessionController*> controller) {
	if (ItemHasTtl(item)) {
		return;
	}
	const auto &ringtones = document->session().api().ringtones();
	if (document->size > ringtones.maxSize()) {
		return;
	} else if (ranges::contains(ringtones.list(), document->id)) {
		return;
	} else if (int(ringtones.list().size()) >= ringtones.maxSavedCount()) {
		return;
	} else if (document->song()) {
		if (document->duration() > ringtones.maxDuration()) {
			return;
		}
	} else if (document->voice()) {
		if (document->duration() > ringtones.maxDuration()) {
			return;
		}
	} else {
		return;
	}
	const auto show = controller->uiShow();
	const auto itemId = item->fullId();
	menu->addAction(tr::lng_context_save_custom_sound(tr::now), [=] {
		Api::ToggleSavedRingtone(
			document,
			itemId,
			[=] { show->showToast(
				tr::lng_ringtones_toast_added(tr::now)); },
			true);
	}, &st::menuIconSoundAdd);
}

void AddWhenEditedForwardedAuthorActionHelper(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<Window::SessionController*> controller,
		bool insertSeparator) {
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		if (!forwarded->story && forwarded->psaType.isEmpty()) {
			if (insertSeparator && !menu->empty()) {
				menu->addSeparator(&st::expandedMenuSeparator);
			}
			menu->addAction(Ui::WhenReadContextAction(
				menu.get(),
				Api::WhenOriginal(item->from(), forwarded->originalDate)));
		}
	} else if (const auto edited = item->Get<HistoryMessageEdited>()) {
		if (!item->hideEditedBadge()) {
			if (insertSeparator && !menu->empty()) {
				menu->addSeparator(&st::expandedMenuSeparator);
			}
			if (item->history()->session().messagePrimaryEditedDate()) {
				const auto sent = base::unixtime::parse(item->date());
				auto label = base::make_unique_q<Ui::Menu::MultilineAction>(
					menu->menu(),
					menu->st().menu,
					st::historyHasCustomEmoji,
					st::historyHasCustomEmojiPosition,
					tr::marked(tr::lng_sent_on(
						tr::now,
						lt_date,
						langDayOfMonthShort(sent.date()),
						lt_time,
						QLocale().toString(sent.time(), QLocale::ShortFormat))));
				label->setAttribute(Qt::WA_TransparentForMouseEvents);
				menu->addAction(std::move(label));
			} else {
				menu->addAction(Ui::WhenReadContextAction(
					menu.get(),
					Api::WhenEdited(item->from(), edited->date)));
			}
		}
	}
	if (item->canLookupMessageAuthor()) {
		if (insertSeparator && !menu->empty()) {
			menu->addSeparator(&st::expandedMenuSeparator);
		}
		menu->addAction(MakeMessageAuthorAction(menu, item, controller));
	}
}

void AddWhoReactedAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<QWidget*> context,
		not_null<HistoryItem*> item,
		not_null<Window::SessionController*> controller,
		WhoReactedMenuPart part) {
	if (!GetEnhancedBool("show_message_context_read_info")) {
		return;
	}
	const auto userPeer = item->history()->peer->isUser();
	if (!userPeer && part == WhoReactedMenuPart::WithoutReactions) {
		AddWhenEditedForwardedAuthorActionHelper(
			menu,
			item,
			controller,
			true);
		return;
	} else if (userPeer && part == WhoReactedMenuPart::ReactionsOnly) {
		return;
	}
	const auto whoReadIds = std::make_shared<Api::WhoReadList>();
	const auto weak = base::make_weak(menu.get());
	const auto user = item->history()->peer;
	const auto showOrPremium = [=] {
		if (const auto strong = weak.get()) {
			strong->hideMenu();
		}
		const auto type = Ui::ShowOrPremium::ReadTime;
		const auto name = user->shortName();
		auto box = Box(Ui::ShowOrPremiumBox, type, name, [=] {
			const auto api = &controller->session().api();
			api->globalPrivacy().updateHideReadTime({});
		}, [=] {
			Settings::ShowPremium(controller, u"revtime_hidden"_q);
		});
		controller->show(std::move(box));
	};
	const auto itemId = item->fullId();
	const auto participantChosen = [=](Ui::WhoReadParticipant who) {
		if (const auto strong = weak.get()) {
			strong->hideMenu();
		}
		const auto participant = user->owner().peer(PeerId(who.id));
		Reactions::ShowReactionParticipantInfo(
			controller,
			participant,
			user,
			itemId.msg,
			who.dateReacted);
	};
	const auto moderateReactionChosen = MakeModerateReactionChosen(
		controller,
		itemId,
		user,
		[=] {
			if (const auto strong = weak.get()) {
				strong->hideMenu();
			}
		});
	const auto showAllChosen = [=, itemId = item->fullId()]{
		// Pressing on an item that has a submenu doesn't hide it :(
		if (const auto strong = weak.get()) {
			strong->hideMenu();
		}
		if (const auto item = controller->session().data().message(itemId)) {
			controller->showSection(
				std::make_shared<Info::Memento>(
					whoReadIds,
					itemId,
					HistoryView::Reactions::DefaultSelectedTab(
						item,
						whoReadIds)));
		}
	};
	if (userPeer) {
		AddWhenEditedForwardedAuthorActionHelper(
			menu,
			item,
			controller,
			false);
		menu->addAction(Ui::WhenReadContextAction(
			menu.get(),
			Api::WhoReacted(item, context, st::defaultWhoRead, whoReadIds),
			showOrPremium));
		return;
	}
	menu->addAction(Ui::WhoReactedContextAction(
		menu.get(),
		Api::WhoReacted(item, context, st::defaultWhoRead, whoReadIds),
		Data::ReactedMenuFactory(&controller->session()),
		participantChosen,
		showAllChosen,
		moderateReactionChosen));
	if (part != WhoReactedMenuPart::ReactionsOnly) {
		AddWhenEditedForwardedAuthorActionHelper(
			menu,
			item,
			controller,
			true);
	}
}

void MaybeAddWhenEditedForwardedAction(
			not_null<Ui::PopupMenu*> menu,
			not_null<HistoryItem*> item,
			not_null<Window::SessionController*> controller) {
		if (!GetEnhancedBool("show_message_context_read_info")) {
			return;
		}
		AddWhenEditedForwardedAuthorActionHelper(menu, item, controller, true);
	}

void AddEditTagAction(
		not_null<Ui::PopupMenu*> menu,
		const Data::ReactionId &id,
		not_null<Window::SessionController*> controller) {
	const auto owner = &controller->session().data();
	const auto editLabel = owner->reactions().myTagTitle(id).isEmpty()
		? tr::lng_context_tag_add_name(tr::now)
		: tr::lng_context_tag_edit_name(tr::now);
	menu->addAction(editLabel, [=] {
		controller->show(Box(EditTagBox, controller, id));
	}, &st::menuIconTagRename);
}

void AddTagPackAction(
		not_null<Ui::PopupMenu*> menu,
		const Data::ReactionId &id,
		not_null<Window::SessionController*> controller) {
	if (const auto custom = id.custom()) {
		const auto owner = &controller->session().data();
		if (const auto set = owner->document(custom)->sticker()) {
			if (set->set.id) {
				AddEmojiPacksAction(
					menu,
					{ set->set },
					EmojiPacksSource::Tag,
					controller);
			}
		}
	}
}

void ShowTagMenu(
		not_null<base::unique_qptr<Ui::PopupMenu>*> menu,
		QPoint position,
		not_null<QWidget*> context,
		not_null<HistoryItem*> item,
		const Data::ReactionId &id,
		not_null<Window::SessionController*> controller) {
	using namespace Data;
	const auto itemId = item->fullId();
	const auto owner = &controller->session().data();
	*menu = base::make_unique_q<Ui::PopupMenu>(
		context,
		st::popupMenuExpandedSeparator);
	(*menu)->addAction(tr::lng_context_filter_by_tag(tr::now), [=] {
		HashtagClickHandler(SearchTagToQuery(id)).onClick({
			.button = Qt::LeftButton,
			.other = QVariant::fromValue(ClickHandlerContext{
				.sessionWindow = controller,
			}),
		});
	}, &st::menuIconTagFilter);

	AddEditTagAction(menu->get(), id, controller);

	const auto removeTag = [=] {
		if (const auto item = owner->message(itemId)) {
			const auto &list = item->reactions();
			if (ranges::contains(list, id, &MessageReaction::id)) {
				item->toggleReaction(id, HistoryReactionSource::Quick);
			}
		}
	};
	(*menu)->addAction(base::make_unique_q<Ui::Menu::Action>(
		(*menu)->menu(),
		st::menuWithIconsAttention,
		tr::lng_context_remove_tag(tr::now),
		removeTag,
		&st::menuIconTagRemoveAttention,
		&st::menuIconTagRemoveAttention));

	AddTagPackAction(menu->get(), id, controller);

	(*menu)->popup(position);
}

void ShowTagInListMenu(
		not_null<base::unique_qptr<Ui::PopupMenu>*> menu,
		QPoint position,
		not_null<QWidget*> context,
		const Data::ReactionId &id,
		not_null<Window::SessionController*> controller) {
	*menu = base::make_unique_q<Ui::PopupMenu>(
		context,
		st::popupMenuExpandedSeparator);

	AddEditTagAction(menu->get(), id, controller);
	AddTagPackAction(menu->get(), id, controller);

	(*menu)->popup(position);
}

void AddCopyFilename(
		not_null<Ui::PopupMenu*> menu,
		not_null<DocumentData*> document,
		Fn<bool()> showCopyRestrictionForSelected) {
	const auto filenameToCopy = [&] {
		if (document->isAudioFile()) {
			return TextForMimeData().append(
				Ui::Text::FormatSongNameFor(document).string());
		} else if (document->sticker()
			|| document->isAnimation()
			|| document->isVideoMessage()
			|| document->isVideoFile()
			|| document->isVoiceMessage()) {
			return TextForMimeData();
		} else {
			return TextForMimeData().append(document->filename());
		}
	}();
	if (!filenameToCopy.empty()) {
		menu->addAction(tr::lng_context_copy_filename(tr::now), [=] {
			if (!showCopyRestrictionForSelected()) {
				TextUtilities::SetClipboardText(filenameToCopy);
			}
		}, &st::menuIconCopy);
	}
}

void ShowWhoReactedMenu(
		not_null<base::unique_qptr<Ui::PopupMenu>*> menu,
		QPoint position,
		not_null<QWidget*> context,
		not_null<HistoryItem*> item,
		const Data::ReactionId &id,
		not_null<Window::SessionController*> controller,
		rpl::lifetime &lifetime) {
	if (item->reactionsAreTags()) {
		ShowTagMenu(menu, position, context, item, id, controller);
		return;
	}

	struct State {
		int addedToBottom = 0;
	};
	const auto itemId = item->fullId();
	const auto originPeer = item->history()->peer;
	const auto participantChosen = [=](Ui::WhoReadParticipant who) {
		const auto participant = originPeer->owner().peer(PeerId(who.id));
		Reactions::ShowReactionParticipantInfo(
			controller,
			participant,
			originPeer,
			itemId.msg,
			who.dateReacted);
	};
	const auto moderateReactionChosen = MakeModerateReactionChosen(
		controller,
		itemId,
		originPeer,
		[=] {
			if (*menu) {
				(*menu)->hideMenu();
			}
		});
	const auto showAllChosen = [=, itemId = item->fullId()]{
		if (const auto item = controller->session().data().message(itemId)) {
			controller->showSection(std::make_shared<Info::Memento>(
				nullptr,
				itemId,
				HistoryView::Reactions::DefaultSelectedTab(item, id)));
		}
	};
	const auto owner = &controller->session().data();
	const auto filler = lifetime.make_state<Ui::WhoReactedListMenu>(
		Data::ReactedMenuFactory(&controller->session()),
		participantChosen,
		showAllChosen,
		moderateReactionChosen);
	const auto state = lifetime.make_state<State>();
	Api::WhoReacted(
		item,
		id,
		context,
		st::defaultWhoRead
	) | rpl::filter([=](const Ui::WhoReadContent &content) {
		return content.state != Ui::WhoReadState::Unknown;
	}) | rpl::on_next([=, &lifetime](Ui::WhoReadContent &&content) {
		const auto creating = !*menu;
		const auto appendBottom = [=] {
			state->addedToBottom = 0;
			if (const auto custom = id.custom()) {
				if (const auto set = owner->document(custom)->sticker()) {
					if (set->set.id) {
						state->addedToBottom = 2;
						AddEmojiPacksAction(
							menu->get(),
							{ set->set },
							EmojiPacksSource::Reaction,
							controller);
					}
				}
			}
		};
		if (creating) {
			*menu = base::make_unique_q<Ui::PopupMenu>(
				context,
				st::whoReadMenu);
			(*menu)->lifetime().add(base::take(lifetime));
			Tgw::ListSelection::Watch(context, menu->get());
		}
		filler->populate(
			menu->get(),
			content,
			nullptr,
			state->addedToBottom,
			appendBottom);
		if (creating) {
			if (!(*menu)->empty() && AttachReactionPreviewToMenu(
					not_null(menu->get()),
					controller,
					position,
					itemId,
					id)) {
				(*menu)->popupPrepared();
			} else {
				(*menu)->popup(position);
			}
		}
	}, lifetime);
}

std::vector<StickerSetIdentifier> CollectEmojiPacks(
		not_null<HistoryItem*> item,
		EmojiPacksSource source) {
	auto result = std::vector<StickerSetIdentifier>();
	const auto owner = &item->history()->owner();
	const auto push = [&](DocumentId id) {
		if (const auto set = owner->document(id)->sticker()) {
			if (set->set.id
				&& !ranges::contains(
					result,
					set->set.id,
					&StickerSetIdentifier::id)) {
				result.push_back(set->set);
			}
		}
	};
	switch (source) {
	case EmojiPacksSource::Message:
		for (const auto &entity : item->originalText().entities) {
			if (entity.type() == EntityType::CustomEmoji) {
				const auto data = Data::ParseCustomEmojiData(entity.data());
				push(data);
			}
		}
		break;
	default: Unexpected("Source in CollectEmojiPacks.");
	}
	return result;
}

void AddEmojiPacksAction(
		not_null<Ui::PopupMenu*> menu,
		std::vector<StickerSetIdentifier> packIds,
		EmojiPacksSource source,
		not_null<Window::SessionController*> controller) {
	if (packIds.empty()) {
		return;
	}

	const auto count = int(packIds.size());
	const auto manager = &controller->session().data().customEmojiManager();
	const auto name = (count == 1)
		? TextWithEntities{ manager->lookupSetName(packIds[0].id) }
		: TextWithEntities();
	if (!menu->empty()) {
		menu->addSeparator();
	}
	auto text = [&] {
		switch (source) {
		case EmojiPacksSource::Message:
			return name.text.isEmpty()
				? tr::lng_context_animated_emoji_many(
					tr::now,
					lt_count,
					count,
					tr::rich)
				: tr::lng_context_animated_emoji(
					tr::now,
					lt_name,
					TextWithEntities{ name },
					tr::rich);
		case EmojiPacksSource::Tag:
			return tr::lng_context_animated_tag(
				tr::now,
				lt_name,
				TextWithEntities{ name },
				tr::rich);
		case EmojiPacksSource::Reaction:
			if (!name.text.isEmpty()) {
				return tr::lng_context_animated_reaction(
					tr::now,
					lt_name,
					TextWithEntities{ name },
					tr::rich);
			}
			return tr::lng_context_animated_reactions_many(
				tr::now,
				lt_count,
				count,
				tr::rich);
		case EmojiPacksSource::PollOption:
			return name.text.isEmpty()
				? tr::lng_context_animated_poll_option_many(
					tr::now,
					lt_count,
					count,
					tr::rich)
				: tr::lng_context_animated_poll_option(
					tr::now,
					lt_name,
					TextWithEntities{ name },
					tr::rich);
		}
		Unexpected("Source in AddEmojiPacksAction.");
	}();
	auto button = base::make_unique_q<Ui::Menu::MultilineAction>(
		menu->menu(),
		menu->st().menu,
		st::historyHasCustomEmoji,
		st::historyHasCustomEmojiPosition,
		std::move(text));
	const auto weak = base::make_weak(controller);
	button->setActionTriggered([=] {
		const auto strong = weak.get();
		if (!strong) {
			return;
		} else if (packIds.size() > 1) {
			strong->show(Box<StickersBox>(strong->uiShow(), packIds));
			return;
		}
		// Single used emoji pack.
		strong->show(Box<StickerSetBox>(
			strong->uiShow(),
			packIds.front(),
			Data::StickersType::Emoji));
	});
	menu->addAction(std::move(button));
}

void AddEmojiPacksAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		EmojiPacksSource source,
		not_null<Window::SessionController*> controller) {
	AddEmojiPacksAction(
		menu,
		CollectEmojiPacks(item, source),
		source,
		controller);
}

void AddSelectRestrictionAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		bool addIcon) {
	const auto peer = item->history()->peer;
	if ((peer->allowsForwarding() && !item->forbidsForward())
		|| item->isSponsored()) {
		return;
	}
	if (addIcon && !menu->empty()) {
		menu->addSeparator();
	}
	const auto user = peer->asUser();
	auto button = base::make_unique_q<Ui::Menu::MultilineAction>(
		menu->menu(),
		menu->st().menu,
		st::historyHasCustomEmoji,
		((addIcon && !user)
			? st::historySponsoredAboutMenuLabelPosition
			: st::historyHasCustomEmojiPosition),
		(peer->isMegagroup()
			? tr::lng_context_noforwards_info_group(tr::now, tr::rich)
			: (peer->isChannel())
			? tr::lng_context_noforwards_info_channel(tr::now, tr::rich)
			: (user && user->isBot())
			? tr::lng_context_noforwards_info_bot(tr::now, tr::rich)
			: user
			? ((user->flags() & UserDataFlag::NoForwardsMyEnabled)
				? tr::lng_context_noforwards_info_mine(tr::now, tr::rich)
				: tr::lng_context_noforwards_info_his(
					tr::now,
					lt_user,
					tr::bold(user->shortName()),
					tr::rich))
			: tr::lng_context_noforwards_info_channel(tr::now, tr::rich)),
		(addIcon && !user) ? &st::menuIconCopyright : nullptr);
	button->setAttribute(Qt::WA_TransparentForMouseEvents);
	menu->addAction(std::move(button));
}

void AddStickerSetOwnerActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<DocumentData*> document,
	HistoryItem* item) {
	if (document->sticker() && document->sticker()->set) {
		if (!menu->empty()) {
			menu->addSeparator();
		}

		const auto author = [=] {
			auto ownerId = document->sticker()->set.id >> 32;
			if ((document->sticker()->set.id >> 16 & 0xff) == 0x3f) {
				ownerId |= 0x80000000;
			}
			if (document->sticker()->set.id >> 24 & 0xff) {
				ownerId += 0x100000000;
			}
			const auto peer = document->session().data().peerLoaded(static_cast<PeerId>(ownerId));
			if (peer != nullptr) {
				if (const auto window = document->session().tryResolveWindow()) {
					window->showPeerInfo(peer);
				}
			} else {
				QGuiApplication::clipboard()->setText(QString::number(ownerId));
				Ui::Toast::Show(tr::lng_code_copied(tr::now));
			}
		};

		menu->addAction(
			tr::lng_channel_admin_status_creator(tr::now),
			[=] { author(); },
			&st::menuIconProfile);
	}
}
void AddEphemeralMessageActions(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Ui::Show> show,
		not_null<HistoryItem*> item) {
	const auto owner = &item->history()->owner();
	const auto session = &item->history()->session();
	const auto itemId = item->fullId();
	const auto anchored = IsAnchoredEphemeral(item);
	if (!anchored && !item->isEphemeral()) {
		return;
	}
	if (!item->out()) {
		menu->addAction(tr::lng_context_report_msg(tr::now), [=] {
			if (const auto item = owner->message(itemId)) {
				ShowReportEphemeralBox(show, item);
			}
		}, &st::menuIconReport);
	}
	if (anchored) {
		menu->addAction(base::make_unique_q<RevertAction>(
			menu->menu(),
			st::menuWithIconsAttention,
			[=] {
				if (const auto item = owner->message(itemId)) {
					session->ephemeralMessages().deleteMessage(item);
				}
			}));
		return;
	}
	menu->addAction(tr::lng_context_delete_msg(tr::now), [=] {
		show->show(Ui::MakeConfirmBox({
			.text = tr::lng_selected_delete_sure_this(),
			.confirmed = [=](Fn<void()> &&close) {
				close();
				if (const auto item = owner->message(itemId)) {
					session->ephemeralMessages().deleteMessage(item);
				}
			},
			.confirmText = tr::lng_box_delete(),
			.confirmStyle = &st::attentionBoxButton,
		}));
	}, &st::menuIconDelete);
}

void AddEphemeralAboutAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	if (IsAnchoredEphemeral(item)) {
		InsertPollMenuLabel(
			menu,
			tr::lng_ephemeral_anchored_visible_you(tr::now, tr::marked),
			menu->st().menu.separator);
		return;
	} else if (!item->isEphemeral()) {
		return;
	}
	if (!menu->empty()) {
		menu->addSeparator();
	}
	auto label = base::make_unique_q<Ui::Menu::MultilineAction>(
		menu->menu(),
		menu->st().menu,
		st::historyHasCustomEmoji,
		st::historyHasCustomEmojiPosition,
		tr::lng_ephemeral_about(tr::now, tr::rich));
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	menu->addAction(std::move(label));
}

TextWithEntities TransribedText(not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	if (!document || !document->isVoiceMessage()) {
		return {};
	}
	const auto &entry = document->session().api().transcribes().entry(item);
	if (!entry.requestId
		&& entry.shown
		&& !entry.toolong
		&& !entry.failed
		&& !entry.pending
		&& !entry.result.isEmpty()) {
		return { entry.result };
	}
	return {};
}

bool ItemHasTtl(HistoryItem *item) {
	return (item && item->media())
		? (item->media()->ttlSeconds() > 0)
		: false;
}

} // namespace HistoryView
