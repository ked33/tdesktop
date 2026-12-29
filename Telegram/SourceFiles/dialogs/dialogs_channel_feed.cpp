#include "dialogs/dialogs_channel_feed.h"

#include "api/api_channel_feed.h"
#include "dialogs/dialogs_channel_feed_preview.h"
#include "core/enhanced_settings.h"
#include "core/ui_integration.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_list_widget.h"
#include "info/profile/tabs/info_profile_tabs_strip.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/controls/jump_down_button.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "window/section_memento.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_info.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace ChannelFeedUi {
namespace {

using Tabs = Info::Profile::TabsStrip;

constexpr auto kUnloadDelay = crl::time(120);

class FeedMemento;

class FeedWidget final
	: public Window::SectionWidget
	, private HistoryView::WindowListDelegate {
public:
	FeedWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		std::optional<Api::FeedSource> preview,
		int message);

	void restore(not_null<FeedMemento*> memento);
	bool hasTopBarShadow() const override {
		return true;
	}
	QPixmap grabForShowAnimation(
		const Window::SectionSlideParams &params) override;
	bool showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) override;
	std::shared_ptr<Window::SectionMemento> createMemento() override;
	bool floatPlayerHandleWheelEvent(QEvent *e) override {
		return _scroll->viewportEvent(e);
	}
	QRect floatPlayerAvailableRect() override {
		return mapToGlobal(_scroll->geometry());
	}

	HistoryView::Context listContext() override {
		return HistoryView::Context::Pinned;
	}
	bool listScrollTo(int top, bool syntetic = true) override;
	void listCancelRequest() override {
		controller()->showBackFromStack();
	}
	void listDeleteRequest() override {
	}
	void listTryProcessKeyInput(not_null<QKeyEvent*> e) override {
	}
	rpl::producer<Data::MessagesSlice> listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) override {
		return _feed.viewer(aroundId, limitBefore, limitAfter);
	}
	bool listChannelFeed() override {
		return true;
	}
	bool listMarkingContentRead() override {
		return false;
	}
	rpl::producer<bool> listChatWideValue() override {
		return rpl::single(_settings->wide);
	}
	bool listAllowsMultiSelect() override {
		return false;
	}
	bool listIsItemGoodForSelection(not_null<HistoryItem*> item) override {
		return false;
	}
	bool listIsLessInOrder(
			not_null<HistoryItem*> first,
			not_null<HistoryItem*> second) override {
		return first->position() < second->position();
	}
	void listSelectionChanged(
		HistoryView::SelectedItems &&items) override {
	}
	void listMarkReadTill(not_null<HistoryItem*> item) override {
	}
	void listMarkContentsRead(
		const base::flat_set<not_null<HistoryItem*>> &items) override {
	}
	HistoryView::MessagesBarData listMessagesBar(
			const std::vector<not_null<HistoryView::Element*>> &elements,
			bool markLastAsRead) override {
		return {};
	}
	void listContentRefreshed() override {
		updateDown();
	}
	void listUpdateDateLink(
		ClickHandlerPtr &link,
		not_null<HistoryView::Element*> view) override {
	}
	bool listElementHideReply(
			not_null<const HistoryView::Element*> view) override {
		return false;
	}
	bool listElementShownUnread(
			not_null<const HistoryView::Element*> view) override {
		if (_feed.preview()) {
			return false;
		}
		const auto item = view->data();
		const auto history = _settings->joined(item->history()->peer->id);
		return history && item->unread(history);
	}
	bool listIsGoodForAroundPosition(
			not_null<const HistoryView::Element*> view) override {
		return view->data()->isRegular();
	}
	void listSendBotCommand(
		const QString &command,
		const FullMsgId &context) override {
	}
	void listSearch(
			const QString &query,
			const FullMsgId &context) override {
		controller()->searchMessages(query, Dialogs::Key());
	}
	void listHandleViaClick(not_null<UserData*> bot) override {
	}
	not_null<Ui::ChatTheme*> listChatTheme() override {
		return _theme.get();
	}
	HistoryView::CopyRestrictionType listCopyRestrictionType(
			HistoryItem *item) override {
		return item
			? HistoryView::CopyRestrictionTypeFor(item->history()->peer, item)
			: HistoryView::CopyRestrictionType::None;
	}
	HistoryView::CopyRestrictionType listCopyMediaRestrictionType(
			not_null<HistoryItem*> item) override {
		return HistoryView::CopyMediaRestrictionTypeFor(
			item->history()->peer,
			item);
	}
	HistoryView::CopyRestrictionType listSelectRestrictionType() override {
		return HistoryView::CopyRestrictionType::None;
	}
	auto listAllowedReactionsValue()
	-> rpl::producer<Data::AllowedReactions> override {
		return rpl::single(Data::AllowedReactions{
			.type = Data::AllowedReactionsType::All,
		});
	}
	void listShowPremiumToast(not_null<DocumentData*> document) override {
	}
	void listOpenPhoto(
			not_null<PhotoData*> photo,
			FullMsgId context) override {
		if (canOpen(context)) {
			controller()->openPhoto(photo, { .id = context, .keepUnread = true });
		}
	}
	void listOpenDocument(
			not_null<DocumentData*> document,
			FullMsgId context,
			bool showInMediaView) override {
		if (canOpen(context)) {
			controller()->openDocument(
				document,
				showInMediaView,
				{ .id = context, .keepUnread = true });
		}
	}
	void listPaintEmpty(
		QPainter &p,
		const Ui::ChatPaintContext &context) override;
	QString listElementAuthorRank(
			not_null<const HistoryView::Element*> view) override {
		return {};
	}
	bool listElementHideTopicButton(
			not_null<const HistoryView::Element*> view) override {
		return true;
	}
	History *listTranslateHistory() override {
		return nullptr;
	}
	void listAddTranslatedItems(
		not_null<HistoryView::TranslateTracker*> tracker) override {
	}
	Ui::ElasticScroll *listScrollArea() const override {
		return _scroll.get();
	}
	bool listThanosEffectEnabled() const override {
		return false;
	}

private:
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void showFinishedHook() override {
		_shown = true;
		_inner->showFinished();
	}
	void doSetInnerFocus() override {
		_inner->setFocus();
	}
	void checkActivation() override {
		if (_resume && !_closing && isActiveWindow()) {
			reload(*base::take(_resume), true);
		}
		if (_inner) {
			_inner->checkActivation();
		}
	}

	void updateAction();
	void showMenu();
	void confirmRead();
	bool canOpen(FullMsgId id);
	void updateControlsGeometry();
	void updateInnerVisibleArea();
	void updateDown();
	void updateTabs();
	void applySettings();
	void reload(HistoryView::ListMemento state, bool reset);
	void latest();
	void refresh();
	[[nodiscard]] HistoryView::ListMemento save();
	[[nodiscard]] std::set<PeerId> selection() const;

	const std::shared_ptr<Api::ChannelFeedSettings> _settings;
	const std::shared_ptr<Ui::ChatTheme> _theme;
	Api::ChannelFeed _feed;
	const int _message;
	base::Timer _unload;
	Ui::RpWidget *_topBar = nullptr;
	Ui::PlainShadow *_topBarShadow = nullptr;
	Ui::IconButton *_menuToggle = nullptr;
	Ui::LinkButton *_action = nullptr;
	Ui::JumpDownButton *_down = nullptr;
	Tabs *_tabs = nullptr;
	std::unique_ptr<Ui::ElasticScroll> _scroll;
	QPointer<HistoryView::ListWidget> _inner;
	base::unique_qptr<Ui::PopupMenu> _menu;
	std::optional<HistoryView::ListMemento> _resume;
	QString _category;
	std::set<PeerId> _selected;
	QString _status;
	int _unread = 0;
	bool _wide = false;
	bool _closing = false;
	bool _shown = false;
	bool _skipScrollEvent = false;

};

class FeedMemento final : public Window::SectionMemento {
public:
	object_ptr<Window::SectionWidget> createWidget(
			QWidget *parent,
			not_null<Window::SessionController*> controller,
			Window::Column column,
			const QRect &geometry) override {
		if (column == Window::Column::Third
			|| !EnhancedSettings::ChannelFeedEnabled()) {
			return nullptr;
		}
		auto result = object_ptr<FeedWidget>(parent, controller, preview, message);
		result->setGeometry(geometry);
		result->restore(this);
		return result;
	}

	rpl::producer<> removeRequests() const override {
		return EnhancedSettings::ChannelFeedChanges() | rpl::filter([] {
			return !EnhancedSettings::ChannelFeedEnabled();
		});
	}

	std::optional<Api::FeedSource> preview;
	int message = 0;
	QString category;
	HistoryView::ListMemento list{ Data::MaxMessagePosition };

};

FeedWidget::FeedWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	std::optional<Api::FeedSource> preview,
	int message)
: Window::SectionWidget(parent, controller)
, WindowListDelegate(controller)
, _settings(controller->session().channelFeedSettings())
, _theme(controller->defaultChatTheme())
, _feed(_settings, std::move(preview))
, _message(message)
, _unload([=] {
	if (_inner && !_closing) {
		const auto top = _scroll->scrollTop();
		const auto height = _scroll->height();
		session().data().unloadHeavyViewParts(
			_inner.data(),
			top - height,
			top + 2 * height);
	}
})
, _topBar(Ui::CreateChild<Ui::RpWidget>(this))
, _topBarShadow(Ui::CreateChild<Ui::PlainShadow>(this))
, _menuToggle(Ui::CreateChild<Ui::IconButton>(_topBar, st::topBarMenuToggle))
, _action(Ui::CreateChild<Ui::LinkButton>(_topBar, QString()))
, _down(Ui::CreateChild<Ui::JumpDownButton>(this, st::historyToDown))
, _scroll(std::make_unique<Ui::ElasticScroll>(
	this,
	controller->chatStyle()->value(lifetime(), st::historyScroll))) {
	controller->setChatStyleTheme(_theme);
	crl::on_main(this, [=] { controller->closeThirdSection(); });
	const auto back = Ui::CreateChild<Ui::IconButton>(_topBar, st::historyTopBarBack);
	back->setClickedCallback([=] { controller->showBackFromStack(); });
	_menuToggle->setClickedCallback([=] { showMenu(); });
	updateAction();
	_action->setClickedCallback([=] {
		if (const auto source = _feed.preview()) {
			if (!_settings->sources.contains(source->id)) {
				AddPreview(controller, source->id);
			}
		} else {
			ShowPreviewInput(controller);
		}
	});
	_down->setClickedCallback([=] { latest(); });
	_topBar->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(_topBar);
		p.fillRect(clip, st::topBarBg);
		const auto source = _feed.preview();
		const auto title = source
			? source->title
			: tr::lng_channel_feed(tr::now) + (_unread
				? u"  ·  "_q + QString::number(_unread)
				: QString());
		const auto extra = _feed.loading() ? tr::lng_contacts_loading(tr::now) : _status;
		const auto left = back->width();
		const auto available = std::max(0, _action->x() - left - st::channelFeedActionSkip);
		const auto height = st::semiboldFont->height;
		const auto top = (st::topBarHeight - height
			- (extra.isEmpty() ? 0 : st::normalFont->height)) / 2;
		p.setFont(st::semiboldFont);
		p.setPen(st::windowFg);
		p.drawText(left, top + st::semiboldFont->ascent,
			st::semiboldFont->elided(title, available));
		if (!extra.isEmpty()) {
			p.setFont(st::normalFont);
			p.setPen(st::windowSubTextFg);
			p.drawText(left, top + height + st::normalFont->ascent,
				st::normalFont->elided(extra, available));
		}
	}, lifetime());
	_scroll->setHandleTouch(false);
	_scroll->setOverscrollBg(QColor(0, 0, 0, 0));
	_scroll->show();
	_scroll->scrolls() | rpl::on_next([=] {
		if (!_skipScrollEvent && _inner) {
			updateInnerVisibleArea();
		}
	}, lifetime());
	session().data().historyUnloaded() | rpl::on_next([=](not_null<const History*> history) {
		if (!_resume && !_feed.empty() && _selected.contains(history->peer->id)) {
			_resume = save();
			_feed.stop();
			crl::on_main(this, [=] {
				if (_resume && isActiveWindow() && !_closing) {
					reload(*base::take(_resume), true);
				}
			});
		}
	}, lifetime());
	_settings->badge() | rpl::on_next([=](int unread) {
		_unread = _feed.preview() ? 0 : unread;
		_down->setUnreadCount(_unread);
		_topBar->update();
	}, lifetime());
	_settings->changes() | rpl::on_next([=] {
		if (_closing) {
			return;
		} else if (!EnhancedSettings::ChannelFeedEnabled()) {
			_closing = true;
			_menu = nullptr;
			_feed.stop();
			crl::on_main(this, [=] { controller->showBackFromStack(); });
		} else {
			applySettings();
		}
	}, lifetime());
	_feed.changes() | rpl::on_next([=] {
		if (_feed.loading()) {
			_topBar->update();
			return;
		}
		const auto failures = _feed.failures();
		const auto wait = _feed.waitSeconds();
		_status = wait
			? tr::lng_channel_feed_wait(tr::now, lt_seconds, QString::number(wait))
			: failures.empty()
			? QString()
			: tr::lng_channel_feed_errors(tr::now, lt_channels, failures.join(u", "_q));
		_topBar->update();
		if (_inner) {
			_inner->update();
		}
	}, lifetime());
}

bool FeedWidget::canOpen(FullMsgId id) {
	const auto item = session().data().message(id);
	if (item && item->media() && item->media()->ttlSeconds()) {
		controller()->showToast(tr::lng_channel_feed_ttl(tr::now));
		return false;
	}
	return item != nullptr;
}

void FeedWidget::updateTabs() {
	if (_feed.preview() || !EnhancedSettings::ChannelFeedCategoriesEnabled()) {
		delete base::take(_tabs);
		return;
	}
	if (!_tabs) {
		_tabs = Ui::CreateChild<Tabs>(this, st::infoProfileTabsStrip);
		_tabs->setTextContext(Core::TextContext({
			.session = &session(),
			.customEmojiLoopLimit = 1,
		}));
		_tabs->activated() | rpl::on_next([=](const QString &id) {
			_settings->select((id == u"all"_q) ? QString() : id);
		}, _tabs->lifetime());
		_tabs->trackVerticalScroll(_scroll->scrolls() | rpl::to_empty);
		_tabs->show();
	}
	auto tabs = std::vector<Info::Profile::StripTab>();
	tabs.push_back({ u"all"_q, { tr::lng_channel_feed_all(tr::now) } });
	for (const auto &category : _settings->categories) {
		auto text = category.emoji.startsWith(u"custom:"_q)
			? Data::SingleCustomEmoji(category.emoji.mid(7).toULongLong())
			: TextWithEntities{ category.emoji };
		if (!text.text.isEmpty()) {
			text.append(u" "_q);
		}
		text.append(category.name);
		tabs.push_back({ category.id, std::move(text) });
	}
	_tabs->setTabs(std::move(tabs));
	_tabs->setActiveTab(_settings->current.isEmpty()
		? u"all"_q
		: _settings->current, true);
}

std::set<PeerId> FeedWidget::selection() const {
	if (const auto source = _feed.preview()) {
		return { source->id };
	}
	auto result = std::set<PeerId>();
	for (const auto &[id, source] : _settings->sources) {
		if (_settings->selected(id)) {
			result.emplace(id);
		}
	}
	return result;
}

void FeedWidget::applySettings() {
	updateAction();
	updateTabs();
	if (!_feed.preview() && (_category != _settings->current || _selected != selection())) {
		latest();
	} else if (_wide != _settings->wide) {
		reload(save(), false);
	} else {
		updateControlsGeometry();
	}
}

void FeedWidget::updateAction() {
	const auto source = _feed.preview();
	const auto saved = source && _settings->sources.contains(source->id);
	_action->setText(!source
		? tr::lng_channel_feed_preview(tr::now)
		: saved
		? tr::lng_channel_feed_duplicate(tr::now)
		: tr::lng_channel_feed_save(tr::now));
	_action->setDisabled(saved);
}

void FeedWidget::showMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
	if (const auto source = _feed.preview()) {
		if (!source->username.isEmpty()) {
			const auto address = Api::FeedAddress{
				.username = source->username,
				.message = _message,
			};
			_menu->addAction(tr::lng_channel_feed_web(tr::now), crl::guard(this, [=] {
				ShowWebPreview(controller(), address);
			}));
		}
	} else {
		_menu->addAction(tr::lng_channel_feed_sources(tr::now), crl::guard(this, [=] {
			ShowSettings(controller());
		}), &st::menuIconSettings);
	}
	_menu->addAction(tr::lng_channel_feed_refresh(tr::now), crl::guard(this, [=] {
		refresh();
	}));
	if (!_feed.preview()) {
		_menu->addAction(tr::lng_channel_feed_read(tr::now), crl::guard(this, [=] {
			confirmRead();
		}), &st::menuIconMarkRead)->setEnabled(!_settings->markable().empty());
	}
	_menu->popup(_menuToggle->mapToGlobal(st::topBarMenuPosition));
}

void FeedWidget::confirmRead() {
	const auto ids = _settings->markable();
	if (ids.empty() || !EnhancedSettings::ChannelFeedEnabled()) {
		return;
	}
	const auto category = _settings->current;
	auto box = Ui::MakeConfirmBox({
		.text = tr::lng_channel_feed_confirm(tr::now),
		.confirmed = crl::guard(this, [=] {
			if (!EnhancedSettings::ChannelFeedEnabled() || category != _settings->current) {
				return;
			}
			const auto confirmed = _settings->markable();
			for (const auto id : ids) {
				if (ranges::binary_search(confirmed, id)) {
					if (const auto history = _settings->joined(id)) {
						session().data().histories().readInbox(history);
					}
				}
			}
		}),
		.confirmText = tr::lng_channel_feed_read(tr::now),
	});
	EnhancedSettings::ChannelFeedChanges() | rpl::on_next([raw = box.data()] {
		raw->closeBox();
	}, box->lifetime());
	controller()->show(std::move(box));
}

HistoryView::ListMemento FeedWidget::save() {
	if (_resume) {
		return *_resume;
	}
	auto state = HistoryView::ListMemento(Data::MaxMessagePosition);
	if (_inner && !_feed.empty()
		&& (!_inner->loadedAtBottom() || _scroll->scrollTop() < _scroll->scrollTopMax())) {
		_inner->saveState(&state);
		if (const auto anchor = state.scrollTopState().item) {
			state.setAroundPosition(anchor);
		}
	}
	return state;
}

void FeedWidget::latest() {
	reload(HistoryView::ListMemento(Data::MaxMessagePosition), true);
}

void FeedWidget::refresh() {
	if (const auto wait = _feed.waitSeconds()) {
		controller()->showToast(tr::lng_channel_feed_wait(
			tr::now,
			lt_seconds,
			QString::number(wait)));
	} else if (!_feed.failures().empty()) {
		reload(save(), true);
	} else {
		latest();
	}
}

void FeedWidget::reload(HistoryView::ListMemento state, bool reset) {
	if (_closing) {
		return;
	}
	_resume.reset();
	_category = _settings->current;
	_selected = selection();
	_wide = _settings->wide;
	const auto wait = _feed.waitSeconds();
	_status = wait
		? tr::lng_channel_feed_wait(tr::now, lt_seconds, QString::number(wait))
		: QString();
	_topBar->update();
	_skipScrollEvent = true;
	if (_inner) {
		_scroll->takeWidget<HistoryView::ListWidget>().destroy();
	}
	if (reset) {
		_feed.reset(state.aroundPosition());
	}
	_inner = _scroll->setOwnedWidget(object_ptr<HistoryView::ListWidget>(
		this,
		&session(),
		static_cast<HistoryView::ListDelegate*>(this)));
	_inner->scrollKeyEvents() | rpl::on_next([=](not_null<QKeyEvent*> e) {
		_scroll->keyPressEvent(e);
	}, _inner->lifetime());
	_skipScrollEvent = false;
	updateControlsGeometry();
	_inner->restoreState(&state);
	if (_shown) {
		_inner->showFinished();
	}
}

void FeedWidget::restore(not_null<FeedMemento*> memento) {
	updateTabs();
	reload((_feed.preview() || memento->category == _settings->current)
		? memento->list
		: HistoryView::ListMemento(Data::MaxMessagePosition), true);
}

bool FeedWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	if (const auto feed = dynamic_cast<FeedMemento*>(memento.get())) {
		if (_feed.preview() || feed->preview) {
			return false;
		}
		restore(feed);
		return true;
	}
	return false;
}

std::shared_ptr<Window::SectionMemento> FeedWidget::createMemento() {
	auto result = std::make_shared<FeedMemento>();
	if (const auto source = _feed.preview()) {
		result->preview = *source;
		result->message = _message;
	}
	result->category = _category;
	result->list = save();
	return result;
}

bool FeedWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void FeedWidget::listPaintEmpty(QPainter &p, const Ui::ChatPaintContext &context) {
	const auto text = _feed.loading()
		? tr::lng_contacts_loading(tr::now)
		: !_status.isEmpty()
		? _status
		: _selected.empty()
		? tr::lng_channel_feed_empty(tr::now)
		: tr::lng_channel_feed_no_posts(tr::now);
	p.setFont(st::semiboldFont);
	p.setPen(st::windowFg);
	p.drawText(_inner->rect(), Qt::AlignCenter | Qt::TextWordWrap, text);
}

QPixmap FeedWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	if (params.withTopBarShadow) {
		_topBarShadow->hide();
	}
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
	return result;
}

void FeedWidget::resizeEvent(QResizeEvent *e) {
	if (_inner) {
		updateControlsGeometry();
	}
}

void FeedWidget::updateControlsGeometry() {
	_topBar->resize(width(), st::topBarHeight);
	_topBar->raise();
	_menuToggle->moveToRight(0, 0, width());
	_action->moveToRight(
		_menuToggle->width() + st::channelFeedActionSkip,
		(st::topBarHeight - _action->height()) / 2,
		width());
	if (_tabs) {
		_tabs->resizeToWidth(width());
		_tabs->move(0, _topBar->height());
		_tabs->raise();
	}
	const auto top = _topBar->height() + (_tabs ? _tabs->height() : 0);
	_topBarShadow->resize(width(), st::lineWidth);
	_topBarShadow->move(0, top);
	_topBarShadow->raise();
	_skipScrollEvent = true;
	_scroll->setGeometry(0, top, width(), std::max(0, height() - top));
	_inner->resizeToWidth(width(), _scroll->height());
	_skipScrollEvent = false;
	_down->moveToRight(
		st::historyToDownPosition.x(),
		height() - st::historyToDownPosition.y() - _down->height(),
		width());
	_down->raise();
	updateInnerVisibleArea();
}

void FeedWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
	if (!_unload.isActive()) {
		_unload.callOnce(kUnloadDelay);
	}
	updateDown();
}

void FeedWidget::updateDown() {
	_feed.setAtBottom(_inner->loadedAtBottom()
		&& _scroll->scrollTop() == _scroll->scrollTopMax());
	_down->setVisible(!_feed.empty() && (!_inner->loadedAtBottom()
		|| _scroll->scrollTopMax() - _scroll->scrollTop() > st::historyToDownShownAfter));
}

void FeedWidget::paintEvent(QPaintEvent *e) {
	if (animatingShow()) {
		SectionWidget::paintEvent(e);
	} else if (!controller()->contentOverlapped(this, e)) {
		SectionWidget::PaintBackground(controller(), _theme.get(), this, e->rect());
	}
}

}

void ShowNativePreview(
		not_null<Window::SessionController*> controller,
		Api::FeedSource source,
		Data::MessagePosition position,
		int message) {
	auto state = std::make_shared<FeedMemento>();
	state->preview = std::move(source);
	state->message = message;
	if (message) {
		state->list.setAroundPosition(position);
		state->list.setScrollTopState({ .item = position });
	}
	controller->showSection(std::move(state));
}

void Show(not_null<Window::SessionController*> controller) {
	if (EnhancedSettings::ChannelFeedEnabled()) {
		controller->showSection(std::make_shared<FeedMemento>());
	}
}

}
