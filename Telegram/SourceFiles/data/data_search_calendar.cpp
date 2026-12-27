/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_search_calendar.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_search_controller.h" // PrepareSearchFilter
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "ui/dynamic_thumbnails.h"

namespace Api {
namespace {

[[nodiscard]] TimeId DayStartOf(TimeId date) {
	return base::unixtime::serialize(
		QDateTime(base::unixtime::parse(date).date(), QTime()));
}

[[nodiscard]] TimeId MonthEnd(QDate month) {
	return base::unixtime::serialize(QDateTime(
		month.addMonths(1).addDays(-1),
		QTime(23, 59, 59)));
}

[[nodiscard]] std::vector<CalendarPeriod> ReadPeriods(
		const MTPmessages_SearchResultsCalendar &result) {
	const auto &fields = result.data();
	auto periods = std::vector<CalendarPeriod>();
	periods.reserve(fields.vperiods().v.size());
	for (const auto &period : fields.vperiods().v) {
		const auto &periodFields = period.data();
		periods.push_back(CalendarPeriod{
			.date = periodFields.vdate().v,
			.minMsgId = periodFields.vmin_msg_id().v,
			.maxMsgId = periodFields.vmax_msg_id().v,
			.count = periodFields.vcount().v,
		});
	}
	return periods;
}

[[nodiscard]] MsgId NextOffset(
		const std::vector<CalendarPeriod> &periods,
		MsgId current) {
	auto next = MsgId();
	for (const auto &period : periods) {
		const auto id = period.minMsgId;
		if (id > 0 && (!next || id < next)) {
			next = id;
		}
	}
	return (current && next >= current) ? MsgId() : next;
}

} // namespace

SearchCalendarController::SearchCalendarController(
	not_null<Main::Session*> session,
	PeerId peerId,
	Storage::SharedMediaType type)
: _session(session)
, _peerId(peerId)
, _type(type)
, _api(&session->mtp()) {
}

void SearchCalendarController::filterMediaDates(
		QDate first,
		QDate last,
		PeerId migrated) {
	_firstDay = first;
	_lastDay = last;
	_migratedPeerId = migrated;
	_monthsPeer = _peerId;
}

void SearchCalendarController::cancelMonthsRequest() {
	if (_monthsRequestId) {
		_api.request(base::take(_monthsRequestId)).cancel();
	}
}

void SearchCalendarController::indexMonths(
		const std::vector<CalendarPeriod> &periods) {
	for (const auto &period : periods) {
		const auto date = base::unixtime::parse(period.date).date();
		if (period.maxMsgId && period.count > 0
			&& date >= _firstDay && date <= _lastDay) {
			_mediaMonths.emplace(QDate(date.year(), date.month(), 1));
		}
	}
}

void SearchCalendarController::advanceMonths(MsgId next) {
	_monthsOffset = next;
	if (!next) {
		_monthsPeer = (_monthsPeer == _peerId) ? _migratedPeerId : PeerId();
	}
}

void SearchCalendarController::availableMonths(MonthsCallback done) {
	if (!_monthsPeer) {
		done(std::vector<QDate>(begin(_mediaMonths), end(_mediaMonths)));
		return;
	}
	const auto peer = _session->data().peer(_monthsPeer);
	_monthsRequestId = _api.request(MTPmessages_GetSearchResultsCalendar(
		MTP_flags(0),
		peer->input(),
		MTPInputPeer(),
		PrepareSearchFilter(_type),
		MTP_int(_monthsOffset),
		MTP_int(0)
	)).done([=](const MTPmessages_SearchResultsCalendar &result) {
		_monthsRequestId = 0;
		const auto periods = ReadPeriods(result);
		indexMonths(periods);
		advanceMonths(NextOffset(periods, _monthsOffset));
		availableMonths(done);
	}).fail([=] {
		_monthsRequestId = 0;
		done(std::nullopt);
	}).send();
}

void SearchCalendarController::monthThumbnails(
		TimeId date,
		DaysCallback onFinish) {
	const auto parsed = base::unixtime::parse(date).date();
	const auto key = MonthKey{
		.peerId = _peerId,
		.year = parsed.year(),
		.month = parsed.month(),
	};
	if (!_migratedPeerId) {
		requestMonth(key, std::move(onFinish));
		return;
	}
	const auto older = MonthKey{ _migratedPeerId, key.year, key.month };
	requestMonth(key, [=](const std::vector<DayThumbnail> &days, bool ok) {
		requestMonth(older, [=](std::vector<DayThumbnail> list, bool loaded) {
			for (const auto &day : days) {
				const auto i = ranges::find(list, day.date, &DayThumbnail::date);
				if (i == end(list)) {
					list.push_back(day);
				} else {
					*i = day;
				}
			}
			onFinish(std::move(list), ok && loaded);
		});
	});
}

void SearchCalendarController::requestMonth(
		const MonthKey &key,
		DaysCallback onFinish) {
	if (const auto it = _months.find(key); it != _months.end()) {
		if (it->second.loaded) {
			onFinish(thumbnails(it->second), true);
			return;
		}
	}

	auto &data = _months[key];
	data.callbacks.push_back(std::move(onFinish));

	if (!data.requestId && !data.deferred) {
		const auto newest = requestingNewest(key.peerId);
		if (newest && key < *newest) {
			data.deferred = true;
		} else {
			performMonthRequest(key);
		}
	}
}

auto SearchCalendarController::requestingNewest(PeerId peer) const
-> std::optional<MonthKey> {
	auto result = std::optional<MonthKey>();
	for (const auto &[key, data] : _months) {
		if (key.peerId == peer
			&& data.requestId
			&& (!result || *result < key)) {
			result = key;
		}
	}
	return result;
}

void SearchCalendarController::sendDeferredRequests() {
	auto keys = std::vector<MonthKey>();
	for (const auto &[key, data] : _months) {
		if (data.deferred && !data.loaded && !data.requestId) {
			keys.push_back(key);
		}
	}
	for (const auto &key : keys) {
		auto &data = _months[key];
		if (data.loaded || data.requestId) {
			continue;
		}
		data.deferred = false;
		performMonthRequest(key);
	}
}

void SearchCalendarController::performMonthRequest(const MonthKey &key) {
	const auto peer = _session->data().peer(key.peerId);
	const auto filter = PrepareSearchFilter(_type);

	const auto month = QDate(key.year, key.month, 1);
	auto &data = _months[key];
	const auto filtered = _firstDay.isValid();
	const auto latest = (key.year == _lastDay.year())
		&& (key.month == _lastDay.month());
	const auto offsetDate = data.state.offsetDate
		? data.state.offsetDate
		: MonthEnd(month);
	const auto usedDate = (filtered && (latest || data.state.offsetId))
		? TimeId()
		: offsetDate;

	data.requestId = _api.request(
		MTPmessages_GetSearchResultsCalendar(
			MTP_flags(0),
			peer->input(),
			MTPInputPeer(),
			filter,
			MTP_int(data.state.offsetId),
			MTP_int(usedDate)
	)).done([=](const MTPmessages_SearchResultsCalendar &result) {
		auto &data = _months[key];
		data.requestId = 0;
		const auto &fields = result.data();
		_session->data().processUsers(fields.vusers());
		_session->data().processChats(fields.vchats());
		_session->data().processMessages(
			fields.vmessages(),
			NewMessageType::Existing);

		auto messageIds = std::vector<FullMsgId>();
		messageIds.reserve(fields.vmessages().v.size());
		for (const auto &message : fields.vmessages().v) {
			messageIds.push_back(
				FullMsgId(key.peerId, IdFromMessage(message)));
		}

		const auto periods = ReadPeriods(result);
		const auto prevOffsetId = data.state.offsetId;
		const auto prevOffsetDate = data.state.offsetDate;
		if (filtered) {
			indexMonths(periods);
			data.state.offsetId = NextOffset(periods, prevOffsetId);
			data.state.offsetDate = periods.empty()
				? TimeId()
				: ranges::min_element(periods, {}, &CalendarPeriod::date)->date;
			if (!_monthsRequestId
				&& !usedDate
				&& _monthsPeer == key.peerId
				&& _monthsOffset == prevOffsetId) {
				advanceMonths(data.state.offsetId);
			}
		} else {
			data.state.offsetId = fields.vmin_msg_id().v;
			data.state.offsetDate = fields.vmin_date().v;
		}

		const auto noMoreData = !data.state.offsetId
			|| (prevOffsetId == data.state.offsetId
				&& prevOffsetDate == data.state.offsetDate);

		processMonthData(
			key,
			periods,
			messageIds,
			data.state.offsetDate,
			offsetDate,
			noMoreData);
	}).fail([=] {
		auto &data = _months[key];
		data.requestId = 0;
		finishMonth(data, false);
		sendDeferredRequests();
	}).send();
}

auto SearchCalendarController::collectDayMedia(
	const std::vector<FullMsgId> &messages) const
-> base::flat_map<TimeId, MonthDay> {
	auto result = base::flat_map<TimeId, MonthDay>();
	for (const auto &fullId : messages) {
		const auto item = _session->data().message(fullId);
		if (!item) {
			continue;
		}
		const auto dayStart = DayStartOf(item->date());
		if (result.contains(dayStart)) {
			continue;
		}
		const auto media = item->media();
		if (!media) {
			continue;
		}
		auto day = MonthDay{ .origin = item->fullId() };
		if (const auto photo = media->photo()) {
			day.photo = photo;
		} else if (const auto document = media->document()) {
			if (document->isVideoFile()) {
				day.document = document;
			}
		}
		if (day.photo || day.document) {
			result.emplace(dayStart, day);
		}
	}
	return result;
}

void SearchCalendarController::fillMonth(
		const MonthKey &key,
		const std::vector<CalendarPeriod> &periods,
		const base::flat_map<TimeId, MonthDay> &dayMedia) {
	// Periods are authoritative: they provide the newest message of each day.
	auto &data = _months[key];
	auto seenDays = base::flat_set<TimeId>();
	for (const auto &day : data.cache) {
		seenDays.emplace(day.date);
	}
	for (const auto &period : periods) {
		const auto parsed = base::unixtime::parse(period.date).date();
		if (!period.maxMsgId
			|| (_firstDay.isValid()
				&& (period.count <= 0 || parsed < _firstDay || parsed > _lastDay))
			|| parsed.year() != key.year
			|| parsed.month() != key.month) {
			continue;
		}
		const auto dayStart = DayStartOf(period.date);
		if (seenDays.contains(dayStart)) {
			continue;
		}
		const auto i = dayMedia.find(dayStart);
		if (i == dayMedia.end() && !_firstDay.isValid()) {
			continue;
		}
		seenDays.emplace(dayStart);
		auto day = (i != dayMedia.end()) ? i->second : MonthDay();
		day.date = dayStart;
		day.msgId = period.maxMsgId;
		data.cache.push_back(day);
	}
}

void SearchCalendarController::fillCoveredMonths(
		const MonthKey &key,
		const std::vector<CalendarPeriod> &periods,
		const base::flat_map<TimeId, MonthDay> &dayMedia,
		TimeId offsetDate,
		bool noMoreData) {
	auto oldest = TimeId();
	auto months = base::flat_set<QDate>();
	for (const auto &period : periods) {
		if (!oldest || period.date < oldest) {
			oldest = period.date;
		}
		const auto parsed = base::unixtime::parse(period.date).date();
		months.emplace(QDate(parsed.year(), parsed.month(), 1));
	}
	if (!oldest) {
		return;
	}
	const auto oldestDay = base::unixtime::parse(oldest).date();
	for (const auto &month : months) {
		if (month.year() == key.year && month.month() == key.month) {
			continue;
		} else if (!noMoreData && month <= oldestDay) {
			continue;
		} else if (base::unixtime::serialize(QDateTime(
				month.addMonths(1),
				QTime())) > offsetDate) {
			continue;
		}
		const auto covered = MonthKey{
			.peerId = key.peerId,
			.year = month.year(),
			.month = month.month(),
		};
		if (_months[covered].loaded || _months[covered].requestId) {
			continue;
		}
		fillMonth(covered, periods, dayMedia);
		finishMonth(_months[covered]);
	}
}

void SearchCalendarController::processMonthData(
		const MonthKey &key,
		const std::vector<CalendarPeriod> &periods,
		const std::vector<FullMsgId> &messages,
		TimeId minDate,
		TimeId offsetDate,
		bool noMoreData) {
	const auto dayMedia = collectDayMedia(messages);
	fillMonth(key, periods, dayMedia);

	auto &data = _months[key];
	const auto month = QDate(key.year, key.month, 1);
	const auto covered = noMoreData
		|| (minDate && base::unixtime::parse(minDate).date() < month);
	if (!covered && !data.requestId) {
		performMonthRequest(key);
		return;
	}

	finishMonth(data);
	fillCoveredMonths(key, periods, dayMedia, offsetDate, noMoreData);
	sendDeferredRequests();
}

std::vector<DayThumbnail> SearchCalendarController::thumbnails(
		const MonthData &data) const {
	auto result = std::vector<DayThumbnail>();
	result.reserve(data.cache.size());
	for (const auto &day : data.cache) {
		auto image = day.photo
			? Ui::MakePhotoThumbnail(day.photo, day.origin, true)
			: day.document
			? Ui::MakeDocumentThumbnail(day.document, day.origin, true)
			: nullptr;
		result.push_back({
			.date = day.date,
			.image = std::move(image),
			.msgId = day.msgId,
		});
	}
	return result;
}

void SearchCalendarController::finishMonth(MonthData &data, bool success) {
	data.loaded = success || !_firstDay.isValid();
	auto callbacks = base::take(data.callbacks);
	if (callbacks.empty()) {
		return;
	}
	const auto list = thumbnails(data);
	for (const auto &callback : callbacks) {
		callback(list, success);
	}
}

FullMsgId SearchCalendarController::resolveMsgIdByDate(TimeId date) const {
	const auto parsed = base::unixtime::parse(date).date();
	const auto dayStart = DayStartOf(date);
	for (const auto peer : { _peerId, _migratedPeerId }) {
		const auto key = MonthKey{ peer, parsed.year(), parsed.month() };
		if (const auto i = _months.find(key); i != end(_months)) {
			for (const auto &day : i->second.cache) {
				if (day.date == dayStart) {
					return FullMsgId(peer, day.msgId);
				}
			}
		}
	}
	return {};
}

} // namespace Api
