#include "core/enhanced_settings.h"
#include "core/chat_options.h"

#include <QtCore/QSaveFile>
#include "core/message_folding.h"

#include "logs_media_navigation.h"
#include "mainwindow.h"
#include "mainwidget.h"
#include "window/window_controller.h"
#include "core/application.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "main/main_domain.h"
#include "main/main_account.h"
#include "storage/storage_account.h"
#include "base/flat_set.h"
#include "base/parse_helper.h"
#include "facades.h"
#include "ui/effects/animation_value.h"
#include "ui/widgets/fields/input_field.h"
#include "lang/lang_cloud_manager.h"
#include "media/streaming/media_streaming_boost.h"
#include "rpl/event_stream.h"
#include "test/test_video_scroll.h"
#include "settings.h"

#include <algorithm>
#include <optional>

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonValue>

namespace EnhancedSettings {
	namespace {

		constexpr auto kWriteJsonTimeout = crl::time(5000);

		rpl::event_stream<> &BlockedUserSpoilerModeEvents() {
			static auto events = rpl::event_stream<>();
			return events;
		}

		rpl::event_stream<bool> &MediaCalendarEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<bool> &MediaLoadDebugLogsEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<bool> &MediaNavigationDiagnosticLogsEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		void NotifyMediaNavigationDiagnosticLogsChanged(bool enabled) {
			if (!enabled) {
				Logs::ResetMediaNavigation();
			}
			MediaNavigationDiagnosticLogsEvents().fire_copy(enabled);
		}

		rpl::event_stream<bool> &DownloadLimitToastsEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<DownloadLimitToastMode> &DownloadLimitToastModeEvents() {
			static auto events = rpl::event_stream<DownloadLimitToastMode>();
			return events;
		}

		rpl::event_stream<MediaViewerDefaultMode> &MediaViewerDefaultCursorModeEvents() {
			static auto events = rpl::event_stream<MediaViewerDefaultMode>();
			return events;
		}

		rpl::event_stream<SearchOptions> &SearchOptionsEvents() {
			static auto events = rpl::event_stream<SearchOptions>();
			return events;
		}

		rpl::event_stream<bool> &SearchIncludePornEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<> &SearchDialogFilterEvents() {
			static auto events = rpl::event_stream<>();
			return events;
		}

		rpl::event_stream<bool> &SearchChineseKeywordsEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		struct SearchDialogFilterCache {
			bool enabled = false;
			QString text;
			base::flat_set<PeerId> ids;
			bool valid = false;
		};

		SearchDialogFilterCache &DialogFilterCache() {
			static auto cache = SearchDialogFilterCache();
			return cache;
		}

		void InvalidateSearchDialogFilterCache() {
			DialogFilterCache().valid = false;
		}

		[[nodiscard]] base::flat_set<PeerId> ParseSearchDialogFilterIds(
				const QString &text) {
			auto normalized = text;
			normalized.replace(QChar(0xFF0C), QChar(','));
			normalized.replace(QChar(';'), QChar(','));
			normalized.replace(QChar('\n'), QChar(','));
			normalized.replace(QChar('\r'), QChar(','));
			auto result = base::flat_set<PeerId>();
			for (const auto &part : normalized.split(
					QChar(','),
					Qt::SkipEmptyParts)) {
				const auto trimmed = part.trimmed();
				auto ok = false;
				const auto chatId = trimmed.toLongLong(&ok);
				if (!ok || !chatId) {
					continue;
				}
				if (const auto peerId = peerFromBotApiChatId(chatId)) {
					result.emplace(peerId);
				}
			}
			return result;
		}

		void EnsureSearchDialogFilterCache() {
			auto &cache = DialogFilterCache();
			if (cache.valid) {
				return;
			}
			const auto enabled = gEnhancedOptions.value(
				u"search_dialog_filter"_q,
				false).toBool();
			const auto text = gEnhancedOptions.value(
				u"search_dialog_filter_ids"_q).toString();

			cache.enabled = enabled;
			cache.text = text;
			cache.ids = (enabled && !text.trimmed().isEmpty())
				? ParseSearchDialogFilterIds(text)
				: base::flat_set<PeerId>();
			cache.valid = true;
		}

		rpl::event_stream<int> &SearchPornConcurrencyEvents() {
			static auto events = rpl::event_stream<int>();
			return events;
		}

		rpl::event_stream<int> &SearchPornRequestIntervalEvents() {
			static auto events = rpl::event_stream<int>();
			return events;
		}

		rpl::event_stream<int> &TrayIdleMemoryMinutesEvents() {
			static auto events = rpl::event_stream<int>();
			return events;
		}

		rpl::event_stream<> &ChannelFeedEvents() {
			static auto events = rpl::event_stream<>();
			return events;
		}

		rpl::event_stream<bool> &RecentChatsButtonEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<bool> &HideMainWindowTitleBarEvents() {
			static auto events = rpl::event_stream<bool>();
			return events;
		}

		rpl::event_stream<int> &RecentChatsLimitEvents() {
			static auto events = rpl::event_stream<int>();
			return events;
		}

		bool ValidRecentChatsLimit(QJsonValue value) {
			return value.isDouble()
				&& value.toInt(-1) >= kRecentChatsLimitMinimum
				&& value.toInt(-1) <= kRecentChatsLimitMaximum;
		}

		rpl::event_stream<int> &HashtagAutocompleteLimitEvents() {
			static auto events = rpl::event_stream<int>();
			return events;
		}

		rpl::event_stream<> &MediaPreviewDownloadLimitsEvents() {
			static auto events = rpl::event_stream<>();
			return events;
		}

		void FillMissingDefaults() {
			const auto ensureBool = [](const QString &key, bool value) {
				if (!gEnhancedOptions.contains(key)) {
					gEnhancedOptions.insert(key, value);
				}
			};
			const auto ensureString = [](const QString &key, const QString &value) {
				if (!gEnhancedOptions.contains(key)) {
					gEnhancedOptions.insert(key, value);
				}
			};
			const auto ensureInt = [](const QString &key, int value) {
				if (!gEnhancedOptions.contains(key)) {
					gEnhancedOptions.insert(key, value);
				}
			};

			ensureBool(u"smooth_scrolling"_q, true);
			ensureBool(qsl("show_message_context_read_info"), true);
			ensureBool(qsl("show_message_context_details"), true);
				ensureBool(qsl("show_message_context_reply"), true);
				ensureBool(qsl("show_message_context_add_task"), true);
				ensureBool(qsl("show_message_context_copy_link"), true);
				ensureBool(qsl("show_message_context_stream_in_mpv"), true);
				gEnhancedOptions.remove(
					qsl("show_message_context_stream_in_mpv_offset_aware"));
				gEnhancedOptions.remove(
					qsl("show_message_context_stream_in_mpv_special"));
				ensureBool(qsl("mpv_streaming_debug_logs"), false);
				ensureBool(qsl("online_playback_debug_logs"), false);
			ensureBool(u"media_load_debug_logs"_q, false);
			ensureBool(u"media_navigation_diagnostic_logs"_q, true);
			ensureBool(u"download_limit_toasts"_q, true);
			ensureInt(u"download_limit_toast_mode"_q, 0);
			ensureInt(u"media_preview_concurrent_requests"_q, 0);
			ensureInt(u"media_preview_requests_per_second"_q, 0);
			ensureInt(u"media_preview_burst_requests"_q, 0);
			ensureBool(u"video_player_prefer_original"_q, true);
			ensureBool(u"video_player_auto_fullscreen"_q, false);
			ensureBool(u"optimize_media_calendar"_q, false);
			ensureBool(u"open_image_files"_q, true);
				ensureBool(qsl("show_message_context_show_messages_from"), true);
			ensureBool(qsl("show_message_context_forward"), true);
			ensureBool(qsl("show_message_context_repeater"), true);
			ensureBool(qsl("show_message_context_send_now"), true);
			ensureBool(qsl("show_message_context_go_to_message"), true);
			ensureBool(qsl("show_message_context_view_replies"), true);
			ensureBool(qsl("show_message_context_edit"), true);
			ensureBool(qsl("show_message_context_factcheck"), true);
			ensureBool(qsl("show_message_context_pin"), true);
			ensureBool(qsl("show_message_context_delete"), true);
			ensureBool(qsl("show_message_context_save_as"), true);
			ensureBool(qsl("show_message_context_report"), true);
			ensureBool(qsl("show_message_context_select"), true);
			ensureBool(qsl("show_message_context_reschedule"), true);
			ensureBool(qsl("show_message_stats"), true);
			ensureBool(qsl("messages_progress_details"), false);
			ensureBool(qsl("keep_selected_messages_across_chats"), false);
			ensureBool(qsl("lift_message_selection_limit"), false);
			ensureBool(qsl("share_box_remember_selection"), true);
			ensureString(qsl("share_box_remembered_peers"), QString());
			ensureInt(qsl("message_emoji_size"), kMessageEmojiSizeDefault);
			ensureInt(qsl("message_sticker_size"), kMessageStickerSizeDefault);
			ensureBool(qsl("search_main_and_archive"), true);
			ensureBool(u"search_include_porn"_q, true);
			ensureBool(u"search_dialog_filter"_q, false);
			ensureBool(u"search_chinese_keywords"_q, true);
			ensureBool(u"search_exact_match"_q, true);
			ensureBool(u"message_folding_enabled"_q, true);
			ensureString(u"message_folding_keywords"_q, QString());
			ensureString(u"message_folding_user_ids"_q, QString());
			ensureString(u"search_dialog_filter_ids"_q, QString());
			ensureInt(u"search_porn_concurrency"_q, kSearchPornConcurrencyDefault);
			ensureInt(
				u"search_porn_request_interval_ms"_q,
				kSearchPornRequestIntervalDefault);
			ensureInt(
				u"tray_idle_memory_minutes"_q,
				kTrayIdleMemoryMinutesDefault);
			ensureInt(
				u"hashtag_autocomplete_limit"_q,
				kHashtagAutocompleteLimitDefault);
			ensureString(qsl("mpv_path"), QString());
			ensureInt(u"net_file_download_boost"_q, 0);
			ensureString(
				qsl("net_download_speed_boost_profiles"),
				Media::Streaming::SerializeBoostProfiles(
					Media::Streaming::DefaultBoostProfiles()));
			gEnhancedOptions.remove(qsl("flood_premium_wait_override_ms"));
			ensureString(qsl("quick_copy_targets"), qsl("-1002615379741,Saved Messages"));
			ensureString(qsl("shortcut_selected_forward"), QString());
			ensureString(qsl("shortcut_selected_forward_no_quote"), QString());
			ensureString(qsl("shortcut_selected_saved"), QString());
			ensureString(qsl("shortcut_selected_quick_copy"), QString());
			ensureString(qsl("shortcut_selected_merge_forward"), QString());
			ensureString(qsl("shortcut_selected_merge_album"), QString());
			ensureBool(u"channel_feed"_q, false);
			ensureBool(u"channel_feed_categories"_q, false);
			ensureBool(u"show_recent_chats_button"_q, true);
			ensureInt(u"recent_chats_limit"_q, kRecentChatsLimitDefault);
			ensureString(qsl("chat_switch_persistent_shortcut"), QString());
			ensureString(qsl("jump_to_dialog_shortcut"), qsl("alt+e"));
			ensureString(qsl("global_search_shortcut"), qsl("ctrl+alt+f"));
			ensureString(u"search_result_next_shortcut"_q, QString());
			ensureString(u"search_result_previous_shortcut"_q, QString());
			ensureString(qsl("custom_chat_shortcuts"), QString());
			ensureBool(qsl("double_click_copy_link"), false);
			ensureString(qsl("no_forwards_badge_color"), qsl("#ecbb71"));
			ensureString(qsl("code_block_bg_color"), qsl("#495a7b"));
			ensureString(qsl("search_message_highlight_bg_color"), qsl("#3482d555"));

			ensureBool(qsl("preview_brightness_enabled"), false);
			if (!gEnhancedOptions.contains(qsl("preview_brightness"))) {
				gEnhancedOptions.insert(qsl("preview_brightness"), 70);
			}

			ensureBool(qsl("media_viewer_wheel_control_enabled"), false);
			ensureInt(u"media_viewer_default_mode"_q, 0);
			ensureBool(qsl("label_channel_user"), true);
			ensureBool(qsl("multiple_chat_windows"), true);
			ensureBool(qsl("hide_main_window_titlebar"), false);
			ensureBool(qsl("translate_to_tc"), false);
			ensureString(qsl("translation_provider"), qsl("google"));
			ensureBool(qsl("translation_keep_protected_format"), true);
		}

		QString DefaultFilePath() {
			return cWorkingDir() + qsl("tdata/enhanced-settings-default.json");
		}

		QString CustomFilePath() {
			return cWorkingDir() + qsl("tdata/enhanced-settings-custom.json");
		}

		bool DefaultFileIsValid() {
			QFile file(DefaultFilePath());
			if (!file.open(QIODevice::ReadOnly)) {
				return false;
			}
			auto error = QJsonParseError{0, QJsonParseError::NoError};
			const auto document = QJsonDocument::fromJson(
					base::parse::stripComments(file.readAll()),
					&error);
			file.close();

			if (error.error != QJsonParseError::NoError || !document.isObject()) {
				return false;
			}
			const auto settings = document.object();

			return true;
		}

		void WriteDefaultCustomFile() {
			const auto path = CustomFilePath();
			auto input = QFile(":/misc/default_enhanced-settings-custom.json");
			auto output = QFile(path);
			if (input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly)) {
				output.write(input.readAll());
			}
		}

		bool ReadOption(QJsonObject obj, QString key, std::function<void(QJsonValue)> callback) {
			const auto it = obj.constFind(key);
			if (it == obj.constEnd()) {
				return false;
			}
			callback(*it);
			return true;
		}

		bool ReadObjectOption(QJsonObject obj, QString key, std::function<void(QJsonObject)> callback) {
			auto readResult = false;
			auto readValueResult = ReadOption(obj, key, [&](QJsonValue v) {
				if (v.isObject()) {
					callback(v.toObject());
					readResult = true;
				}
			});
			return (readValueResult && readResult);
		}

		bool ReadArrayOption(QJsonObject obj, QString key, std::function<void(QJsonArray)> callback) {
			auto readResult = false;
			auto readValueResult = ReadOption(obj, key, [&](QJsonValue v) {
				if (v.isArray()) {
					callback(v.toArray());
					readResult = true;
				}
			});
			return (readValueResult && readResult);
		}

		bool ReadStringOption(QJsonObject obj, QString key, std::function<void(QString)> callback) {
			auto readResult = false;
			auto readValueResult = ReadOption(obj, key, [&](QJsonValue v) {
				if (v.isString()) {
					callback(v.toString());
					readResult = true;
				}
			});
			return (readValueResult && readResult);
		}

		bool ReadIntOption(QJsonObject obj, QString key, std::function<void(int)> callback) {
			auto readResult = false;
			auto readValueResult = ReadOption(obj, key, [&](QJsonValue v) {
				if (v.isDouble()) {
					callback(v.toInt());
					readResult = true;
				}
			});
			return (readValueResult && readResult);
		}

		bool ReadBoolOption(QJsonObject obj, QString key, std::function<void(bool)> callback) {
			auto readResult = false;
			auto readValueResult = ReadOption(obj, key, [&](QJsonValue v) {
				if (v.isBool()) {
					callback(v.toBool());
					readResult = true;
				}
			});
			return (readValueResult && readResult);
		}

		std::unique_ptr<Manager> Data;

	} // namespace

	DownloadLimitToastMode DownloadLimitToastsMode() {
		return (GetEnhancedInt(u"download_limit_toast_mode"_q) == 1)
			? DownloadLimitToastMode::Countdown
			: DownloadLimitToastMode::Fixed;
	}

	rpl::producer<DownloadLimitToastMode> DownloadLimitToastModeChanges() {
		return DownloadLimitToastModeEvents().events();
	}

	void SetDownloadLimitToastsMode(DownloadLimitToastMode mode) {
		mode = (mode == DownloadLimitToastMode::Countdown)
			? mode
			: DownloadLimitToastMode::Fixed;
		if (DownloadLimitToastsMode() == mode) {
			return;
		}
		SetEnhancedValue(u"download_limit_toast_mode"_q, int(mode));
		Write();
		DownloadLimitToastModeEvents().fire_copy(mode);
	}

	MediaViewerDefaultMode MediaViewerDefaultCursorMode() {
		return (GetEnhancedInt(u"media_viewer_default_mode"_q) == 1)
			? MediaViewerDefaultMode::Drag
			: MediaViewerDefaultMode::Default;
	}

	auto MediaViewerDefaultCursorModeChanges()
	-> rpl::producer<MediaViewerDefaultMode> {
		return MediaViewerDefaultCursorModeEvents().events();
	}

	void SetMediaViewerDefaultCursorMode(MediaViewerDefaultMode mode) {
		mode = (mode == MediaViewerDefaultMode::Drag)
			? mode
			: MediaViewerDefaultMode::Default;
		if (MediaViewerDefaultCursorMode() == mode) {
			return;
		}
		SetEnhancedValue(u"media_viewer_default_mode"_q, int(mode));
		Write();
		MediaViewerDefaultCursorModeEvents().fire_copy(mode);
	}

	bool MediaLoadDebugLogsEnabled() {
		return gEnhancedOptions.value(u"media_load_debug_logs"_q, false).toBool();
	}

	rpl::producer<> BlockedUserSpoilerModeChanges() {
		return BlockedUserSpoilerModeEvents().events();
	}

	void NotifyBlockedUserSpoilerModeChanged() {
		BlockedUserSpoilerModeEvents().fire({});
	}

	rpl::producer<bool> MediaLoadDebugLogsChanges() {
		return MediaLoadDebugLogsEvents().events();
	}

	void SetMediaLoadDebugLogsEnabled(bool enabled) {
		if (MediaLoadDebugLogsEnabled() == enabled) {
			return;
		}
		SetEnhancedValue(u"media_load_debug_logs"_q, enabled);
		Write();
		MediaLoadDebugLogsEvents().fire_copy(enabled);
	}

	bool MediaNavigationDiagnosticLogsEnabled() {
		static const auto key = u"media_navigation_diagnostic_logs"_q;
		return gEnhancedOptions.value(key, true).toBool();
	}

	rpl::producer<bool> MediaNavigationDiagnosticLogsChanges() {
		return MediaNavigationDiagnosticLogsEvents().events();
	}

	void SetMediaNavigationDiagnosticLogsEnabled(bool enabled) {
		if (MediaNavigationDiagnosticLogsEnabled() == enabled) {
			return;
		}
		SetEnhancedValue(u"media_navigation_diagnostic_logs"_q, enabled);
		NotifyMediaNavigationDiagnosticLogsChanged(enabled);
		Write();
	}

	bool DownloadLimitToastsEnabled() {
		return gEnhancedOptions.value(u"download_limit_toasts"_q, true).toBool();
	}

	rpl::producer<bool> DownloadLimitToastsChanges() {
		return DownloadLimitToastsEvents().events();
	}

	void SetDownloadLimitToastsEnabled(bool enabled) {
		if (DownloadLimitToastsEnabled() == enabled) {
			return;
		}
		SetEnhancedValue(u"download_limit_toasts"_q, enabled);
		Write();
		DownloadLimitToastsEvents().fire_copy(enabled);
	}

	SearchOptions GetSearchOptions() {
		return {
			.mainAndArchive = GetEnhancedBool("search_main_and_archive"),
			.includePorn = SearchIncludePorn(),
			.chineseKeywords = SearchChineseKeywordsEnabled(),
			.dialogFilter = SearchDialogFilterEnabled(),
			.exactMatch = SearchExactMatchEnabled(),
		};
	}

	rpl::producer<SearchOptions> SearchOptionsChanges() {
		return SearchOptionsEvents().events();
	}

	void SetSearchOptions(SearchOptions options) {
		const auto previous = GetSearchOptions();
		if (previous == options) {
			return;
		}
		SetEnhancedValue(u"search_main_and_archive"_q, options.mainAndArchive);
		SetEnhancedValue(u"search_include_porn"_q, options.includePorn);
		SetEnhancedValue(u"search_chinese_keywords"_q, options.chineseKeywords);
		SetEnhancedValue(u"search_dialog_filter"_q, options.dialogFilter);
		SetEnhancedValue(u"search_exact_match"_q, options.exactMatch);
		InvalidateSearchDialogFilterCache();
		if (!WriteNow()) {
			Write();
		}
		if (previous.includePorn != options.includePorn) {
			SearchIncludePornEvents().fire_copy(options.includePorn);
		}
		if (previous.chineseKeywords != options.chineseKeywords) {
			SearchChineseKeywordsEvents().fire_copy(options.chineseKeywords);
		}
		if (previous.dialogFilter != options.dialogFilter) {
			SearchDialogFilterEvents().fire({});
		}
		SearchOptionsEvents().fire_copy(options);
	}

	bool SearchExactMatchEnabled() {
		return gEnhancedOptions.value(u"search_exact_match"_q, true).toBool();
	}

	bool SearchIncludePorn() {
		return gEnhancedOptions.value(u"search_include_porn"_q, true).toBool();
	}

	bool MultipleChatWindows() {
		return gEnhancedOptions.value(
			qsl("multiple_chat_windows"),
			true).toBool();
	}

	bool HideMainWindowTitleBarEnabled() {
		return gEnhancedOptions.value(
			qsl("hide_main_window_titlebar"),
			false).toBool();
	}

	rpl::producer<bool> HideMainWindowTitleBarChanges() {
		return HideMainWindowTitleBarEvents().events();
	}

	void SetHideMainWindowTitleBarEnabled(bool enabled) {
		if (HideMainWindowTitleBarEnabled() == enabled) {
			return;
		}
		SetEnhancedValue(qsl("hide_main_window_titlebar"), enabled);
		Write();
		HideMainWindowTitleBarEvents().fire_copy(enabled);
	}

	rpl::producer<bool> SearchIncludePornChanges() {
		return SearchIncludePornEvents().events();
	}

	void SetSearchIncludePorn(bool enabled) {
		auto options = GetSearchOptions();
		options.includePorn = enabled;
		SetSearchOptions(options);
	}

	bool SearchChineseKeywordsEnabled() {
		return gEnhancedOptions.value(
			u"search_chinese_keywords"_q,
			true).toBool();
	}

	rpl::producer<bool> SearchChineseKeywordsChanges() {
		return SearchChineseKeywordsEvents().events();
	}

	void SetSearchChineseKeywordsEnabled(bool enabled) {
		auto options = GetSearchOptions();
		options.chineseKeywords = enabled;
		SetSearchOptions(options);
	}

	bool SearchDialogFilterEnabled() {
		return gEnhancedOptions.value(
			u"search_dialog_filter"_q,
			false).toBool();
	}

	QString SearchDialogFilterIds() {
		return gEnhancedOptions.value(
			u"search_dialog_filter_ids"_q).toString();
	}

	rpl::producer<> SearchDialogFilterChanges() {
		return SearchDialogFilterEvents().events();
	}

	bool SearchDialogFilterContains(PeerId peer) {
		if (!peer) {
			return false;
		}
		EnsureSearchDialogFilterCache();
		return DialogFilterCache().ids.contains(peer);
	}

	void SetSearchDialogFilterEnabled(bool enabled) {
		auto options = GetSearchOptions();
		options.dialogFilter = enabled;
		SetSearchOptions(options);
	}

	void SetSearchDialogFilterIds(const QString &value) {
		const auto trimmed = value.trimmed();
		if (SearchDialogFilterIds() == trimmed) {
			return;
		}
		SetEnhancedValue(u"search_dialog_filter_ids"_q, trimmed);
		Write();
		InvalidateSearchDialogFilterCache();
		SearchDialogFilterEvents().fire({});
		SearchOptionsEvents().fire_copy(GetSearchOptions());
	}

	Storage::MediaPreviewLimits MediaPreviewDownloadLimits() {
		return Storage::MediaPreviewLimits{
			GetEnhancedInt(u"media_preview_concurrent_requests"_q),
			GetEnhancedInt(u"media_preview_requests_per_second"_q),
			GetEnhancedInt(u"media_preview_burst_requests"_q),
		}.normalized();
	}

	rpl::producer<> MediaPreviewDownloadLimitsChanges() {
		return MediaPreviewDownloadLimitsEvents().events();
	}

	void SetMediaPreviewDownloadLimits(Storage::MediaPreviewLimits limits) {
		limits = limits.normalized();
		SetEnhancedValue(
			u"media_preview_concurrent_requests"_q,
			limits.concurrent);
		SetEnhancedValue(
			u"media_preview_requests_per_second"_q,
			limits.requestsPerSecond);
		SetEnhancedValue(u"media_preview_burst_requests"_q, limits.burst);
		Write();
		MediaPreviewDownloadLimitsEvents().fire({});
	}

	int SearchPornConcurrency() {
		const auto value = GetEnhancedInt(u"search_porn_concurrency"_q);
		return (value >= kSearchPornConcurrencyMinimum
			&& value <= kSearchPornConcurrencyMaximum)
			? value
			: kSearchPornConcurrencyDefault;
	}

	rpl::producer<int> SearchPornConcurrencyChanges() {
		return SearchPornConcurrencyEvents().events();
	}

	void SetSearchPornConcurrency(int value) {
		value = std::clamp(
			value,
			kSearchPornConcurrencyMinimum,
			kSearchPornConcurrencyMaximum);
		if (SearchPornConcurrency() != value) {
			SetEnhancedValue(u"search_porn_concurrency"_q, value);
			Write();
			SearchPornConcurrencyEvents().fire_copy(value);
		}
	}

	int SearchPornRequestInterval() {
		auto valid = false;
		const auto value = gEnhancedOptions.value(
			u"search_porn_request_interval_ms"_q,
			kSearchPornRequestIntervalDefault).toInt(&valid);
		return (valid && value >= kSearchPornRequestIntervalMinimum
			&& value <= kSearchPornRequestIntervalMaximum)
			? value
			: kSearchPornRequestIntervalDefault;
	}

	rpl::producer<int> SearchPornRequestIntervalChanges() {
		return SearchPornRequestIntervalEvents().events();
	}

	void SetSearchPornRequestInterval(int value) {
		value = std::clamp(
			value,
			kSearchPornRequestIntervalMinimum,
			kSearchPornRequestIntervalMaximum);
		if (SearchPornRequestInterval() != value) {
			SetEnhancedValue(u"search_porn_request_interval_ms"_q, value);
			Write();
			SearchPornRequestIntervalEvents().fire_copy(value);
		}
	}

	int TrayIdleMemoryMinutes() {
		auto valid = false;
		const auto value = gEnhancedOptions.value(
			u"tray_idle_memory_minutes"_q,
			kTrayIdleMemoryMinutesDefault).toInt(&valid);
		return (valid
			&& value >= kTrayIdleMemoryMinutesMinimum
			&& value <= kTrayIdleMemoryMinutesMaximum)
			? value
			: kTrayIdleMemoryMinutesDefault;
	}

	rpl::producer<int> TrayIdleMemoryMinutesChanges() {
		return TrayIdleMemoryMinutesEvents().events();
	}

	void SetTrayIdleMemoryMinutes(int value) {
		value = std::clamp(
			value,
			kTrayIdleMemoryMinutesMinimum,
			kTrayIdleMemoryMinutesMaximum);
		if (TrayIdleMemoryMinutes() != value) {
			SetEnhancedValue(u"tray_idle_memory_minutes"_q, value);
			Write();
			TrayIdleMemoryMinutesEvents().fire_copy(value);
		}
	}

	bool ChannelFeedEnabled() {
		return GetEnhancedBool(u"channel_feed"_q);
	}

	bool ChannelFeedCategoriesEnabled() {
		return ChannelFeedEnabled()
			&& GetEnhancedBool(u"channel_feed_categories"_q);
	}

	rpl::producer<> ChannelFeedChanges() {
		return ChannelFeedEvents().events();
	}

	void SetChannelFeedEnabled(bool enabled) {
		if (ChannelFeedEnabled() != enabled) {
			SetEnhancedValue(u"channel_feed"_q, enabled);
			Write();
			ChannelFeedEvents().fire({});
		}
	}

	void SetChannelFeedCategoriesEnabled(bool enabled) {
		if (ChannelFeedEnabled() && ChannelFeedCategoriesEnabled() != enabled) {
			SetEnhancedValue(u"channel_feed_categories"_q, enabled);
			Write();
			ChannelFeedEvents().fire({});
		}
	}

	rpl::producer<bool> RecentChatsButtonChanges() {
		return RecentChatsButtonEvents().events();
	}

	void SetRecentChatsButtonShown(bool shown) {
		if (GetEnhancedBool("show_recent_chats_button") == shown) {
			return;
		}
		SetEnhancedValue("show_recent_chats_button", shown);
		Write();
		RecentChatsButtonEvents().fire_copy(shown);
	}

	int RecentChatsLimit() {
		const auto value = QJsonValue::fromVariant(gEnhancedOptions.value(
			u"recent_chats_limit"_q));
		return ValidRecentChatsLimit(value)
			? value.toInt()
			: kRecentChatsLimitDefault;
	}

	rpl::producer<int> RecentChatsLimitChanges() {
		return RecentChatsLimitEvents().events();
	}

	void SetRecentChatsLimit(int value) {
		value = std::clamp(
			value,
			kRecentChatsLimitMinimum,
			kRecentChatsLimitMaximum);
		if (RecentChatsLimit() == value) {
			return;
		}
		SetEnhancedValue(u"recent_chats_limit"_q, value);
		if (!WriteNow()) {
			Write();
		}
		RecentChatsLimitEvents().fire_copy(value);
	}

	int HashtagAutocompleteLimit() {
		auto valid = false;
		const auto value = gEnhancedOptions.value(
			u"hashtag_autocomplete_limit"_q,
			kHashtagAutocompleteLimitDefault).toInt(&valid);
		return (valid
			&& value >= kHashtagAutocompleteLimitMinimum
			&& value <= kHashtagAutocompleteLimitMaximum)
			? value
			: kHashtagAutocompleteLimitDefault;
	}

	rpl::producer<int> HashtagAutocompleteLimitChanges() {
		return HashtagAutocompleteLimitEvents().events();
	}

	void SetHashtagAutocompleteLimit(int value) {
		value = std::clamp(
			value,
			kHashtagAutocompleteLimitMinimum,
			kHashtagAutocompleteLimitMaximum);
		if (HashtagAutocompleteLimit() == value) {
			return;
		}
		SetEnhancedValue(u"hashtag_autocomplete_limit"_q, value);
		Write();
		HashtagAutocompleteLimitEvents().fire_copy(value);
		if (Core::App().domain().started()) {
			auto &account = Core::App().domain().active();
			if (account.sessionExists()) {
				account.local().applyRecentWriteHashtagLimit(value);
			}
		}
	}

	int MessageEmojiSize() {
		const auto size = GetEnhancedInt(qsl("message_emoji_size"));
		return (size >= kMessageEmojiSizeMinimum
			&& size <= kMessageEmojiSizeMaximum)
			? size
			: kMessageEmojiSizeDefault;
	}

	int MessageStickerSize() {
		const auto size = GetEnhancedInt(qsl("message_sticker_size"));
		return (size >= kMessageStickerSizeMinimum
			&& size <= kMessageStickerSizeMaximum)
			? size
			: kMessageStickerSizeDefault;
	}

	bool MediaCalendarEnabled() {
		return GetEnhancedBool(u"optimize_media_calendar"_q);
	}

	rpl::producer<bool> MediaCalendarChanges() {
		return MediaCalendarEvents().events();
	}

	void SetMediaCalendarEnabled(bool enabled) {
		if (MediaCalendarEnabled() != enabled) {
			SetEnhancedValue(u"optimize_media_calendar"_q, enabled);
			Write();
			MediaCalendarEvents().fire_copy(enabled);
		}
	}

	bool ImageFilePreviewEnabled() {
		return !gEnhancedOptions.contains(u"open_image_files"_q)
			|| GetEnhancedBool(u"open_image_files"_q);
	}

	void SetImageFilePreviewEnabled(bool enabled) {
		if (ImageFilePreviewEnabled() == enabled) {
			return;
		}
		SetEnhancedValue(u"open_image_files"_q, enabled);
		Write();
		if (Core::App().domain().started()) {
			for (const auto &pair : Core::App().domain().accounts()) {
				if (pair.account->sessionExists()) {
					pair.account->session().data().refreshImageFileViews();
				}
			}
		}
	}

	Manager::Manager() {
		_jsonWriteTimer.setSingleShot(true);
		connect(&_jsonWriteTimer, SIGNAL(timeout()), this, SLOT(writeTimeout()));
	}

		void Manager::fill() {
			if (!DefaultFileIsValid()) {
				writeDefaultFile();
			}
			if (!readCustomFile()) {
				WriteDefaultCustomFile();
			}
			FillMissingDefaults();
			ReloadChatOptions();
			MessageFolding::Reload();
		}

	void Manager::write(bool force) {
		if (force && _jsonWriteTimer.isActive()) {
			_jsonWriteTimer.stop();
			writeTimeout();
		} else if (!force && !_jsonWriteTimer.isActive()) {
			_jsonWriteTimer.start(kWriteJsonTimeout);
		}
	}

	bool Manager::readCustomFile() {
		QFile file(CustomFilePath());
		if (!file.exists()) {
			cSetEnhancedFirstRun(true);
			return false;
		}
		cSetEnhancedFirstRun(false);
		if (!file.open(QIODevice::ReadOnly)) {
			return true;
		}
		auto error = QJsonParseError{0, QJsonParseError::NoError};
		const auto document = QJsonDocument::fromJson(
				base::parse::stripComments(file.readAll()),
				&error);
		file.close();

		if (error.error != QJsonParseError::NoError) {
			return true;
		} else if (!document.isObject()) {
			return true;
		}
		const auto settings = document.object();

		if (settings.isEmpty()) {
			return true;
		}

		loadSettings(settings);
		InvalidateSearchDialogFilterCache();
		if (settings.contains(u"recent_chats_limit"_q)
			&& !ValidRecentChatsLimit(settings.value(u"recent_chats_limit"_q))) {
			SetEnhancedValue(u"recent_chats_limit"_q, kRecentChatsLimitDefault);
		}

		ReadOption(settings, "net_speed_boost", [&](auto v) {
			if (v.isDouble()) {
				int value = v.toInt();
				if (value < 0) {
					SetNetworkBoost(0);
				} else if (value > 3) {
					SetNetworkBoost(3);
				} else {
					SetNetworkBoost(value);
				}
			}
		});

		ReadOption(settings, "net_download_speed_boost", [&](auto v) {
			if (v.isDouble()) {
				int value = v.toInt();
				if (value < 0) {
					SetDownloadBoost(0);
				} else if (value > 6) {
					SetDownloadBoost(6);
				} else {
					SetDownloadBoost(value);
				}
			}
		});

		ReadOption(settings, "bitrate", [&](auto v) {
			if (v.isDouble()) {
				int value = v.toInt();
				if (value < 0) {
					gEnhancedOptions.insert("bitrate", 0);
				} else if (value > 7) {
					gEnhancedOptions.insert("bitrate", 7);
				} else {
					gEnhancedOptions.insert("bitrate", value);
				}
			}
		});

		ReadStringOption(settings, "radio_controller", [&](auto v) {
			if (v.isEmpty()) {
				SetEnhancedValue("radio_controller", "http://localhost:2468");
			}
		});
		ReadStringOption(settings, "custom_chat_shortcuts", [&](auto v) {
			SetEnhancedValue("custom_chat_shortcuts", v);
		});
		ReadBoolOption(settings, "double_click_copy_link", [&](auto v) {
			SetEnhancedValue("double_click_copy_link", v);
		});

		ReadBoolOption(settings, "blocked_user_spoiler_mode", [&](auto v) {
			if (v) {
				readBlocklist();
			}
		});

		return true;
	}

	void Manager::addIdToBlocklist(int64 userId) {
		QFile file(cWorkingDir() + qsl("tdata/blocklist.json"));
		if (file.open(QIODevice::WriteOnly)) {
			auto toArray = [&] {
				QJsonArray array;
				for (auto id : cBlockList()) {
					array.append(id);
				}
				array.append(userId);
				return array;
			};
			auto doc = QJsonDocument(toArray());
			file.write(doc.toJson(QJsonDocument::Compact));
			file.close();
			readBlocklist();
		}
	}

	void Manager::removeIdFromBlocklist(int64 userId) {
		QFile file(cWorkingDir() + qsl("tdata/blocklist.json"));
		if (file.open(QIODevice::WriteOnly)) {
			auto toArray = [&] {
				QJsonArray array;
				for (auto id : cBlockList()) {
					if (id != userId) {
						array.append(id);
					}
				}
				return array;
			};
			auto doc = QJsonDocument(toArray());
			file.write(doc.toJson(QJsonDocument::Compact));
			file.close();
			readBlocklist();
		}
	}

	void Manager::readBlocklist() {
		QFile block(cWorkingDir() + qsl("tdata/blocklist.json"));
		if (block.open(QIODevice::ReadOnly)) {
			auto doc = QJsonDocument::fromJson(block.readAll());
			block.close();
			auto toList = [=] {
				QList<int64> blockList;
				for (const auto id : doc.array()) {
					blockList.append(int64(id.toDouble()));
				}
				return blockList;
			};
			const auto updated = toList();
			if (cBlockList() != updated) {
				cSetBlockList(updated);
				NotifyBlockedUserSpoilerModeChanged();
			}
		}
	}

	void Manager::writeDefaultFile() {
		auto file = QFile(DefaultFilePath());
		if (!file.open(QIODevice::WriteOnly)) {
			return;
		}
		const char *defaultHeader = R"HEADER(
// This is a list of default options for 64Gram Desktop
// Please don't modify it, its content is not used in any way
// You can place your own options in the 'enhanced-settings-custom.json' file
)HEADER";
		file.write(defaultHeader);

		auto settings = QJsonObject();
		settings.insert(qsl("net_speed_boost"), 0);
		settings.insert(qsl("net_download_speed_boost"), 0);
		settings.insert(u"net_file_download_boost"_q, 0);
		settings.insert(
			qsl("net_download_speed_boost_profiles"),
			Media::Streaming::SerializeBoostProfiles(
				Media::Streaming::DefaultBoostProfiles()));
		settings.insert(qsl("show_messages_id"), false);
		settings.insert(qsl("show_repeater_option"), false);
		settings.insert(qsl("show_emoji_button_as_text"), false);
		settings.insert(qsl("always_delete_for"), 0);
		settings.insert(qsl("show_phone_number"), true);
		settings.insert(qsl("repeater_reply_to_orig_msg"), false);
		settings.insert(qsl("disable_cloud_draft_sync"), false);
		settings.insert(qsl("hide_classic_fwd"), false);
		settings.insert(qsl("show_scheduled_button"), false);
		settings.insert(qsl("stereo_mode"), false);
		settings.insert(qsl("radio_controller"), "http://localhost:2468");
		settings.insert(qsl("auto_unmute"), false);
		settings.insert(qsl("bitrate"), 0);
		settings.insert(qsl("hide_all_chats"), false);
		settings.insert(qsl("replace_edit_button"), false);
		settings.insert(qsl("hd_video"), false);
		settings.insert(qsl("skip_to_next"), false);
		settings.insert(qsl("disable_link_warning"), false);
		settings.insert(qsl("blocked_user_spoiler_mode"), false);
		settings.insert(qsl("disable_premium_animation"), false);
		settings.insert(u"smooth_scrolling"_q, true);
		settings.insert(qsl("disable_global_search"), false);
		settings.insert(qsl("search_main_and_archive"), true);
		settings.insert(u"search_include_porn"_q, true);
		settings.insert(u"search_dialog_filter"_q, false);
		settings.insert(u"search_chinese_keywords"_q, true);
		settings.insert(u"search_exact_match"_q, true);
		settings.insert(u"message_folding_enabled"_q, true);
		settings.insert(u"message_folding_keywords"_q, QString());
		settings.insert(u"message_folding_user_ids"_q, QString());
		settings.insert(u"search_dialog_filter_ids"_q, QString());
		settings.insert(u"search_porn_concurrency"_q, kSearchPornConcurrencyDefault);
		settings.insert(
			u"search_porn_request_interval_ms"_q,
			kSearchPornRequestIntervalDefault);
		settings.insert(
			u"tray_idle_memory_minutes"_q,
			kTrayIdleMemoryMinutesDefault);
		settings.insert(
			u"hashtag_autocomplete_limit"_q,
			kHashtagAutocompleteLimitDefault);
		settings.insert(qsl("show_group_sender_avatar"), false);
		settings.insert(qsl("show_seconds"), false);
		settings.insert(qsl("show_message_context_read_info"), true);
		settings.insert(qsl("show_message_context_details"), true);
			settings.insert(qsl("show_message_context_reply"), true);
			settings.insert(qsl("show_message_context_add_task"), true);
			settings.insert(qsl("show_message_context_copy_link"), true);
			settings.insert(qsl("show_message_context_stream_in_mpv"), true);
			settings.insert(qsl("mpv_streaming_debug_logs"), false);
			settings.insert(qsl("online_playback_debug_logs"), false);
		settings.insert(u"media_load_debug_logs"_q, false);
		settings.insert(u"media_navigation_diagnostic_logs"_q, true);
		settings.insert(u"download_limit_toasts"_q, true);
		settings.insert(u"download_limit_toast_mode"_q, 0);
		settings.insert(u"media_preview_concurrent_requests"_q, 0);
		settings.insert(u"media_preview_requests_per_second"_q, 0);
		settings.insert(u"media_preview_burst_requests"_q, 0);
		settings.insert(u"video_player_prefer_original"_q, true);
		settings.insert(u"video_player_auto_fullscreen"_q, false);
		settings.insert(u"optimize_media_calendar"_q, false);
		settings.insert(u"open_image_files"_q, true);
			settings.insert(qsl("show_message_context_show_messages_from"), true);
		settings.insert(qsl("show_message_context_forward"), true);
		settings.insert(qsl("show_message_context_repeater"), true);
		settings.insert(qsl("show_message_context_send_now"), true);
		settings.insert(qsl("show_message_context_go_to_message"), true);
		settings.insert(qsl("show_message_context_view_replies"), true);
		settings.insert(qsl("show_message_context_edit"), true);
		settings.insert(qsl("show_message_context_factcheck"), true);
		settings.insert(qsl("show_message_context_pin"), true);
		settings.insert(qsl("show_message_context_delete"), true);
		settings.insert(qsl("show_message_context_save_as"), true);
		settings.insert(qsl("show_message_context_report"), true);
		settings.insert(qsl("show_message_context_select"), true);
		settings.insert(qsl("show_message_context_reschedule"), true);
		settings.insert(qsl("keep_selected_messages_across_chats"), false);
		settings.insert(qsl("lift_message_selection_limit"), false);
		settings.insert(qsl("share_box_remember_selection"), true);
		settings.insert(qsl("share_box_remembered_peers"), "");
		settings.insert(qsl("message_emoji_size"), kMessageEmojiSizeDefault);
		settings.insert(qsl("message_sticker_size"), kMessageStickerSizeDefault);
		settings.insert(qsl("show_json"), false);
		settings.insert(qsl("show_enhanced_json"), false);
		settings.insert(qsl("show_message_stats"), true);
		settings.insert(qsl("messages_progress_details"), false);
		settings.insert(qsl("hide_counter"), false);
		settings.insert(qsl("translate_to_tc"), false);
		settings.insert(qsl("translation_provider"), qsl("google"));
		settings.insert(qsl("translation_keep_protected_format"), true);
		settings.insert(qsl("hide_stories"), false);
		settings.insert(qsl("screenshot_mode"), false);
		settings.insert(qsl("mpv_path"), "");
		settings.insert(qsl("quick_copy_targets"), "-1002615379741,Saved Messages");
		settings.insert(qsl("shortcut_selected_forward"), "");
		settings.insert(qsl("shortcut_selected_forward_no_quote"), "");
		settings.insert(qsl("shortcut_selected_saved"), "");
		settings.insert(qsl("shortcut_selected_quick_copy"), "");
		settings.insert(qsl("shortcut_selected_merge_forward"), "");
		settings.insert(qsl("shortcut_selected_merge_album"), "");
		ExportChatOptions(settings, true);
		settings.insert(u"channel_feed"_q, false);
		settings.insert(u"channel_feed_categories"_q, false);
		settings.insert(u"show_recent_chats_button"_q, true);
		settings.insert(u"recent_chats_limit"_q, kRecentChatsLimitDefault);
		settings.insert(qsl("chat_switch_persistent_shortcut"), "");
		settings.insert(qsl("jump_to_dialog_shortcut"), "alt+e");
		settings.insert(qsl("global_search_shortcut"), "ctrl+alt+f");
		settings.insert(u"search_result_next_shortcut"_q, "");
		settings.insert(u"search_result_previous_shortcut"_q, "");
		settings.insert(qsl("custom_chat_shortcuts"), "");
		settings.insert(qsl("double_click_copy_link"), false);
		settings.insert(qsl("no_forwards_badge_color"), "#ecbb71");
		settings.insert(qsl("code_block_bg_color"), "#495a7b");
		settings.insert(qsl("search_message_highlight_bg_color"), "#3482d555");
		settings.insert(qsl("update_url"), "");
		settings.insert(qsl("preview_brightness_enabled"), false);
		settings.insert(qsl("preview_brightness"), 70);
		settings.insert(qsl("media_viewer_wheel_control_enabled"), false);
		settings.insert(u"media_viewer_default_mode"_q, 0);
		settings.insert(qsl("label_channel_user"), true);
		settings.insert(qsl("multiple_chat_windows"), true);
		settings.insert(qsl("hide_main_window_titlebar"), false);

		auto document = QJsonDocument();
		document.setObject(settings);
		file.write(document.toJson(QJsonDocument::Indented));

		loadSettings(settings);
		InvalidateSearchDialogFilterCache();
	}

	namespace {

	const char *CustomFileHeader() {
		return R"HEADER(
// This file was automatically generated from current settings
// It's better to edit it with app closed, so there will be no rewrites
// You should restart app to see changes
)HEADER";
	}

	QJsonObject CurrentSettingsObject() {
		auto settings = QJsonObject();
		ExportChatOptions(settings, false);
		const auto previewLimits = MediaPreviewDownloadLimits();
		settings.insert(
			u"media_preview_concurrent_requests"_q,
			previewLimits.concurrent);
		settings.insert(
			u"media_preview_requests_per_second"_q,
			previewLimits.requestsPerSecond);
		settings.insert(u"media_preview_burst_requests"_q, previewLimits.burst);
		settings.insert(qsl("net_speed_boost"), GetEnhancedInt("net_speed_boost"));
		settings.insert(qsl("net_download_speed_boost"), GetEnhancedInt("net_download_speed_boost"));
		settings.insert(
			u"net_file_download_boost"_q,
			int(Media::Streaming::FileDownloadSetting()));
		settings.insert(
			qsl("net_download_speed_boost_profiles"),
			Media::Streaming::SerializeBoostProfiles(
				Media::Streaming::LoadBoostProfiles()));
		settings.insert(qsl("show_messages_id"), GetEnhancedBool("show_messages_id"));
		settings.insert(qsl("filter_zalgo"), GetEnhancedBool("filter_zalgo"));
		settings.insert(qsl("poll_results_before_voting"), GetEnhancedBool("poll_results_before_voting"));
		settings.insert(qsl("estimate_registration_date"), GetEnhancedBool("estimate_registration_date"));
		settings.insert(qsl("show_repeater_option"), GetEnhancedBool("show_repeater_option"));
		settings.insert(qsl("show_emoji_button_as_text"), GetEnhancedBool("show_emoji_button_as_text"));
		settings.insert(qsl("always_delete_for"), GetEnhancedInt("always_delete_for"));
		settings.insert(qsl("show_phone_number"), GetEnhancedBool("show_phone_number"));
		settings.insert(qsl("repeater_reply_to_orig_msg"), GetEnhancedBool("repeater_reply_to_orig_msg"));
		settings.insert(qsl("disable_cloud_draft_sync"), GetEnhancedBool("disable_cloud_draft_sync"));
		settings.insert(qsl("hide_classic_fwd"), GetEnhancedBool("hide_classic_fwd"));
		settings.insert(qsl("show_scheduled_button"), GetEnhancedBool("show_scheduled_button"));
		settings.insert(qsl("stereo_mode"), GetEnhancedBool("stereo_mode"));
		settings.insert(qsl("radio_controller"), GetEnhancedString("radio_controller"));
		settings.insert(qsl("auto_unmute"), GetEnhancedBool("auto_unmute"));
		settings.insert(qsl("bitrate"), GetEnhancedInt("bitrate"));
		settings.insert(qsl("hide_all_chats"), GetEnhancedBool("hide_all_chats"));
		settings.insert(qsl("replace_edit_button"), GetEnhancedBool("replace_edit_button"));
		settings.insert(qsl("hd_video"), GetEnhancedBool("hd_video"));
		settings.insert(qsl("skip_to_next"), GetEnhancedBool("skip_to_next"));
		settings.insert(qsl("disable_link_warning"), GetEnhancedBool("disable_link_warning"));
		settings.insert(qsl("blocked_user_spoiler_mode"), GetEnhancedBool("blocked_user_spoiler_mode"));
		settings.insert(qsl("disable_premium_animation"), GetEnhancedBool("disable_premium_animation"));
		settings.insert(
			u"smooth_scrolling"_q,
			GetEnhancedBool(u"smooth_scrolling"_q));
		settings.insert(qsl("disable_global_search"), GetEnhancedBool("disable_global_search"));
		settings.insert(qsl("search_main_and_archive"), GetEnhancedBool("search_main_and_archive"));
		settings.insert(u"search_include_porn"_q, SearchIncludePorn());
		settings.insert(u"search_dialog_filter"_q, SearchDialogFilterEnabled());
		settings.insert(u"search_exact_match"_q, SearchExactMatchEnabled());
		settings.insert(
			u"search_chinese_keywords"_q,
			SearchChineseKeywordsEnabled());
		settings.insert(
			u"message_folding_enabled"_q,
			gEnhancedOptions.value(u"message_folding_enabled"_q, true).toBool());
		settings.insert(
			u"message_folding_keywords"_q,
			GetEnhancedString(u"message_folding_keywords"_q));
		settings.insert(
			u"message_folding_user_ids"_q,
			GetEnhancedString(u"message_folding_user_ids"_q));
		settings.insert(
			u"search_dialog_filter_ids"_q,
			SearchDialogFilterIds());
		settings.insert(u"search_porn_concurrency"_q, SearchPornConcurrency());
		settings.insert(
			u"search_porn_request_interval_ms"_q,
			SearchPornRequestInterval());
		settings.insert(
			u"tray_idle_memory_minutes"_q,
			TrayIdleMemoryMinutes());
		settings.insert(
			u"hashtag_autocomplete_limit"_q,
			HashtagAutocompleteLimit());
		settings.insert(qsl("show_group_sender_avatar"), GetEnhancedBool("show_group_sender_avatar"));
		settings.insert(qsl("show_seconds"), GetEnhancedBool("show_seconds"));
		settings.insert(qsl("show_message_context_read_info"), GetEnhancedBool("show_message_context_read_info"));
		settings.insert(qsl("show_message_context_details"), GetEnhancedBool("show_message_context_details"));
			settings.insert(qsl("show_message_context_reply"), GetEnhancedBool("show_message_context_reply"));
			settings.insert(qsl("show_message_context_add_task"), GetEnhancedBool("show_message_context_add_task"));
			settings.insert(qsl("show_message_context_copy_link"), GetEnhancedBool("show_message_context_copy_link"));
			settings.insert(qsl("show_message_context_stream_in_mpv"), GetEnhancedBool("show_message_context_stream_in_mpv"));
			settings.insert(qsl("mpv_streaming_debug_logs"), GetEnhancedBool("mpv_streaming_debug_logs"));
			settings.insert(qsl("online_playback_debug_logs"), GetEnhancedBool("online_playback_debug_logs"));
		settings.insert(
			u"media_load_debug_logs"_q,
			MediaLoadDebugLogsEnabled());
		settings.insert(
			u"media_navigation_diagnostic_logs"_q,
			MediaNavigationDiagnosticLogsEnabled());
		settings.insert(
			u"download_limit_toasts"_q,
			DownloadLimitToastsEnabled());
		settings.insert(
			u"download_limit_toast_mode"_q,
			int(DownloadLimitToastsMode()));
		settings.insert(
			u"video_player_prefer_original"_q,
			GetEnhancedBool(u"video_player_prefer_original"_q));
		settings.insert(
			u"video_player_auto_fullscreen"_q,
			GetEnhancedBool(u"video_player_auto_fullscreen"_q));
		settings.insert(u"optimize_media_calendar"_q, MediaCalendarEnabled());
		settings.insert(u"open_image_files"_q, ImageFilePreviewEnabled());
			settings.insert(qsl("show_message_context_show_messages_from"), GetEnhancedBool("show_message_context_show_messages_from"));
		settings.insert(qsl("show_message_context_forward"), GetEnhancedBool("show_message_context_forward"));
		settings.insert(qsl("show_message_context_repeater"), GetEnhancedBool("show_message_context_repeater"));
		settings.insert(qsl("show_message_context_send_now"), GetEnhancedBool("show_message_context_send_now"));
		settings.insert(qsl("show_message_context_go_to_message"), GetEnhancedBool("show_message_context_go_to_message"));
		settings.insert(qsl("show_message_context_view_replies"), GetEnhancedBool("show_message_context_view_replies"));
		settings.insert(qsl("show_message_context_edit"), GetEnhancedBool("show_message_context_edit"));
		settings.insert(qsl("show_message_context_factcheck"), GetEnhancedBool("show_message_context_factcheck"));
		settings.insert(qsl("show_message_context_pin"), GetEnhancedBool("show_message_context_pin"));
		settings.insert(qsl("show_message_context_delete"), GetEnhancedBool("show_message_context_delete"));
		settings.insert(qsl("show_message_context_save_as"), GetEnhancedBool("show_message_context_save_as"));
		settings.insert(qsl("show_message_context_report"), GetEnhancedBool("show_message_context_report"));
		settings.insert(qsl("show_message_context_select"), GetEnhancedBool("show_message_context_select"));
		settings.insert(qsl("show_message_context_reschedule"), GetEnhancedBool("show_message_context_reschedule"));
		settings.insert(qsl("keep_selected_messages_across_chats"), GetEnhancedBool("keep_selected_messages_across_chats"));
		settings.insert(qsl("lift_message_selection_limit"), GetEnhancedBool("lift_message_selection_limit"));
		settings.insert(
			qsl("share_box_remember_selection"),
			GetEnhancedBool("share_box_remember_selection")
				|| !gEnhancedOptions.contains("share_box_remember_selection"));
		settings.insert(
			qsl("share_box_remembered_peers"),
			GetEnhancedString("share_box_remembered_peers"));
		settings.insert(qsl("message_emoji_size"), MessageEmojiSize());
		settings.insert(qsl("message_sticker_size"), MessageStickerSize());
		settings.insert(qsl("show_json"), GetEnhancedBool("show_json"));
		settings.insert(
			qsl("show_enhanced_json"),
			GetEnhancedBool("show_enhanced_json"));
		settings.insert(
			qsl("show_message_stats"),
			GetEnhancedBool("show_message_stats")
				|| !gEnhancedOptions.contains(qsl("show_message_stats")));
		settings.insert(
			qsl("messages_progress_details"),
			GetEnhancedBool(qsl("messages_progress_details")));
		settings.insert(qsl("hide_counter"), GetEnhancedBool("hide_counter"));
		settings.insert(qsl("translate_to_tc"), GetEnhancedBool("translate_to_tc"));
		settings.insert(
			qsl("translation_provider"),
			GetEnhancedString("translation_provider").isEmpty()
				? qsl("google")
				: GetEnhancedString("translation_provider"));
		settings.insert(
			qsl("translation_keep_protected_format"),
			!gEnhancedOptions.contains(qsl("translation_keep_protected_format"))
				|| GetEnhancedBool("translation_keep_protected_format"));
		settings.insert(qsl("hide_stories"), GetEnhancedBool("hide_stories"));
		settings.insert(qsl("screenshot_mode"), GetEnhancedBool("screenshot_mode"));
		settings.insert(qsl("mpv_path"), GetEnhancedString("mpv_path"));
		settings.insert(
			qsl("quick_copy_targets"),
			GetEnhancedString("quick_copy_targets"));
		settings.insert(
			qsl("shortcut_selected_forward"),
			GetEnhancedString("shortcut_selected_forward"));
		settings.insert(
			qsl("shortcut_selected_forward_no_quote"),
			GetEnhancedString("shortcut_selected_forward_no_quote"));
		settings.insert(
			qsl("shortcut_selected_saved"),
			GetEnhancedString("shortcut_selected_saved"));
		settings.insert(
			qsl("shortcut_selected_quick_copy"),
			GetEnhancedString("shortcut_selected_quick_copy"));
		settings.insert(
			qsl("shortcut_selected_merge_forward"),
			GetEnhancedString("shortcut_selected_merge_forward"));
		settings.insert(
			qsl("shortcut_selected_merge_album"),
			GetEnhancedString("shortcut_selected_merge_album"));
		settings.insert(u"recent_chats_limit"_q, RecentChatsLimit());
		settings.insert(
			u"channel_feed"_q,
			GetEnhancedBool("channel_feed"));
		settings.insert(
			u"channel_feed_categories"_q,
			GetEnhancedBool("channel_feed_categories"));
		settings.insert(
			u"show_recent_chats_button"_q,
			GetEnhancedBool("show_recent_chats_button"));
		settings.insert(
			qsl("chat_switch_persistent_shortcut"),
			GetEnhancedString("chat_switch_persistent_shortcut"));
		settings.insert(
			qsl("jump_to_dialog_shortcut"),
			GetEnhancedString("jump_to_dialog_shortcut"));
		settings.insert(
			qsl("global_search_shortcut"),
			GetEnhancedString("global_search_shortcut"));
		settings.insert(
			u"search_result_next_shortcut"_q,
			GetEnhancedString(u"search_result_next_shortcut"_q));
		settings.insert(
			u"search_result_previous_shortcut"_q,
			GetEnhancedString(u"search_result_previous_shortcut"_q));
		settings.insert(
			qsl("custom_chat_shortcuts"),
			GetEnhancedString("custom_chat_shortcuts"));
		settings.insert(
			qsl("double_click_copy_link"),
			GetEnhancedBool("double_click_copy_link"));
		settings.insert(
			qsl("no_forwards_badge_color"),
			GetEnhancedString("no_forwards_badge_color"));
		settings.insert(
			qsl("code_block_bg_color"),
			GetEnhancedString("code_block_bg_color"));
		settings.insert(
			qsl("search_message_highlight_bg_color"),
			GetEnhancedString("search_message_highlight_bg_color"));
		settings.insert(qsl("update_url"), GetEnhancedString("update_url"));
		settings.insert(
			qsl("preview_brightness_enabled"),
			GetEnhancedBool("preview_brightness_enabled"));
		settings.insert(
			qsl("preview_brightness"),
			GetEnhancedInt("preview_brightness"));
		settings.insert(
			qsl("media_viewer_wheel_control_enabled"),
			GetEnhancedBool("media_viewer_wheel_control_enabled"));
		settings.insert(
			u"media_viewer_default_mode"_q,
			int(MediaViewerDefaultCursorMode()));
		settings.insert(
			qsl("label_channel_user"),
			GetEnhancedBool("label_channel_user"));
		settings.insert(
			qsl("multiple_chat_windows"),
			MultipleChatWindows());
		settings.insert(
			qsl("hide_main_window_titlebar"),
			HideMainWindowTitleBarEnabled());
		return settings;
	}

	QByteArray CurrentSettingsDocument() {
		auto document = QJsonDocument();
		document.setObject(CurrentSettingsObject());
		return QByteArray(CustomFileHeader())
			+ document.toJson(QJsonDocument::Indented);
	}

	[[nodiscard]] std::optional<QJsonObject> ParsedImport(
			const QByteArray &content) {
		auto bytes = content;
		if (bytes.startsWith(QByteArrayLiteral("\xEF\xBB\xBF"))) {
			bytes.remove(0, 3);
		}
		auto error = QJsonParseError{0, QJsonParseError::NoError};
		const auto document = QJsonDocument::fromJson(
			base::parse::stripComments(bytes),
			&error);
		if (error.error != QJsonParseError::NoError || !document.isObject()) {
			return std::nullopt;
		}
		const auto incoming = document.object();
		if (incoming.isEmpty()) {
			return std::nullopt;
		}
		if (incoming.contains(u"recent_chats_limit"_q)
			&& !ValidRecentChatsLimit(incoming.value(u"recent_chats_limit"_q))) {
			return std::nullopt;
		}
		const auto foldingIds = incoming.value(u"message_folding_user_ids"_q);
		const auto foldingWords = incoming.value(u"message_folding_keywords"_q);
		if ((foldingIds.isString()
				&& !MessageFolding::ValidUserIds(foldingIds.toString()))
			|| (foldingWords.isString()
				&& foldingWords.toString().size() > MessageFolding::kMaxRuleLength)) {
			return std::nullopt;
		}
		const auto known = CurrentSettingsObject();
		auto applicable = 0;
		for (const auto &key : incoming.keys()) {
			if (!known.contains(key)) {
				continue;
			}
			const auto value = incoming.value(key);
			const auto expected = known.value(key);
			if ((expected.isBool() && value.isBool())
				|| (expected.isDouble() && value.isDouble())
				|| (expected.isString() && value.isString())) {
				++applicable;
			}
		}
		if (!applicable) {
			return std::nullopt;
		}
		return incoming;
	}

	bool ApplyImportedObject(const QJsonObject &incoming) {
		const auto known = CurrentSettingsObject();
		auto applied = 0;
		for (const auto &key : incoming.keys()) {
			if (!known.contains(key)) {
				continue;
			}
			const auto value = incoming.value(key);
			const auto expected = known.value(key);
			if (expected.isBool() && value.isBool()) {
				SetEnhancedValue(key, value.toBool());
				++applied;
			} else if (expected.isDouble() && value.isDouble()) {
				SetEnhancedValue(key, value.toInt());
				++applied;
			} else if (expected.isString() && value.isString()) {
				SetEnhancedValue(key, value.toString());
				++applied;
			}
		}
		if (!applied) {
			return false;
		}
		SetNetworkBoost(GetEnhancedInt(u"net_speed_boost"_q));
		SetDownloadBoost(GetEnhancedInt(u"net_download_speed_boost"_q));
		SetEnhancedValue(
			u"bitrate"_q,
			std::clamp(GetEnhancedInt(u"bitrate"_q), 0, 7));
		if (GetEnhancedString(u"radio_controller"_q).isEmpty()) {
			SetEnhancedValue(
				u"radio_controller"_q,
				u"http://localhost:2468"_q);
		}
		InvalidateSearchDialogFilterCache();
		return true;
	}

	} // namespace

	bool Manager::writeCurrentSettings() {
		auto file = QSaveFile(CustomFilePath());
		if (!file.open(QIODevice::WriteOnly)) {
			return false;
		}
		if (_jsonWriteTimer.isActive()) {
			writing();
		}
		const auto bytes = CurrentSettingsDocument();
		return file.write(bytes) == qint64(bytes.size()) && file.commit();
	}

	bool Manager::writeNow() {
		_jsonWriteTimer.stop();
		return writeCurrentSettings();
	}

	void Manager::writeTimeout() {
		writeCurrentSettings();
	}

	void Manager::writing() {
		_jsonWriteTimer.stop();
	}

	void Start() {
		if (Data) return;

		Data = std::make_unique<Manager>();
		Data->fill();
		anim::SetSmoothScrolling(GetEnhancedBool(u"smooth_scrolling"_q));
		Test::VideoScrollSettings();
		Media::Streaming::LogOnlinePlaybackProfile();
	}

	void Write() {
		if (!Data) return;

		Test::VideoScrollSettings();
		Data->write();
	}

	void Finish() {
		if (!Data) return;

		Data->write(true);
	}

	QByteArray ExportDocument() {
		return CurrentSettingsDocument();
	}

	bool CanImportDocument(const QByteArray &content) {
		return ParsedImport(content).has_value();
	}

	bool ImportDocument(const QByteArray &content) {
		const auto parsed = ParsedImport(content);
		if (!parsed) {
			return false;
		}
		const auto backup = gEnhancedOptions;
		const auto searchBefore = GetSearchOptions();
		const auto calendarBefore = MediaCalendarEnabled();
		const auto mediaLogsBefore = MediaLoadDebugLogsEnabled();
		const auto navigationLogsBefore = MediaNavigationDiagnosticLogsEnabled();
		const auto recentChatsLimitBefore = RecentChatsLimit();
		const auto hideMainWindowTitleBarBefore
			= HideMainWindowTitleBarEnabled();
		const auto requests = cNetRequestsCount();
		const auto uploadSessions = cNetUploadSessionsCount();
		const auto uploadInterval = cNetUploadRequestInterval();
		if (!ApplyImportedObject(*parsed)) {
			return false;
		}
		if (!WriteNow()) {
			gEnhancedOptions = backup;
			cSetNetRequestsCount(requests);
			cSetNetUploadSessionsCount(uploadSessions);
			cSetNetUploadRequestInterval(uploadInterval);
			InvalidateSearchDialogFilterCache();
			Write();
			return false;
		}
		anim::SetSmoothScrolling(GetEnhancedBool(u"smooth_scrolling"_q));
		if (recentChatsLimitBefore != RecentChatsLimit()) {
			RecentChatsLimitEvents().fire_copy(RecentChatsLimit());
		}
		if (calendarBefore != MediaCalendarEnabled()) {
			MediaCalendarEvents().fire_copy(MediaCalendarEnabled());
		}
		if (mediaLogsBefore != MediaLoadDebugLogsEnabled()) {
			MediaLoadDebugLogsEvents().fire_copy(MediaLoadDebugLogsEnabled());
		}
		const auto navigationLogs = MediaNavigationDiagnosticLogsEnabled();
		if (navigationLogsBefore != navigationLogs) {
			NotifyMediaNavigationDiagnosticLogsChanged(navigationLogs);
		}
		ReloadChatOptions();
		MessageFolding::Reload();
		ChannelFeedEvents().fire({});
		RecentChatsButtonEvents().fire_copy(
			GetEnhancedBool("show_recent_chats_button"));
		if (hideMainWindowTitleBarBefore != HideMainWindowTitleBarEnabled()) {
			HideMainWindowTitleBarEvents().fire_copy(
				HideMainWindowTitleBarEnabled());
		}
		MediaPreviewDownloadLimitsEvents().fire({});
		if (searchBefore.includePorn != SearchIncludePorn()) {
			SearchIncludePornEvents().fire_copy(SearchIncludePorn());
		}
		SearchDialogFilterEvents().fire({});
		if (searchBefore.chineseKeywords != SearchChineseKeywordsEnabled()) {
			SearchChineseKeywordsEvents().fire_copy(
				SearchChineseKeywordsEnabled());
		}
		SearchOptionsEvents().fire_copy(GetSearchOptions());
		return true;
	}

	bool WriteNow() {
		if (!Data) {
			return false;
		}
		return Data->writeNow();
	}

} // namespace EnhancedSettings
