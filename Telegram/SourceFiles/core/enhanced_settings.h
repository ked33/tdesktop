/*
This file is part of 64Gram Desktop,
the unofficial app based on Telegram Desktop.
For license and copyright information please follow this link:
https://github.com/TDesktop-x64/tdesktop/blob/dev/LEGAL
*/
#pragma once

#include "data/data_peer_id.h"
#include "rpl/producer.h"
#include "storage/media_preview_limits.h"

#include <QtCore/QByteArray>
#include <QtCore/QTimer>

namespace EnhancedSettings {

	inline constexpr auto kMessageEmojiSizeMinimum = 50;
	inline constexpr auto kMessageEmojiSizeDefault = 112;
	inline constexpr auto kMessageEmojiSizeMaximum = 112;
	inline constexpr auto kMessageStickerSizeMinimum = 50;
	inline constexpr auto kMessageStickerSizeDefault = 256;
	inline constexpr auto kMessageStickerSizeMaximum = 256;
	inline constexpr auto kSearchPornConcurrencyMinimum = 1;
	inline constexpr auto kSearchPornConcurrencyDefault = 3;
	inline constexpr auto kSearchPornConcurrencyMaximum = 32;
	inline constexpr auto kSearchPornRequestIntervalMinimum = 0;
	inline constexpr auto kSearchPornRequestIntervalDefault = 500;
	inline constexpr auto kSearchPornRequestIntervalMaximum = 5000;
	inline constexpr auto kTrayIdleMemoryMinutesMinimum = 0;
	inline constexpr auto kTrayIdleMemoryMinutesDefault = 60;
	inline constexpr auto kTrayIdleMemoryMinutesMaximum = 1440;
	inline constexpr auto kHashtagAutocompleteLimitMinimum = 1;
	inline constexpr auto kHashtagAutocompleteLimitDefault = 1000;
	inline constexpr auto kHashtagAutocompleteLimitMaximum = 1000000;

	inline constexpr auto kRecentChatsLimitMinimum = 1;
	inline constexpr auto kRecentChatsLimitDefault = 50;
	inline constexpr auto kRecentChatsLimitMaximum = 500;

	enum class DownloadLimitToastMode {
		Fixed = 0,
		Countdown = 1,
	};

	enum class MediaViewerDefaultMode {
		Default = 0,
		Drag = 1,
	};

	[[nodiscard]] int MessageEmojiSize();
	[[nodiscard]] int MessageStickerSize();
	[[nodiscard]] bool MediaCalendarEnabled();
	[[nodiscard]] rpl::producer<bool> MediaCalendarChanges();
	void SetMediaCalendarEnabled(bool enabled);
	[[nodiscard]] bool ImageFilePreviewEnabled();
	void SetImageFilePreviewEnabled(bool enabled);
	[[nodiscard]] Storage::MediaPreviewLimits MediaPreviewDownloadLimits();
	[[nodiscard]] rpl::producer<> MediaPreviewDownloadLimitsChanges();
	void SetMediaPreviewDownloadLimits(Storage::MediaPreviewLimits limits);
	[[nodiscard]] DownloadLimitToastMode DownloadLimitToastsMode();
	[[nodiscard]] auto DownloadLimitToastModeChanges()
		-> rpl::producer<DownloadLimitToastMode>;
	void SetDownloadLimitToastsMode(DownloadLimitToastMode mode);
	[[nodiscard]] MediaViewerDefaultMode MediaViewerDefaultCursorMode();
	[[nodiscard]] auto MediaViewerDefaultCursorModeChanges()
		-> rpl::producer<MediaViewerDefaultMode>;
	void SetMediaViewerDefaultCursorMode(MediaViewerDefaultMode mode);
	[[nodiscard]] bool DownloadLimitToastsEnabled();
	[[nodiscard]] rpl::producer<bool> DownloadLimitToastsChanges();
	void SetDownloadLimitToastsEnabled(bool enabled);
	[[nodiscard]] bool MediaLoadDebugLogsEnabled();
	[[nodiscard]] rpl::producer<bool> MediaLoadDebugLogsChanges();
	[[nodiscard]] rpl::producer<> BlockedUserSpoilerModeChanges();
	void NotifyBlockedUserSpoilerModeChanged();
	void SetMediaLoadDebugLogsEnabled(bool enabled);
	[[nodiscard]] bool MediaNavigationDiagnosticLogsEnabled();
	[[nodiscard]] rpl::producer<bool> MediaNavigationDiagnosticLogsChanges();
	void SetMediaNavigationDiagnosticLogsEnabled(bool enabled);

	struct SearchOptions {
		bool mainAndArchive = true;
		bool includePorn = true;
		bool chineseKeywords = true;
		bool dialogFilter = false;
		bool exactMatch = true;

		friend bool operator==(const SearchOptions &, const SearchOptions &) = default;
	};

	[[nodiscard]] SearchOptions GetSearchOptions();
	[[nodiscard]] rpl::producer<SearchOptions> SearchOptionsChanges();
	void SetSearchOptions(SearchOptions options);
	[[nodiscard]] bool SearchExactMatchEnabled();
	[[nodiscard]] bool SearchIncludePorn();
	[[nodiscard]] rpl::producer<bool> SearchIncludePornChanges();
	void SetSearchIncludePorn(bool enabled);
	[[nodiscard]] bool SearchDialogFilterEnabled();
	[[nodiscard]] QString SearchDialogFilterIds();
	[[nodiscard]] rpl::producer<> SearchDialogFilterChanges();
	[[nodiscard]] bool SearchDialogFilterContains(PeerId peer);
	void SetSearchDialogFilterEnabled(bool enabled);
	void SetSearchDialogFilterIds(const QString &value);
	[[nodiscard]] bool SearchChineseKeywordsEnabled();
	[[nodiscard]] rpl::producer<bool> SearchChineseKeywordsChanges();
	void SetSearchChineseKeywordsEnabled(bool enabled);
	[[nodiscard]] bool MultipleChatWindows();
	[[nodiscard]] bool HideMainWindowTitleBarEnabled();
	[[nodiscard]] rpl::producer<bool> HideMainWindowTitleBarChanges();
	void SetHideMainWindowTitleBarEnabled(bool enabled);
	[[nodiscard]] int SearchPornConcurrency();
	[[nodiscard]] rpl::producer<int> SearchPornConcurrencyChanges();
	void SetSearchPornConcurrency(int value);
	[[nodiscard]] int SearchPornRequestInterval();
	[[nodiscard]] rpl::producer<int> SearchPornRequestIntervalChanges();
	void SetSearchPornRequestInterval(int value);
	[[nodiscard]] int TrayIdleMemoryMinutes();
	[[nodiscard]] rpl::producer<int> TrayIdleMemoryMinutesChanges();
	void SetTrayIdleMemoryMinutes(int value);
	[[nodiscard]] bool ChannelFeedEnabled();
	[[nodiscard]] bool ChannelFeedCategoriesEnabled();
	[[nodiscard]] rpl::producer<> ChannelFeedChanges();
	void SetChannelFeedEnabled(bool enabled);
	void SetChannelFeedCategoriesEnabled(bool enabled);
	[[nodiscard]] rpl::producer<bool> RecentChatsButtonChanges();
	void SetRecentChatsButtonShown(bool shown);
	[[nodiscard]] int RecentChatsLimit();
	[[nodiscard]] rpl::producer<int> RecentChatsLimitChanges();
	void SetRecentChatsLimit(int value);
	[[nodiscard]] int HashtagAutocompleteLimit();
	[[nodiscard]] rpl::producer<int> HashtagAutocompleteLimitChanges();
	void SetHashtagAutocompleteLimit(int value);

	class Manager : public QObject {
	Q_OBJECT

	public:
		Manager();

		void fill();

		void write(bool force = false);

		[[nodiscard]] bool writeNow();

		void addIdToBlocklist(int64 userId);

		void removeIdFromBlocklist(int64 userId);

	public Q_SLOTS:

		void writeTimeout();

	private:
		void writeDefaultFile();

		bool writeCurrentSettings();

		bool readCustomFile();

		void readBlocklist();

		void writing();

		QTimer _jsonWriteTimer;

	};

	void Start();

	void Write();

	[[nodiscard]] bool WriteNow();

	void Finish();

	[[nodiscard]] QByteArray ExportDocument();

	[[nodiscard]] bool CanImportDocument(const QByteArray &content);

	[[nodiscard]] bool ImportDocument(const QByteArray &content);

} // namespace EnhancedSettings
