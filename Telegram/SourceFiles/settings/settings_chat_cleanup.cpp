#include "settings/settings_chat_cleanup.h"

#include "apiwrap.h"
#include "base/flat_set.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "data/components/local_chats.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtCore/QLocale>

namespace Settings {
namespace {

constexpr auto kPageSize = 200;
constexpr auto kInterval = crl::time(1000);
constexpr auto kEditDelay = crl::time(300);
constexpr auto kIdleDays = std::string_view("chat_cleanup_idle_days");
constexpr auto kDefaultDays = 180;

enum class Category { Deleted, Bot, Group };

struct Candidate {
	PeerId id;
	Category category;
	TimeId date;
};

std::optional<Category> Classify(not_null<History*> history, int days) {
	const auto peer = history->peer;
	const auto user = peer->asUser();
	const auto chat = peer->asChat();
	const auto channel = peer->asChannel();
	if (!history->inChatList()
		|| !history->folderKnown()
		|| history->folder()
		|| history->isPinnedInAnyList()
		|| history->fixedOnTopIndex()
		|| peer->isSelf()
		|| peer->isServiceUser()
		|| peer->isRepliesChat()
		|| peer->isVerifyCodes()
		|| (user && user->isSupport())
		|| (chat && (chat->amCreator() || chat->hasAdminRights()))
		|| (channel && (!channel->amParticipant()
			|| channel->amCreator()
			|| channel->hasAdminRights()
			|| channel->isCommunity()))) {
		return std::nullopt;
	}
	if (ranges::contains(history->owner().localChats().pins(), peer->id)) {
		return std::nullopt;
	}
	if (user && user->isInaccessible()) {
		return Category::Deleted;
	}
	const auto date = history->chatListTimeId();
	if (date <= 0 || days <= 0 || (user && !user->isBot())
		|| int64(base::unixtime::now()) - date < int64(days) * 86400) {
		return std::nullopt;
	}
	return user ? Category::Bot : Category::Group;
}

QString CategoryTitle(Category category) {
	switch (category) {
	case Category::Deleted: return tr::lng_chat_cleanup_deleted(tr::now);
	case Category::Bot: return tr::lng_chat_cleanup_bots(tr::now);
	case Category::Group: return tr::lng_chat_cleanup_groups(tr::now);
	}
	Unexpected("Unknown chat cleanup category.");
}

struct Links {
	Ui::LinkButton *left;
	Ui::LinkButton *right;
};

Links AddLinks(
		not_null<Ui::VerticalLayout*> layout,
		const QString &first,
		const QString &second) {
	const auto row = layout->add(object_ptr<Ui::RpWidget>(layout),
		style::margins(
			st::boxRowPadding.left(),
			0,
			st::boxRowPadding.right(),
			st::boxLittleSkip));
	const auto left = Ui::CreateChild<Ui::LinkButton>(row, first);
	const auto right = Ui::CreateChild<Ui::LinkButton>(row, second);
	row->resize(row->width(), std::max(left->height(), right->height()));
	row->widthValue() | rpl::on_next([=](int width) {
		left->moveToLeft(0, 0, width);
		right->moveToRight(0, 0, width);
	}, row->lifetime());
	return { left, right };
}

class Cleanup final {
public:
	Cleanup(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> window);

private:
	void scan();
	void page(int number);
	void updateSummary();
	void selectAll();
	void submit(bool remove, std::optional<Candidate> single = std::nullopt);
	void run(std::vector<Candidate> jobs, bool remove);
	void step();
	void setBusy(bool busy);

	const not_null<Ui::GenericBox*> _box;
	const not_null<Window::SessionController*> _window;
	const not_null<Main::Session*> _session;
	Ui::Checkbox *_filters[3] = {};
	Ui::InputField *_days = nullptr;
	Ui::VerticalLayout *_rows = nullptr;
	Ui::FlatLabel *_summary = nullptr;
	Ui::FlatLabel *_progress = nullptr;
	Links _navigation = {};
	Links _selection = {};
	std::vector<Candidate> _candidates;
	std::vector<Ui::Checkbox*> _checks;
	std::vector<Candidate> _jobs;
	int _page = 0;
	int _idleDays = 0;
	int _next = 0;
	int _skipped = 0;
	bool _remove = false;
	bool _closed = false;
	base::Timer _timer;
	base::Timer _edit;

};

Cleanup::Cleanup(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> window)
: _box(box)
, _window(window)
, _session(&window->session())
, _timer([=] { step(); })
, _edit([=] { scan(); }) {
	box->setWidth(st::boxWideWidth);
	box->setTitle(tr::lng_chat_cleanup());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box, tr::lng_chat_cleanup_about(), st::boxLabel));
	box->addSkip(st::boxLittleSkip);
	for (const auto category : { Category::Deleted, Category::Bot, Category::Group }) {
		const auto filter = box->addRow(object_ptr<Ui::Checkbox>(
			box, CategoryTitle(category), true, st::defaultBoxCheckbox));
		_filters[int(category)] = filter;
		filter->checkedChanges() | rpl::on_next([=] { scan(); }, box->lifetime());
		box->addSkip(st::boxLittleSkip);
	}
	const auto saved = _session->local().readPref<int>(kIdleDays, kDefaultDays);
	_days = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::SingleLine,
		tr::lng_chat_cleanup_days(),
		QString::number(saved > 0 ? saved : kDefaultDays)));
	_days->setInputMethodHints(Qt::ImhDigitsOnly | Qt::ImhNoPredictiveText);
	_days->changes() | rpl::on_next([=] {
		_edit.callOnce(kEditDelay);
	}, box->lifetime());
	_selection = AddLinks(
		box->verticalLayout(),
		tr::lng_chat_cleanup_all(tr::now),
		tr::lng_chat_cleanup_refresh(tr::now));
	_selection.left->setClickedCallback([=] { selectAll(); });
	_selection.right->setClickedCallback([=] { scan(); });
	_rows = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());

	const auto bottom = box->setPinnedToBottomContent(
		object_ptr<Ui::VerticalLayout>(box));
	_summary = bottom->add(object_ptr<Ui::FlatLabel>(
		bottom, st::boxLabel), st::boxRowPadding);
	_progress = bottom->add(object_ptr<Ui::FlatLabel>(
		bottom, st::boxLabel), st::boxRowPadding);
	_navigation = AddLinks(
		bottom,
		tr::lng_chat_cleanup_prev(tr::now),
		tr::lng_chat_cleanup_next(tr::now));
	_navigation.left->setClickedCallback([=] { page(_page - 1); });
	_navigation.right->setClickedCallback([=] { page(_page + 1); });
	box->addButton(tr::lng_chat_cleanup_archive(), [=] { submit(false); });
	box->addButton(tr::lng_chat_cleanup_delete(), [=] { submit(true); });
	box->addButton(tr::lng_close(), [=] { _box->closeBox(); });
	box->boxClosing() | rpl::on_next([=] {
		_closed = true;
		_timer.cancel();
		_edit.cancel();
		_jobs.clear();
	}, box->lifetime());
	scan();
}

void Cleanup::scan() {
	if (_closed || !_jobs.empty()) {
		return;
	}
	_edit.cancel();
	_candidates.clear();
	_progress->setText(QString());
	const auto value = _days->getLastText().trimmed();
	_idleDays = value.toInt();
	const auto inactive = _filters[int(Category::Bot)]->checked()
		|| _filters[int(Category::Group)]->checked();
	_days->setEnabled(inactive);
	if (inactive && _idleDays <= 0) {
		_days->showError();
		_progress->setText(tr::lng_chat_cleanup_invalid(tr::now));
		page(0);
		return;
	}
	if (_idleDays > 0) {
		_session->local().writePref<int>(kIdleDays, _idleDays);
	}
	for (const auto &row : _session->data().chatsList()->indexed()->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto category = Classify(history, _idleDays);
		if (category && _filters[int(*category)]->checked()) {
			_candidates.push_back({
				history->peer->id,
				*category,
				history->chatListTimeId(),
			});
		}
	}
	ranges::stable_sort(_candidates, ranges::less(), &Candidate::date);
	page(0);
}

void Cleanup::page(int number) {
	if (!_jobs.empty() || _closed) {
		return;
	}
	const auto size = int(_candidates.size());
	_page = std::clamp(number, 0, std::max(0, size - 1) / kPageSize);
	_checks.clear();
	_rows->clear();
	auto rows = object_ptr<Ui::VerticalLayout>(_rows);
	const auto start = _page * kPageSize;
	const auto end = std::min(size, start + kPageSize);
	for (auto i = start; i != end; ++i) {
		const auto item = _candidates[i];
		const auto peer = _session->data().peerLoaded(item.id);
		const auto date = item.date > 0
			? u" · "_q + QLocale().toString(
				base::unixtime::parse(item.date).date(), QLocale::ShortFormat)
			: QString();
		const auto name = peer ? peer->name() : QString::number(item.id.value);
		const auto check = rows->add(object_ptr<Ui::Checkbox>(
			rows.data(),
			name + u'\n' + CategoryTitle(item.category) + date,
			false,
			st::defaultBoxCheckbox), st::boxRowPadding);
		check->setAllowTextLines(2);
		_checks.push_back(check);
		check->checkedChanges() | rpl::on_next([=] {
			updateSummary();
		}, check->lifetime());
		const auto links = AddLinks(
			rows.data(),
			tr::lng_chat_cleanup_archive(tr::now),
			tr::lng_chat_cleanup_delete(tr::now));
		links.left->setClickedCallback([=] { submit(false, item); });
		links.right->setClickedCallback([=] { submit(true, item); });
	}
	_rows->add(std::move(rows));
	_rows->resizeToWidth(_box->width());
	updateSummary();
	_box->scrollToY(0);
}

void Cleanup::updateSummary() {
	const auto selected = int(ranges::count_if(_checks, [](auto check) {
		return check->checked();
	}));
	const auto count = int(_candidates.size());
	const auto pages = (count + kPageSize - 1) / kPageSize;
	_navigation.left->setDisabled(_page == 0 || !_jobs.empty());
	_navigation.right->setDisabled(_page + 1 >= pages || !_jobs.empty());
	_selection.left->setText(selected && selected == int(_checks.size())
		? tr::lng_chat_cleanup_none(tr::now)
		: tr::lng_chat_cleanup_all(tr::now));
	_summary->setText(count
		? tr::lng_chat_cleanup_page(
			tr::now,
			lt_current, QString::number(_page + 1),
			lt_total, QString::number(pages),
			lt_amount, QString::number(count),
			lt_selected, QString::number(selected))
		: tr::lng_chat_cleanup_empty(tr::now));
}

void Cleanup::selectAll() {
	if (!_jobs.empty() || _edit.isActive()) {
		return;
	}
	const auto select = ranges::any_of(_checks, [](auto check) {
		return !check->checked();
	});
	for (const auto check : _checks) {
		check->setChecked(select, Ui::Checkbox::NotifyAboutChange::DontNotify);
	}
	updateSummary();
}

void Cleanup::submit(bool remove, std::optional<Candidate> single) {
	if (_closed || !_jobs.empty() || _edit.isActive() || _window->showFrozenError()) {
		return;
	}
	auto jobs = std::vector<Candidate>();
	if (single) {
		jobs.push_back(*single);
	} else {
		for (auto i = 0; i != int(_checks.size()); ++i) {
			if (_checks[i]->checked()) {
				jobs.push_back(_candidates[_page * kPageSize + i]);
			}
		}
	}
	if (jobs.empty()) {
		_box->showToast(tr::lng_chat_cleanup_retry(tr::now));
		return;
	} else if (single && !remove) {
		run(std::move(jobs), false);
		return;
	}
	const auto amount = QString::number(int(jobs.size()));
	const auto peer = single ? _session->data().peerLoaded(single->id) : nullptr;
	const auto text = !remove
		? tr::lng_chat_cleanup_archive_sure(tr::now, lt_amount, amount)
		: peer
		? tr::lng_chat_cleanup_delete_one(tr::now, lt_name, peer->name())
		: tr::lng_chat_cleanup_delete_sure(tr::now, lt_amount, amount);
	const auto weak = base::make_weak(_box);
	_window->show(Ui::MakeConfirmBox({
		.text = text,
		.confirmed = [=, jobs = std::move(jobs)](Fn<void()> close) mutable {
			close();
			if (weak) {
				run(std::move(jobs), remove);
			}
		},
		.confirmText = remove
			? tr::lng_chat_cleanup_delete()
			: tr::lng_chat_cleanup_archive(),
		.confirmStyle = remove ? &st::attentionBoxButton : &st::defaultBoxButton,
	}));
}

void Cleanup::setBusy(bool busy) {
	for (const auto filter : _filters) {
		filter->setDisabled(busy);
	}
	_days->setEnabled(!busy && (_filters[1]->checked() || _filters[2]->checked()));
	_selection.left->setDisabled(busy);
	_selection.right->setDisabled(busy);
	_rows->setEnabled(!busy);
	updateSummary();
}

void Cleanup::run(std::vector<Candidate> jobs, bool remove) {
	if (_closed || !_jobs.empty() || jobs.empty() || _window->showFrozenError()) {
		return;
	}
	_jobs = std::move(jobs);
	_next = _skipped = 0;
	_remove = remove;
	setBusy(true);
	_timer.callOnce(0);
}

void Cleanup::step() {
	if (_closed || _jobs.empty()) {
		return;
	}
	const auto job = _jobs[_next++];
	const auto history = _session->data().historyLoaded(job.id);
	if (!history || _session->frozen()
		|| history->chatListTimeId() != job.date
		|| Classify(history, _idleDays) != job.category
		|| !_filters[int(job.category)]->checked()) {
		++_skipped;
	} else {
		const auto peer = history->peer;
		auto &api = _session->api();
		if (!_remove) {
			api.toggleHistoryArchived(history, true, [] {});
		} else if (const auto channel = peer->asChannel()) {
			api.leaveChannel(channel);
		} else {
			api.deleteConversation(peer, false);
		}
	}
	const auto left = int(_jobs.size()) - _next;
	const auto sent = QString::number(_next - _skipped);
	const auto skipped = QString::number(_skipped);
	if (left) {
		_progress->setText(tr::lng_chat_cleanup_progress(
			tr::now,
			lt_done, sent,
			lt_skipped, skipped,
			lt_left, QString::number(left)));
		_timer.callOnce(kInterval);
		return;
	}
	_progress->setText(tr::lng_chat_cleanup_finished(
		tr::now, lt_done, sent, lt_skipped, skipped));
	auto processed = base::flat_set<PeerId>();
	for (const auto &job : _jobs) {
		processed.emplace(job.id);
	}
	std::erase_if(_candidates, [&](const Candidate &entry) {
		return processed.contains(entry.id);
	});
	_jobs.clear();
	page(_page);
	setBusy(false);
}

} // namespace

void ShowChatCleanup(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->lifetime().make_state<Cleanup>(box, controller);
	}));
}

} // namespace Settings
