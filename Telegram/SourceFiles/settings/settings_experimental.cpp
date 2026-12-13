/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/settings_experimental.h"

#include "base/assertion.h"
#include "base/options.h"
#include "boxes/moderate_messages_box.h"
#include "chat_helpers/stickers_list_widget.h"
#include "chat_helpers/tabbed_panel.h"
#include "core/application.h"
#include "core/experimental_options.h"
#include "core/launcher.h"
#include "core/sandbox.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_widget.h"
#include "ffmpeg/ffmpeg_utility.h"
#include "history/view/controls/compose_controls_common.h"
#include "history/view/history_view_message.h"
#include "history/history_item_components.h"
#include "info/profile/tabs/adapters/info_profile_tab_media.h"
#include "info/profile/tabs/info_profile_tabs_host.h"
#include "info/profile/info_profile_actions.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "media/player/media_player_instance.h"
#include "mtproto/session_private.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/controls/compose_ai_button_factory.h"
#include "ui/gl/gl_detection.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_entity.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/kinetic_scroller.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/search_field_controller.h"
#include "ui/vertical_list.h"
#include "webview/webview_embed.h"
#include "window/main_window.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "window/window_filters_favorite.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QJsonDocument>
#include <QtGui/QGuiApplication>

#include "ui/chat/chat_style.h"

namespace Settings {
namespace {

[[nodiscard]] QString ExperimentalOptionName(
		const base::options::option<bool> &option) {
	const auto &id = option.id();
	if (id == ChatHelpers::kOptionTabbedPanelShowOnClick) {
		return tr::lng_settings_experimental_tabbed_panel_show_on_click(
			tr::now);
	} else if (id == Dialogs::kOptionForumHideChatsList) {
		return tr::lng_settings_experimental_forum_hide_chats_list(tr::now);
	} else if (id == Dialogs::kOptionDialogsUnreadOnTop) {
		return tr::lng_settings_experimental_dialogs_unread_on_top(tr::now);
	} else if (id == Core::kOptionFractionalScalingEnabled) {
		return tr::lng_settings_experimental_fractional_scaling_enabled(
			tr::now);
	} else if (id == Core::kOptionHighDpiDownscale) {
		return tr::lng_settings_experimental_high_dpi_downscale(tr::now);
	} else if (id == Window::kOptionViewProfileInChatsListContextMenu) {
		return tr::lng_settings_experimental_view_profile_in_chats_list_context_menu(
			tr::now);
	} else if (id == Dialogs::kOptionCtrlClickChatNewWindow) {
		return tr::lng_settings_experimental_ctrl_click_chat_new_window(
			tr::now);
	} else if (id == Info::Profile::kOptionShowPeerIdBelowAbout) {
		return tr::lng_settings_experimental_show_peer_id_below_about(
			tr::now);
	} else if (id == Info::Profile::kOptionShowChannelJoinedBelowAbout) {
		return tr::lng_settings_experimental_show_channel_joined_below_about(
			tr::now);
	} else if (id == Info::Profile::kOptionProfileMediaTabs) {
		return tr::lng_settings_experimental_profile_media_tabs(tr::now);
	} else if (id == Info::Profile::kOptionProfileMediaTabsExpanded) {
		return tr::lng_settings_experimental_profile_media_tabs_expanded(
			tr::now);
	} else if (id == Ui::kOptionUseSmallMsgBubbleRadius) {
		return tr::lng_settings_experimental_use_small_msg_bubble_radius(
			tr::now);
	} else if (id == Ui::kOptionUncoloredQuote) {
		return tr::lng_settings_experimental_uncolored_quote(tr::now);
	} else if (id == Media::Player::kOptionDisableAutoplayNext) {
		return tr::lng_settings_experimental_disable_autoplay_next(tr::now);
	} else if (id == Webview::kOptionWebviewDebugEnabled) {
		return tr::lng_settings_experimental_webview_debug_enabled(tr::now);
	} else if (id == Webview::kOptionWebviewLegacyEdge) {
		return tr::lng_settings_experimental_webview_legacy_edge(tr::now);
	} else if (id == kOptionAutoScrollInactiveChat) {
		return tr::lng_settings_experimental_auto_scroll_inactive_chat(
			tr::now);
	} else if (id == Window::Notifications::kOptionHideReplyButton) {
		return tr::lng_settings_experimental_hide_reply_button(tr::now);
	} else if (id == Window::Notifications::kOptionCustomNotification) {
		return tr::lng_settings_experimental_custom_notification(tr::now);
	} else if (id == Window::Notifications::kOptionGNotification) {
		return tr::lng_settings_experimental_gnotification(tr::now);
	} else if (id == Core::kOptionFreeType) {
		return tr::lng_settings_experimental_freetype(tr::now);
	} else if (id == Core::kOptionSkipUrlSchemeRegister) {
		return tr::lng_settings_experimental_skip_url_scheme_register(
			tr::now);
	} else if (id == Core::kOptionDeadlockDetector) {
		return tr::lng_settings_experimental_deadlock_detector(tr::now);
	} else if (id == Window::kOptionNewWindowsSizeAsFirst) {
		return tr::lng_settings_experimental_new_windows_size_as_first(
			tr::now);
	} else if (id == MTP::details::kOptionPreferIPv6) {
		return tr::lng_settings_experimental_prefer_ipv6(tr::now);
	} else if (id == kOptionFastButtonsMode) {
		return tr::lng_settings_experimental_fast_buttons_mode(tr::now);
	} else if (id == Window::kOptionDisableTouchbar) {
		return tr::lng_settings_experimental_disable_touchbar(tr::now);
	} else if (id == kModerateCommonGroups) {
		return tr::lng_settings_experimental_moderate_common_groups(
			tr::now);
	} else if (id == kForceComposeSearchOneColumn) {
		return tr::lng_settings_experimental_force_compose_search_one_column(
			tr::now);
	} else if (id == ChatHelpers::kOptionUnlimitedRecentStickers) {
		return tr::lng_settings_experimental_unlimited_recent_stickers(
			tr::now);
	} else if (id == Dialogs::Ui::kOptionDialogsMuteIcon) {
		return tr::lng_settings_experimental_dialogs_mute_icon(tr::now);
	} else if (id == Ui::GL::kOptionUseQtRhi) {
		return tr::lng_settings_experimental_use_qt_rhi(tr::now);
	} else if (id == Ui::GL::kOptionForceANGLE) {
		return tr::lng_settings_experimental_force_angle(tr::now);
	} else if (id == Window::kOptionExternalMediaViewer) {
		return tr::lng_settings_experimental_external_media_viewer(tr::now);
	} else if (id == Ui::kOptionHideAiButton) {
		return tr::lng_settings_experimental_hide_ai_button(tr::now);
	} else if (id == HistoryView::kOptionUnlimitedMessageWidth) {
		return tr::lng_settings_experimental_unlimited_message_width(
			tr::now);
	} else if (id == HistoryView::Controls::kOptionMacCmdReplyImmediately) {
		return tr::lng_settings_experimental_mac_cmd_reply_immediately(
			tr::now);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	} else if (id == Ui::kOptionKineticScroller) {
		return tr::lng_settings_experimental_kinetic_scroller(tr::now);
#endif
	} else if (id == FFmpeg::kOptionFFmpegMultiThread) {
		return tr::lng_settings_experimental_ffmpeg_multithread(tr::now);
	} else if (id == kOptionUseNewChatView) {
		return tr::lng_settings_experimental_new_chat_view(tr::now);
	} else if (id == Ui::GL::kOptionEnableVulkanRhi) {
		return tr::lng_settings_experimental_enable_vulkan(tr::now);
	} else if (id == Window::Notifications::kOptionMacModernNotifications) {
		return tr::lng_settings_experimental_mac_modern_notifications(
			tr::now);
	}
	const auto &name = option.name();
	return name.isEmpty() ? option.id() : name;
}

[[nodiscard]] QString ExperimentalOptionDescription(
		const base::options::option<bool> &option) {
	const auto &id = option.id();
	if (id == ChatHelpers::kOptionTabbedPanelShowOnClick) {
		return tr::lng_settings_experimental_tabbed_panel_show_on_click_desc(
			tr::now);
	} else if (id == Dialogs::kOptionForumHideChatsList) {
		return tr::lng_settings_experimental_forum_hide_chats_list_desc(
			tr::now);
	} else if (id == Dialogs::kOptionDialogsUnreadOnTop) {
		return tr::lng_settings_experimental_dialogs_unread_on_top_desc(
			tr::now);
	} else if (id == Core::kOptionFractionalScalingEnabled) {
		return tr::lng_settings_experimental_fractional_scaling_enabled_desc(
			tr::now);
	} else if (id == Core::kOptionHighDpiDownscale) {
		return tr::lng_settings_experimental_high_dpi_downscale_desc(
			tr::now);
	} else if (id == Window::kOptionViewProfileInChatsListContextMenu) {
		return tr::lng_settings_experimental_view_profile_in_chats_list_context_menu_desc(
			tr::now);
	} else if (id == Dialogs::kOptionCtrlClickChatNewWindow) {
		return tr::lng_settings_experimental_ctrl_click_chat_new_window_desc(
			tr::now);
	} else if (id == Info::Profile::kOptionShowPeerIdBelowAbout) {
		return tr::lng_settings_experimental_show_peer_id_below_about_desc(
			tr::now);
	} else if (id == Info::Profile::kOptionShowChannelJoinedBelowAbout) {
		return tr::lng_settings_experimental_show_channel_joined_below_about_desc(
			tr::now);
	} else if (id == Info::Profile::kOptionProfileMediaTabs) {
		return tr::lng_settings_experimental_profile_media_tabs_desc(tr::now);
	} else if (id == Info::Profile::kOptionProfileMediaTabsExpanded) {
		return tr::lng_settings_experimental_profile_media_tabs_expanded_desc(
			tr::now);
	} else if (id == Ui::kOptionUseSmallMsgBubbleRadius) {
		return tr::lng_settings_experimental_use_small_msg_bubble_radius_desc(
			tr::now);
	} else if (id == Ui::kOptionUncoloredQuote) {
		return tr::lng_settings_experimental_uncolored_quote_desc(tr::now);
	} else if (id == Media::Player::kOptionDisableAutoplayNext) {
		return tr::lng_settings_experimental_disable_autoplay_next_desc(
			tr::now);
	} else if (id == Webview::kOptionWebviewDebugEnabled) {
		return tr::lng_settings_experimental_webview_debug_enabled_desc(
			tr::now);
	} else if (id == Webview::kOptionWebviewLegacyEdge) {
		return tr::lng_settings_experimental_webview_legacy_edge_desc(
			tr::now);
	} else if (id == kOptionAutoScrollInactiveChat) {
		return tr::lng_settings_experimental_auto_scroll_inactive_chat_desc(
			tr::now);
	} else if (id == Window::Notifications::kOptionHideReplyButton) {
		return tr::lng_settings_experimental_hide_reply_button_desc(
			tr::now);
	} else if (id == Window::Notifications::kOptionCustomNotification) {
		return tr::lng_settings_experimental_custom_notification_desc(
			tr::now);
	} else if (id == Window::Notifications::kOptionGNotification) {
		return tr::lng_settings_experimental_gnotification_desc(tr::now);
	} else if (id == Core::kOptionFreeType) {
		return tr::lng_settings_experimental_freetype_desc(tr::now);
	} else if (id == Core::kOptionSkipUrlSchemeRegister) {
		return tr::lng_settings_experimental_skip_url_scheme_register_desc(
			tr::now);
	} else if (id == Core::kOptionDeadlockDetector) {
		return tr::lng_settings_experimental_deadlock_detector_desc(
			tr::now);
	} else if (id == Window::kOptionNewWindowsSizeAsFirst) {
		return tr::lng_settings_experimental_new_windows_size_as_first_desc(
			tr::now);
	} else if (id == MTP::details::kOptionPreferIPv6) {
		return tr::lng_settings_experimental_prefer_ipv6_desc(tr::now);
	} else if (id == kOptionFastButtonsMode) {
		return tr::lng_settings_experimental_fast_buttons_mode_desc(
			tr::now);
	} else if (id == kForceComposeSearchOneColumn) {
		return tr::lng_settings_experimental_force_compose_search_one_column_desc(
			tr::now);
	} else if (id == ChatHelpers::kOptionUnlimitedRecentStickers) {
		return tr::lng_settings_experimental_unlimited_recent_stickers_desc(
			tr::now);
	} else if (id == Dialogs::Ui::kOptionDialogsMuteIcon) {
		return tr::lng_settings_experimental_dialogs_mute_icon_desc(tr::now);
	} else if (id == Window::kOptionExternalMediaViewer) {
		return tr::lng_settings_experimental_external_media_viewer_desc(
			tr::now);
	} else if (id == Ui::kOptionHideAiButton) {
		return tr::lng_settings_experimental_hide_ai_button_desc(tr::now);
	} else if (id == HistoryView::kOptionUnlimitedMessageWidth) {
		return tr::lng_settings_experimental_unlimited_message_width_desc(
			tr::now);
	} else if (id == HistoryView::Controls::kOptionMacCmdReplyImmediately) {
		return tr::lng_settings_experimental_mac_cmd_reply_immediately_desc(
			tr::now);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	} else if (id == Ui::kOptionKineticScroller) {
		return tr::lng_settings_experimental_kinetic_scroller_desc(tr::now);
#endif
	} else if (id == FFmpeg::kOptionFFmpegMultiThread) {
		return tr::lng_settings_experimental_ffmpeg_multithread_desc(tr::now);
	} else if (id == kOptionUseNewChatView) {
		return tr::lng_settings_experimental_new_chat_view_desc(tr::now);
	} else if (id == Ui::GL::kOptionUseQtRhi) {
		return tr::lng_settings_experimental_use_qt_rhi_desc(tr::now);
	} else if (id == Ui::GL::kOptionForceANGLE) {
		return tr::lng_settings_experimental_force_angle_desc(tr::now);
	} else if (id == Ui::GL::kOptionEnableVulkanRhi) {
		return tr::lng_settings_experimental_enable_vulkan_desc(tr::now);
	} else if (id == Window::Notifications::kOptionMacModernNotifications) {
		return tr::lng_settings_experimental_mac_modern_notifications_desc(
			tr::now);
	}
	return option.description();
}

const auto kOptionsClipboardPrefix = u"tdesktop-flags:"_q;

struct DecodeOptionsResult {
	bool ok = false;
	QString json;
};

[[nodiscard]] QString EncodeOptionsToText(const QString &json) {
	const auto flags = QByteArray::Base64UrlEncoding
		| QByteArray::OmitTrailingEquals;
	return kOptionsClipboardPrefix
		+ qs(qCompress(json.toLatin1(), 9).toBase64(flags));
}

[[nodiscard]] DecodeOptionsResult DecodeOptionsFromText(const QString &text) {
	auto result = DecodeOptionsResult();
	if (!text.startsWith(kOptionsClipboardPrefix)) {
		return result;
	}
	auto encoded = QStringView(text).mid(
		kOptionsClipboardPrefix.size()).toLatin1();
	const auto compressed = QByteArray::fromBase64Encoding(
		std::move(encoded),
		QByteArray::Base64UrlEncoding
			| QByteArray::AbortOnBase64DecodingErrors);
	if (!compressed || (*compressed).isEmpty()) {
		return result;
	}
	const auto decoded = qUncompress(*compressed);
	if (decoded.isEmpty()) {
		return result;
	}

	auto error = QJsonParseError();
	const auto parsed = QJsonDocument::fromJson(decoded, &error);
	if ((error.error != QJsonParseError::NoError) || !parsed.isObject()) {
		return result;
	}
	result.ok = true;
	result.json = QString::fromUtf8(decoded);
	return result;
}

enum class ImportResult {
	Done,
	Invalid,
	Unsupported,
};

[[nodiscard]] ImportResult ImportOptions(const QString &text) {
	const auto decoded = DecodeOptionsFromText(text.trimmed());
	if (!decoded.ok) {
		return ImportResult::Invalid;
	}
	return base::options::deserialize(
		Core::MigrateExperimentalOptions(decoded.json))
		? ImportResult::Done
		: ImportResult::Unsupported;
}

void ImportOptionsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::Controller*> window,
		Fn<void()> imported) {
	box->setTitle(tr::lng_settings_experimental_import_title());

	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::NoNewlines,
		tr::lng_settings_experimental_import_code()));

	const auto save = [=] {
		const auto result = ImportOptions(field->getLastText());
		if (result == ImportResult::Invalid) {
			field->showError();
			box->showToast(
				tr::lng_settings_experimental_import_code_invalid(tr::now));
			return;
		} else if (result == ImportResult::Unsupported) {
			field->showError();
			box->showToast(
				tr::lng_settings_experimental_import_unsupported(tr::now));
			return;
		}
		imported();
		box->closeBox();
		window->showToast(
			tr::lng_settings_experimental_import_applied(tr::now));
	};
	field->submits() | rpl::on_next(save, field->lifetime());

	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
}

void SetupCopyDeepLink(
		not_null<Window::Controller*> window,
		not_null<Button*> button,
		const QString &id) {
	const auto link = u"tg://settings/experimental/"_q + id;
	const auto menu
		= button->lifetime().make_state<base::unique_qptr<Ui::PopupMenu>>();
	button->events(
	) | rpl::filter([](not_null<QEvent*> e) {
		return e->type() == QEvent::ContextMenu;
	}) | rpl::on_next([=](not_null<QEvent*> e) {
		*menu = base::make_unique_q<Ui::PopupMenu>(
			button,
			st::popupMenuWithIcons);
		(*menu)->addAction(
			tr::lng_settings_experimental_copy_deep_link(tr::now),
			[=] {
				TextUtilities::SetClipboardText({ link });
				window->showToast({
					.text = {
						tr::lng_settings_experimental_deep_link_copied(
							tr::now),
					},
					.iconLottie = u"toast/voip_invite"_q,
					.iconLottieSize = st::toastLottieIconSize,
				});
			},
			&st::menuIconCopy);
		(*menu)->popup(QCursor::pos());
		e->accept();
	}, button->lifetime());
}

[[nodiscard]] not_null<Button*> AddOptionRow(
		not_null<Ui::VerticalLayout*> container,
		const QString &name,
		const QString &description,
		bool relevant) {
	const auto &st = relevant
		? st::settingsButtonNoIcon
		: st::settingsOptionDisabled;
	if (description.isEmpty()) {
		const auto button = container->add(
			object_ptr<Button>(container, rpl::single(name), st));
		button->setAllowTextLines();
		return button;
	}
	const auto &titlePadding = st::settingsExperimentalTitlePadding;
	const auto &aboutPadding = st::settingsExperimentalAboutPadding;
	const auto button = Ui::CreateChild<Button>(
		container.get(),
		rpl::single(QString()),
		st);
	const auto title = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			name,
			(relevant
				? st::settingsExperimentalTitle
				: st::settingsExperimentalTitleDisabled)),
		titlePadding);
	const auto about = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			description,
			st::settingsExperimentalAbout),
		aboutPadding);
	title->setAttribute(Qt::WA_TransparentForMouseEvents);
	about->setAttribute(Qt::WA_TransparentForMouseEvents);
	rpl::combine(
		container->widthValue(),
		title->heightValue(),
		about->heightValue()
	) | rpl::on_next([=](int width, int titleHeight, int aboutHeight) {
		button->resize(width, titlePadding.top()
			+ titleHeight
			+ titlePadding.bottom()
			+ aboutPadding.top()
			+ aboutHeight
			+ aboutPadding.bottom());
	}, button->lifetime());
	title->topValue(
	) | rpl::on_next([=](int top) {
		button->moveToLeft(0, top - titlePadding.top());
	}, button->lifetime());
	button->show();
	return button;
}

struct OptionRow {
	not_null<Ui::VerticalLayout*> widget;
	QString searchable;
};

OptionRow AddOption(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		base::options::option<bool> &option,
		rpl::producer<> resetClicks,
		rpl::producer<> reloadOptionsRequests,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> registerHighlight) {
	const auto name = ExperimentalOptionName(option);
	const auto description = ExperimentalOptionDescription(option);

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)),
		style::margins(),
		style::al_justify);
	const auto inner = wrap->entity();

	auto &lifetime = inner->lifetime();
	const auto toggles = lifetime.make_state<rpl::event_stream<bool>>();
	std::move(
		resetClicks
	) | rpl::map_to(
		option.defaultValue()
	) | rpl::start_to_stream(*toggles, lifetime);
	std::move(reloadOptionsRequests) | rpl::on_next([=, &option] {
		toggles->fire_copy(option.value());
	}, lifetime);

	const auto button = AddOptionRow(
		inner,
		name,
		description,
		option.relevant()
	)->toggleOn(toggles->events_starting_with(option.value()));

	if (registerHighlight) {
		registerHighlight(u"experimental/"_q + option.id(), button);
	}

	SetupCopyDeepLink(window, button, option.id());

	const auto restarter = (option.relevant() && option.restartRequired())
		? button->lifetime().make_state<base::Timer>()
		: nullptr;
	if (restarter) {
		restarter->setCallback([=] {
			window->show(Ui::MakeConfirmBox({
				.text = tr::lng_settings_need_restart(),
				.confirmed = [] { Core::Restart(); },
				.confirmText = tr::lng_settings_restart_now(),
				.cancelText = tr::lng_settings_restart_later(),
			}));
		});
	}
	button->toggledChanges(
	) | rpl::on_next([=, &option](bool toggled) {
		if (!option.relevant() && toggled != option.defaultValue()) {
			toggles->fire_copy(option.defaultValue());
			window->showToast(
				tr::lng_settings_experimental_irrelevant(tr::now));
			return;
		}
		option.set(toggled);
		if (restarter) {
			restarter->callOnce(st::settingsButtonNoIcon.toggle.duration);
		}
	}, inner->lifetime());

	const auto searchable = name + ' ' + description;
	const auto terms = SearchWords(searchable);
	std::move(
		query
	) | rpl::on_next([=](const QString &text) {
		wrap->toggle(
			MatchesWords(terms, SearchWords(text)),
			anim::type::instant);
	}, wrap->lifetime());

	return { inner, searchable };
}

OptionRow AddFavoriteLinkButton(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> registerHighlight) {
	const auto option = &base::options::lookup<QString>(
		Window::kOptionFolderFavoriteLink);
	const auto name = tr::lng_settings_experimental_favorite_folder(tr::now);
	const auto description
		= tr::lng_settings_experimental_favorite_folder_desc(tr::now);

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)),
		style::margins(),
		style::al_justify);
	const auto inner = wrap->entity();

	auto label = rpl::single(
		rpl::empty
	) | rpl::then(
		option->changes()
	) | rpl::map([option] {
		return option->value();
	});
	const auto button = AddButtonWithLabel(
		inner,
		rpl::single(name),
		std::move(label),
		st::settingsButtonNoIcon);
	button->setClickedCallback([=] {
		window->show(Box(Window::EditFolderFavoriteLinkBox));
	});

	if (registerHighlight) {
		registerHighlight(u"experimental/"_q + option->id(), button);
	}

	SetupCopyDeepLink(window, button, option->id());

	const auto searchable = name + ' ' + description;
	const auto terms = SearchWords(searchable);
	std::move(
		query
	) | rpl::on_next([=](const QString &text) {
		wrap->toggle(
			MatchesWords(terms, SearchWords(text)),
			anim::type::instant);
	}, wrap->lifetime());

	return { inner, searchable };
}

Button *AddExperimentalHeader(
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> query) {
	const auto headerWrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto header = headerWrap->entity();

	Ui::AddSkip(header, st::settingsCheckboxesSkip);

	header->add(
		object_ptr<Ui::FlatLabel>(
			header,
			tr::lng_settings_experimental_about(),
			st::boxLabel),
		st::defaultBoxDividerLabelPadding);

	auto reset = (Button*)nullptr;
	if (base::options::changed()) {
		const auto wrap = header->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				header,
				object_ptr<Ui::VerticalLayout>(header)));
		const auto inner = wrap->entity();
		Ui::AddDivider(inner);
		Ui::AddSkip(inner, st::settingsCheckboxesSkip);
		reset = inner->add(object_ptr<Button>(
			inner,
			tr::lng_settings_experimental_restore(),
			st::settingsButtonNoIcon));
		reset->addClickHandler([=] {
			base::options::reset();
			wrap->hide(anim::type::normal);
		});
		Ui::AddSkip(inner, st::settingsCheckboxesSkip);
	}

	Ui::AddDivider(header);

	rpl::duplicate(
		query
	) | rpl::on_next([=](const QString &text) {
		headerWrap->toggle(text.trimmed().isEmpty(), anim::type::instant);
	}, headerWrap->lifetime());

	return reset;
}

PreviewRow SetupExperimental(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<> reloadOptionsRequests,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> highlight,
		QString previewId = {}) {
	const auto reset = previewId.isEmpty()
		? AddExperimentalHeader(container, rpl::duplicate(query))
		: nullptr;
	enum class ExperimentalGroup {
		Chats,
		Messages,
		Profile,
		Stickers,
		Media,
		Notifications,
		Interface,
		System,
		Other,
	};
	const auto groupTitle = [](ExperimentalGroup group)
	-> rpl::producer<QString> {
		switch (group) {
		case ExperimentalGroup::Chats:
			return tr::lng_settings_experimental_chats();
		case ExperimentalGroup::Messages:
			return tr::lng_settings_experimental_messages();
		case ExperimentalGroup::Profile:
			return tr::lng_settings_experimental_profile();
		case ExperimentalGroup::Stickers:
			return tr::lng_settings_experimental_stickers();
		case ExperimentalGroup::Media:
			return tr::lng_settings_experimental_media();
		case ExperimentalGroup::Notifications:
			return tr::lng_settings_experimental_notifications();
		case ExperimentalGroup::Interface:
			return tr::lng_settings_experimental_interface();
		case ExperimentalGroup::System:
			return tr::lng_settings_experimental_system();
		case ExperimentalGroup::Other:
			return tr::lng_settings_experimental_other();
		}
		Unexpected("Experimental group in Settings.");
	};
	const auto groupTitleText = [](ExperimentalGroup group) -> QString {
		switch (group) {
		case ExperimentalGroup::Chats:
			return tr::lng_settings_experimental_chats(tr::now);
		case ExperimentalGroup::Messages:
			return tr::lng_settings_experimental_messages(tr::now);
		case ExperimentalGroup::Profile:
			return tr::lng_settings_experimental_profile(tr::now);
		case ExperimentalGroup::Stickers:
			return tr::lng_settings_experimental_stickers(tr::now);
		case ExperimentalGroup::Media:
			return tr::lng_settings_experimental_media(tr::now);
		case ExperimentalGroup::Notifications:
			return tr::lng_settings_experimental_notifications(tr::now);
		case ExperimentalGroup::Interface:
			return tr::lng_settings_experimental_interface(tr::now);
		case ExperimentalGroup::System:
			return tr::lng_settings_experimental_system(tr::now);
		case ExperimentalGroup::Other:
			return tr::lng_settings_experimental_other(tr::now);
		}
		Unexpected("Experimental group in Settings.");
	};
	struct Category {
		ExperimentalGroup group;
		std::vector<const char*> options;
	};
	auto categories = std::vector<Category>{
		{
			ExperimentalGroup::Chats,
			{
				Dialogs::kOptionForumHideChatsList,
				Dialogs::kOptionDialogsUnreadOnTop,
				Dialogs::kOptionCtrlClickChatNewWindow,
				Dialogs::Ui::kOptionDialogsMuteIcon,
				kOptionUseNewChatView,
				kOptionAutoScrollInactiveChat,
				kModerateCommonGroups,
			}
		},
		{
			ExperimentalGroup::Messages,
			{
				Ui::kOptionUseSmallMsgBubbleRadius,
				Ui::kOptionUncoloredQuote,
				HistoryView::kOptionUnlimitedMessageWidth,
				HistoryView::Controls::kOptionMacCmdReplyImmediately,
				Ui::kOptionHideAiButton,
				kForceComposeSearchOneColumn,
			}
		},
		{
			ExperimentalGroup::Profile,
			{
				Window::kOptionViewProfileInChatsListContextMenu,
				Info::Profile::kOptionShowPeerIdBelowAbout,
				Info::Profile::kOptionShowChannelJoinedBelowAbout,
				Info::Profile::kOptionProfileMediaTabs,
				Info::Profile::kOptionProfileMediaTabsExpanded,
			}
		},
		{
			ExperimentalGroup::Stickers,
			{
				ChatHelpers::kOptionTabbedPanelShowOnClick,
				ChatHelpers::kOptionUnlimitedRecentStickers,
			}
		},
		{
			ExperimentalGroup::Media,
			{
				Media::Player::kOptionDisableAutoplayNext,
				Window::kOptionExternalMediaViewer,
				FFmpeg::kOptionFFmpegMultiThread,
			}
		},
		{
			ExperimentalGroup::Notifications,
			{
				Window::Notifications::kOptionHideReplyButton,
				Window::Notifications::kOptionCustomNotification,
				Window::Notifications::kOptionGNotification,
				Window::Notifications::kOptionMacModernNotifications,
			}
		},
		{
			ExperimentalGroup::Interface,
			{
				Core::kOptionFractionalScalingEnabled,
				Core::kOptionHighDpiDownscale,
				Ui::GL::kOptionUseQtRhi,
				Ui::GL::kOptionForceANGLE,
				Ui::GL::kOptionEnableVulkanRhi,
				Core::kOptionFreeType,
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) && !defined DESKTOP_APP_DISABLE_PRIVATE_QT_API
				Ui::kOptionKineticScroller,
#endif
				Window::kOptionDisableTouchbar,
				Window::kOptionNewWindowsSizeAsFirst,
			}
		},
		{
			ExperimentalGroup::System,
			{
				MTP::details::kOptionPreferIPv6,
				Core::kOptionSkipUrlSchemeRegister,
				Core::kOptionDeadlockDetector,
				Webview::kOptionWebviewDebugEnabled,
				Webview::kOptionWebviewLegacyEdge,
			}
		},
	};

	auto &other = categories.emplace_back(Category{ ExperimentalGroup::Other }).options;
	if (base::options::lookup<bool>(kOptionFastButtonsMode).value()) {
		other.push_back(kOptionFastButtonsMode);
	}
	other.push_back(Window::kOptionFolderFavoriteLink);

	const auto addOption = [&](
			not_null<Ui::VerticalLayout*> inner,
			const char name[]) {
		if (name == Window::kOptionFolderFavoriteLink) {
			return AddFavoriteLinkButton(
				window,
				inner,
				rpl::duplicate(query),
				highlight);
		}
		return AddOption(
			window,
			inner,
			base::options::lookup<bool>(name),
			(reset
				? (reset->clicks() | rpl::to_empty)
				: rpl::producer<>()),
			rpl::duplicate(reloadOptionsRequests),
			rpl::duplicate(query),
			highlight);
	};
	if (!previewId.isEmpty()) {
		const auto key = previewId.toLatin1();
		for (const auto &category : categories) {
			for (const auto name : category.options) {
				if (key == name) {
					const auto row = addOption(container, name);
					return { row.widget.get(), groupTitleText(category.group) };
				}
			}
		}
		return {};
	}
	const auto addCategory = [&](
			rpl::producer<QString> title,
			auto &&fill) {
		const auto wrap = container->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				container,
				object_ptr<Ui::VerticalLayout>(container)));
		const auto inner = wrap->entity();
		Ui::AddSkip(inner);
		Ui::AddSubsectionTitle(inner, std::move(title));
		auto searchable = std::vector<QString>();
		fill(inner, searchable);
		Ui::AddSkip(inner);
		Ui::AddDivider(inner);

		auto terms = std::vector<QStringList>();
		for (const auto &entry : searchable) {
			terms.push_back(SearchWords(entry));
		}
		rpl::duplicate(
			query
		) | rpl::on_next([=](const QString &text) {
			const auto words = SearchWords(text);
			const auto matches = words.isEmpty()
				|| ranges::any_of(terms, [&](const QStringList &entry) {
					return MatchesWords(entry, words);
				});
			wrap->toggle(matches, anim::type::instant);
		}, wrap->lifetime());
	};

	for (const auto &category : categories) {
		const auto fill = [&](
				not_null<Ui::VerticalLayout*> inner,
				std::vector<QString> &searchable) {
			for (const auto name : category.options) {
				searchable.push_back(addOption(inner, name).searchable);
			}
		};
		addCategory(groupTitle(category.group), fill);
	}
	return {};
}

} // namespace

Experimental::Experimental(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

Experimental::~Experimental() = default;

PreviewRow Experimental::BuildPreview(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller,
		const QString &controlId) {
	const auto prefix = u"experimental/"_q;
	if (!controlId.startsWith(prefix)
		|| controlId.size() == prefix.size()) {
		return {};
	}
	return SetupExperimental(
		&controller->window(),
		container,
		rpl::never<>(),
		rpl::single(QString()),
		nullptr,
		controlId.mid(prefix.size()));
}

rpl::producer<QString> Experimental::title() {
	return tr::lng_settings_experimental();
}

void Experimental::fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) {
	const auto window = &controller()->window();
	addAction(
		tr::lng_settings_experimental_export(tr::now),
		[=] {
			TextUtilities::SetClipboardText(
				{ EncodeOptionsToText(base::options::serialize()) });
			window->showToast({
				.text = { tr::lng_settings_experimental_export_done(tr::now) },
				.iconLottie = u"toast/copy"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		},
		&st::menuIconCopy);
	const auto reload = [=] {
		_reloadOptionsRequests.fire({});
	};
	addAction(
		tr::lng_settings_experimental_import(tr::now),
		[=] {
			const auto result = ImportOptions(
				QGuiApplication::clipboard()->text());
			if (result == ImportResult::Invalid) {
				window->show(Box(ImportOptionsBox, window, reload));
				return;
			} else if (result == ImportResult::Unsupported) {
				window->showToast(
					tr::lng_settings_experimental_import_unsupported(tr::now));
				return;
			}
			reload();
			window->showToast(
				tr::lng_settings_experimental_import_done(tr::now));
		},
		&st::menuIconImportTheme);
}

void Experimental::setInnerFocus() {
	if (_searchField) {
		_searchField->setFocus();
	} else {
		setFocus();
	}
}

void Experimental::showFinished() {
	AbstractSection::showFinished();
	for (const auto &[id, widget] : _highlights) {
		if (widget) {
			controller()->checkHighlightControl(id, widget);
		}
	}
}

base::weak_qptr<Ui::RpWidget> Experimental::createPinnedToTop(
		not_null<QWidget*> parent) {
	auto search = CreateSectionSearchRow(parent, _query.current());
	_searchController = std::move(search.controller);
	const auto row = search.row;
	_searchField = search.field;

	_searchController->queryValue(
	) | rpl::on_next([=](QString text) {
		_query = std::move(text);
	}, row->lifetime());

	return base::make_weak(row);
}

void Experimental::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);

	SetupExperimental(
		&controller()->window(),
		content,
		_reloadOptionsRequests.events(),
		_query.value(),
		[this](const QString &id, not_null<QWidget*> widget) {
			_highlights.push_back({ id, widget.get() });
		});

	Ui::ResizeFitChild(this, content);
}

} // namespace Settings
