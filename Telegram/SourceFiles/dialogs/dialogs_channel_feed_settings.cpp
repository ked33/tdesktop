#include "dialogs/dialogs_channel_feed.h"

#include "dialogs/dialogs_channel_feed_preview.h"

#include "api/api_channel_feed_settings.h"
#include "apiwrap.h"
#include "base/timer.h"
#include "boxes/peer_list_box.h"
#include "chat_helpers/tabbed_panel.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/enhanced_settings.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_folder.h"
#include "data/data_session.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "settings/settings_common.h"
#include "ui/emoji_config.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QUuid>

namespace ChannelFeedUi {
namespace {

using Controller = not_null<Window::SessionController*>;
using SettingsPtr = std::shared_ptr<Api::ChannelFeedSettings>;
using Selection = std::set<PeerId>;

void WatchBox(not_null<Ui::BoxContent*> box) {
	EnhancedSettings::ChannelFeedChanges() | rpl::on_next([=] {
		box->closeBox();
	}, box->lifetime());
}

class JoinedPicker final : public PeerListController {
public:
	explicit JoinedPicker(SettingsPtr settings)
	: _settings(std::move(settings)) {
	}

	Main::Session &session() const override {
		return *_settings->session();
	}

	void prepare() override {
		delegate()->peerListSetSearchMode(PeerListSearchMode::Enabled);
		const auto owner = &session().data();
		owner->chatsListChanges() | rpl::on_next([=](Data::Folder *folder) {
			if (!folder || folder->id() == Data::Folder::kId) {
				append(folder);
				if (folder && !owner->chatsListLoaded(folder)) {
					session().api().requestDialogs(folder);
				}
			}
		}, lifetime());
		const auto archive = owner->folder(Data::Folder::kId);
		append(nullptr);
		append(archive);
		if (!owner->chatsListLoaded()) {
			session().api().requestDialogs();
		}
		if (!owner->chatsListLoaded(archive)) {
			session().api().requestDialogs(archive);
		}
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		delegate()->peerListSetRowChecked(row, !row->checked());
	}

private:
	void append(Data::Folder *folder) {
		const auto list = session().data().chatsList(folder);
		for (const auto &row : list->indexed()->all()) {
			const auto history = row->history();
			const auto channel = history ? history->peer->asChannel() : nullptr;
			if (channel && channel->amIn() && Api::FeedAccessible(channel)
				&& !_settings->sources.contains(channel->id)
				&& !delegate()->peerListFindRow(channel->id.value)) {
				delegate()->peerListAppendRow(std::make_unique<PeerListRow>(channel));
			}
		}
		delegate()->peerListRefreshRows();
	}

	const SettingsPtr _settings;

};

void ShowJoined(Controller controller, SettingsPtr settings) {
	controller->show(Box<PeerListBox>(
		std::make_unique<JoinedPicker>(settings),
		[=](not_null<PeerListBox*> box) {
			WatchBox(box);
			box->setTitle(tr::lng_channel_feed_joined());
			box->addButton(tr::lng_channel_feed_add(), [=] {
				for (const auto peer : box->collectSelectedRows()) {
					const auto channel = peer->asChannel();
					if (channel && channel->amIn() && Api::FeedAccessible(channel)) {
						settings->sources.emplace(channel->id, Api::FeedSourceFrom(channel));
					}
				}
				settings->save(false);
				box->closeBox();
			});
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}));
}

class Batch final : public base::has_weak_ptr {
public:
	using Preview = Fn<void(Api::FeedSource, Data::MessagePosition, int)>;

	Batch(
		SettingsPtr settings,
		not_null<Ui::FlatLabel*> output,
		Preview preview = nullptr)
	: _settings(std::move(settings))
	, _output(output)
	, _preview(std::move(preview))
	, _api(&_settings->session()->mtp())
	, _timer([=] {
		_api.request(base::take(_request)).cancel();
		finish(tr::lng_channel_feed_failed(tr::now));
	}) {
	}

	void start(const QString &input) {
		if (_running || !EnhancedSettings::ChannelFeedEnabled()) {
			return;
		}
		_lines = input.split('\n', Qt::SkipEmptyParts);
		_lines.removeIf([](const QString &line) { return line.trimmed().isEmpty(); });
		_report.clear();
		_running = true;
		next();
	}

	void addPeer(PeerId id) {
		_running = true;
		_line = tr::lng_channel_feed_save(tr::now);
		_timer.callOnce(20000);
		check(id);
	}

	void stop() {
		_timer.cancel();
		_running = false;
		_lines.clear();
		if (_request) {
			_api.request(base::take(_request)).cancel();
		}
		if (base::take(_changed)) {
			_settings->save(false);
		}
	}

private:
	void next() {
		if (!_running || _lines.empty() || !EnhancedSettings::ChannelFeedEnabled()) {
			stop();
			return;
		}
		_line = _lines.takeFirst().trimmed();
		_address = Api::ParseFeedAddress(_line);
		_output->setText(_report + _line + u" — "_q + tr::lng_contacts_loading(tr::now));
		const auto owner = &_settings->session()->data();
		const auto fail = [=](const MTP::Error &error) { failed(error); };
		_timer.callOnce(20000);
		if (_preview && _address.username.isEmpty()) {
			finish(tr::lng_channel_feed_invalid(tr::now));
		} else if (const auto id = _address.id) {
			if (_settings->sources.contains(id)) {
				finish(tr::lng_channel_feed_duplicate(tr::now));
				return;
			}
			const auto channel = owner->channelLoaded(peerToChannel(id));
			if (channel && Api::FeedAccessible(channel)) {
				check(id);
				return;
			}
			_request = _api.request(MTPchannels_GetChannels(
				MTP_vector<MTPInputChannel>(1, MTP_inputChannel(
					MTP_long(peerToChannel(id).bare),
					MTP_long(0)))
			)).done([=](const MTPmessages_Chats &result) {
				result.match([&](const auto &data) {
					const auto peer = owner->processChats(data.vchats());
					check((peer && peer->id == id) ? id : PeerId());
				});
			}).fail(fail).handleFloodErrors().send();
		} else if (!_address.username.isEmpty()) {
			_request = _api.request(MTPcontacts_ResolveUsername(
				MTP_flags(0),
				MTP_string(_address.username),
				MTP_string()
			)).done([=](const MTPcontacts_ResolvedPeer &result) {
				const auto &data = result.c_contacts_resolvedPeer();
				owner->processChats(data.vchats());
				check(peerFromMTP(data.vpeer()));
			}).fail(fail).handleFloodErrors().send();
		} else {
			finish(tr::lng_channel_feed_invalid(tr::now));
		}
	}

	void check(PeerId id) {
		const auto owner = &_settings->session()->data();
		const auto channel = peerIsChannel(id)
			? owner->channelLoaded(peerToChannel(id))
			: nullptr;
		if (_preview && channel && (!Api::FeedAccessible(channel)
			|| channel->username().isEmpty())) {
			finish(tr::lng_channel_feed_restricted(tr::now));
		} else if (!channel || !Api::FeedAccessible(channel)) {
			finish(_address.id
				? tr::lng_channel_feed_try_link(tr::now)
				: tr::lng_channel_feed_unavailable(tr::now));
		} else if (!_preview && _settings->sources.contains(id)) {
			finish(tr::lng_channel_feed_duplicate(tr::now));
		} else if (!_preview && channel->amIn() && channel->isBroadcast()) {
			add(channel, -1);
		} else {
			const auto target = _preview ? _address.message : 0;
			_request = _api.request(MTPmessages_GetHistory(
				channel->input(),
				MTP_int(target ? target + 1 : 0),
				MTP_int(0),
				MTP_int(0),
				MTP_int(1),
				MTP_int(0),
				MTP_int(0),
				MTP_long(0)
			)).done([=](const MTPmessages_Messages &result) {
				result.match([&](const MTPDmessages_messagesNotModified &) {
					finish(tr::lng_channel_feed_failed(tr::now));
				}, [&](const auto &data) {
					owner->processChats(data.vchats());
					if (!Api::FeedAccessible(channel)) {
						finish(tr::lng_channel_feed_restricted(tr::now));
						return;
					}
					auto latest = 0;
					auto position = Data::MaxMessagePosition;
					for (const auto &message : data.vmessages().v) {
						if (message.type() == mtpc_messageEmpty) {
							continue;
						}
						if (PeerFromMessage(message) != id) {
							finish(tr::lng_channel_feed_unavailable(tr::now));
							return;
						}
						const auto msg = IdFromMessage(message);
						latest = std::max(latest, int(msg.bare));
						if (target && msg == target && message.type() == mtpc_message
							&& msg > channel->availableMinId() && DateFromMessage(message)) {
							position = { FullMsgId(id, msg), DateFromMessage(message) };
						}
					}
					if (target && position == Data::MaxMessagePosition) {
						finish(tr::lng_channel_feed_missing(tr::now));
					} else if (_preview) {
						_timer.cancel();
						_request = 0;
						_running = false;
						_preview(Api::FeedSourceFrom(channel), position, target);
					} else {
						add(channel, channel->amIn() ? -1 : latest);
					}
				});
			}).fail([=](const MTP::Error &error) {
				failed(error);
			}).handleFloodErrors().send();
		}
	}

	void add(not_null<ChannelData*> channel, int latest) {
		if (!Api::FeedAccessible(channel)) {
			finish(tr::lng_channel_feed_unavailable(tr::now));
			return;
		}
		auto source = Api::FeedSourceFrom(channel);
		if (!source.group) {
			source.unread.baseline = latest;
		}
		if (_settings->sources.emplace(channel->id, std::move(source)).second) {
			_changed = true;
			finish(tr::lng_channel_feed_added(tr::now) + u" · "_q + channel->name());
		} else {
			finish(tr::lng_channel_feed_duplicate(tr::now));
		}
	}

	void failed(const MTP::Error &error) {
		if (MTP::IsFloodError(error)) {
			const auto wait = tr::lng_channel_feed_wait(
				tr::now,
				lt_seconds,
				error.type().section('_', -1));
			_lines.prepend(_line);
			for (const auto &line : _lines) {
				_report += line + u" — "_q + wait + '\n';
			}
			_lines.clear();
			_output->setText(_report);
			_request = 0;
			stop();
		} else if (_preview && (error.type() == u"CHANNEL_PRIVATE"_q
			|| error.type() == u"USER_BANNED_IN_CHANNEL"_q
			|| error.type() == u"CHANNEL_PUBLIC_GROUP_NA"_q)) {
			finish(tr::lng_channel_feed_restricted(tr::now));
		} else if (_preview && error.type() == u"MESSAGE_ID_INVALID"_q) {
			finish(tr::lng_channel_feed_missing(tr::now));
		} else if (_preview && (error.type() == u"USERNAME_INVALID"_q
			|| error.type() == u"USERNAME_NOT_OCCUPIED"_q)) {
			finish(tr::lng_channel_feed_unavailable(tr::now));
		} else {
			finish(_address.id
				? tr::lng_channel_feed_try_link(tr::now)
				: tr::lng_channel_feed_failed(tr::now));
		}
	}

	void finish(const QString &status) {
		_timer.cancel();
		_request = 0;
		_report += _line + u" — "_q + status + '\n';
		_output->setText(_report);
		if (_lines.empty()) {
			stop();
		} else {
			crl::on_main(this, [=] { next(); });
		}
	}

	const SettingsPtr _settings;
	const not_null<Ui::FlatLabel*> _output;
	Preview _preview;
	Api::FeedAddress _address;
	QStringList _lines;
	QString _line;
	QString _report;
	bool _running = false;
	bool _changed = false;
	mtpRequestId _request = 0;
	MTP::Sender _api;
	base::Timer _timer;

};

void ShowBatch(Controller controller, SettingsPtr settings) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		box->setTitle(tr::lng_channel_feed_batch());
		const auto content = box->verticalLayout();
		box->addRow(object_ptr<Ui::FlatLabel>(
			content, tr::lng_channel_feed_hint(), st::boxLabel), st::boxRowPadding);
		Ui::AddSkip(content);
		const auto input = box->addRow(object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine,
			tr::lng_channel_feed_input()), st::boxRowPadding);
		input->setInputMethodHints(Qt::ImhUrlCharactersOnly
			| Qt::ImhNoAutoUppercase
			| Qt::ImhNoPredictiveText);
		input->setMinHeight(st::defaultInputField.heightMax);
		Ui::AddSkip(content);
		const auto output = box->addRow(
			object_ptr<Ui::FlatLabel>(content, st::boxLabel),
			st::boxRowPadding);
		const auto batch = box->lifetime().make_state<Batch>(settings, output);
		box->boxClosing() | rpl::on_next([=] { batch->stop(); }, box->lifetime());
		box->setFocusCallback([=] { input->setFocusFast(); });
		box->addButton(tr::lng_channel_feed_add(), [=] {
			batch->start(input->getLastText().trimmed());
		});
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
	}));
}

void SelectSources(
		Controller controller,
		SettingsPtr settings,
		Selection initial,
		Fn<void(Selection)> done) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		const auto removing = !done;
		box->setTitle(removing
			? tr::lng_channel_feed_remove()
			: tr::lng_channel_feed_choose());
		const auto content = box->verticalLayout();
		const auto selected = box->lifetime().make_state<Selection>(initial);
		if (removing) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				content,
				tr::lng_channel_feed_remove_about(),
				st::boxLabel), st::boxRowPadding);
		}
		const auto search = box->addRow(object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			tr::lng_channel_feed_find()), st::boxRowPadding);
		const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(content));
		rpl::single(rpl::empty) | rpl::then(search->changes()) | rpl::on_next([=] {
			rows->clear();
			const auto query = search->getLastText().trimmed();
			for (const auto &[id, source] : settings->sources) {
				const auto text = (source.group
					? tr::lng_channel_feed_group(tr::now) + u" · "_q
					: QString()) + source.title + (source.username.isEmpty()
					? QString()
					: u"  @"_q + source.username);
				if (!text.contains(query, Qt::CaseInsensitive)) {
					continue;
				}
				const auto button = Settings::AddButtonWithIcon(
					rows,
					rpl::single(text),
					st::settingsButtonNoIcon
				);
				button->toggleOn(rpl::single(selected->contains(id)))->toggledChanges(
				) | rpl::on_next([selected, peer = id](bool checked) {
					if (checked) {
						selected->emplace(peer);
					} else {
						selected->erase(peer);
					}
				}, button->lifetime());
			}
		}, box->lifetime());
		box->addButton(removing ? tr::lng_box_delete() : tr::lng_settings_save(), [=] {
			if (done) {
				done(*selected);
			} else {
				for (const auto id : *selected) {
					settings->sources.erase(id);
				}
				settings->save(false);
			}
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowCategory(
		Controller controller,
		SettingsPtr settings,
		Api::FeedCategory existing = Api::FeedCategory()) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		const auto exists = !existing.id.isEmpty();
		box->setTitle(exists
			? tr::lng_channel_feed_edit()
			: tr::lng_channel_feed_new());
		box->setWidth(st::boxWideWidth);
		const auto content = box->verticalLayout();
		const auto emoji = box->lifetime().make_state<rpl::variable<QString>>(
			existing.emoji);
		const auto name = content->add(
			object_ptr<Ui::InputField>(
				content,
				st::defaultInputField,
				tr::lng_channel_feed_name(),
				existing.name),
			st::boxRowPadding);
		name->setMaxLength(32);
		Ui::AddSkip(content);
		const auto emojiButton = Settings::AddButtonWithLabel(
			content,
			tr::lng_channel_feed_emoji(),
			emoji->value() | rpl::map([](const QString &value) {
				return value.startsWith(u"custom:"_q)
					? tr::lng_channel_feed_custom(tr::now)
					: value;
			}),
			st::settingsButtonNoIcon);
		const auto holder = box->lifetime().make_state<
			base::unique_qptr<ChatHelpers::TabbedPanel>>();
		emojiButton->setClickedCallback([=] {
			if (!*holder) {
				using Selector = ChatHelpers::TabbedSelector;
				*holder = base::make_unique_q<ChatHelpers::TabbedPanel>(
					box->getDelegate()->outerContainer(),
					ChatHelpers::TabbedPanelDescriptor{
						.ownedSelector = object_ptr<Selector>(
							nullptr,
							ChatHelpers::TabbedSelectorDescriptor{
								.show = controller->uiShow(),
								.st = st::defaultComposeControls.tabbed,
								.level = Window::GifPauseReason::Layer,
								.mode = Selector::Mode::EmojiOnly,
							}),
					});
				const auto panel = holder->get();
				panel->setDesiredHeightValues(
					1.,
					st::emojiPanMinHeight / 2,
					st::emojiPanMinHeight);
				panel->setDropDown(true);
				panel->hide();
				const auto choose = [=](QString text) {
					*emoji = (emoji->current() == text) ? QString() : text;
					panel->hideAnimated();
				};
				panel->selector()->emojiChosen(
				) | rpl::on_next([=](ChatHelpers::EmojiChosen data) {
					choose(data.emoji->text());
				}, panel->lifetime());
				panel->selector()->customEmojiChosen(
				) | rpl::on_next([=](ChatHelpers::FileChosen data) {
					choose(u"custom:"_q + QString::number(data.document->id));
				}, panel->lifetime());
			}
			const auto panel = holder->get();
			const auto global = emojiButton->mapToGlobal(
				QPoint(emojiButton->width(), emojiButton->height()));
			const auto local = panel->parentWidget()->mapFromGlobal(global);
			panel->moveTopRight(local.y(), local.x());
			panel->toggleAnimated();
		});
		const auto selected = box->lifetime().make_state<
			rpl::variable<Selection>>(existing.channels);
		Settings::AddButtonWithLabel(
			content,
			tr::lng_channel_feed_choose(),
			selected->value() | rpl::map([](const Selection &channels) {
				return QString::number(channels.size());
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			SelectSources(controller, settings, selected->current(),
				crl::guard(box, [=](Selection result) {
					*selected = std::move(result);
				}));
		});
		Ui::AddSkip(content);
		box->setFocusCallback([=] { name->setFocusFast(); });
		box->addButton(tr::lng_settings_save(), [=] {
			const auto title = name->getLastText().trimmed();
			if (title.isEmpty()) {
				name->showError();
				return;
			}
			auto &tabs = settings->categories;
			auto tab = Api::FeedCategory{
				.id = exists
					? existing.id
					: QUuid::createUuid().toString(QUuid::WithoutBraces),
				.name = title,
				.emoji = emoji->current(),
				.channels = selected->current(),
			};
			if (!exists) {
				tabs.push_back(std::move(tab));
			} else if (const auto i = ranges::find(tabs, tab.id, &Api::FeedCategory::id)
				; i != end(tabs)) {
				*i = std::move(tab);
			}
			settings->save(true);
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		if (exists) {
			box->addLeftButton(tr::lng_box_delete(), [=] {
				std::erase_if(settings->categories, [&](const Api::FeedCategory &tab) {
					return tab.id == existing.id;
				});
				settings->save(true);
				box->closeBox();
			});
		}
	}));
}

}

void ShowPreviewInput(Controller controller) {
	const auto settings = controller->session().channelFeedSettings();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		box->setTitle(tr::lng_channel_feed_preview());
		const auto content = box->verticalLayout();
		const auto input = box->addRow(object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			tr::lng_channel_feed_preview_hint()), st::boxRowPadding);
		input->setInputMethodHints(Qt::ImhUrlCharactersOnly
			| Qt::ImhNoAutoUppercase
			| Qt::ImhNoPredictiveText);
		const auto output = box->addRow(
			object_ptr<Ui::FlatLabel>(content, st::boxLabel),
			st::boxRowPadding);
		const auto batch = box->lifetime().make_state<Batch>(settings, output, [=](
				Api::FeedSource source,
				Data::MessagePosition position,
				int message) {
			crl::on_main(controller, [=] {
				if (EnhancedSettings::ChannelFeedEnabled()) {
					ShowNativePreview(controller, source, position, message);
				}
			});
			box->closeBox();
		});
		box->boxClosing() | rpl::on_next([=] { batch->stop(); }, box->lifetime());
		input->changes() | rpl::on_next([=] {
			batch->stop();
			output->setText(QString());
		}, box->lifetime());
		box->setFocusCallback([=] { input->setFocusFast(); });
		const auto submit = [=] {
			const auto text = input->getLastText().trimmed();
			if (Api::ParseFeedAddress(text).username.isEmpty()) {
				output->setText(tr::lng_channel_feed_invalid(tr::now));
			} else {
				batch->start(text);
			}
		};
		input->submits() | rpl::on_next(submit, box->lifetime());
		box->addButton(tr::lng_channel_feed_preview(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->addLeftButton(tr::lng_channel_feed_web(), [=] {
			const auto address = Api::ParseFeedAddress(input->getLastText());
			if (address.username.isEmpty()) {
				output->setText(tr::lng_channel_feed_invalid(tr::now));
				return;
			}
			batch->stop();
			ShowWebPreview(controller, address);
		});
	}));
}

void AddPreview(Controller controller, PeerId id) {
	const auto settings = controller->session().channelFeedSettings();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		box->setTitle(tr::lng_channel_feed_save());
		const auto output = box->addRow(object_ptr<Ui::FlatLabel>(
			box->verticalLayout(),
			tr::lng_contacts_loading(),
			st::boxLabel), st::boxRowPadding);
		const auto batch = box->lifetime().make_state<Batch>(settings, output);
		box->boxClosing() | rpl::on_next([=] { batch->stop(); }, box->lifetime());
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
		batch->addPeer(id);
	}));
}

void ShowSettings(Controller controller) {
	if (!EnhancedSettings::ChannelFeedEnabled()) {
		return;
	}
	const auto settings = controller->session().channelFeedSettings();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		WatchBox(box);
		box->setTitle(tr::lng_channel_feed_sources());
		const auto content = box->verticalLayout();
		const auto button = [=](rpl::producer<QString> title, Fn<void()> callback) {
			Settings::AddButtonWithIcon(
				content,
				std::move(title),
				st::settingsButtonNoIcon
			)->setClickedCallback(std::move(callback));
		};
		button(tr::lng_channel_feed_joined(), [=] { ShowJoined(controller, settings); });
		button(tr::lng_channel_feed_batch(), [=] { ShowBatch(controller, settings); });
		const auto remove = Settings::AddButtonWithLabel(
			content,
			tr::lng_channel_feed_remove(),
			rpl::single(rpl::empty) | rpl::then(settings->changes()) | rpl::map([=] {
				return QString::number(settings->sources.size());
			}),
			st::settingsButtonNoIcon);
		remove->setClickedCallback([=] { SelectSources(controller, settings, {}, {}); });
		Ui::AddSkip(content);
		const auto toggle = [=](rpl::producer<QString> title, bool *flag) {
			Settings::AddButtonWithIcon(
				content,
				std::move(title),
				st::settingsButtonNoIcon
			)->toggleOn(rpl::single(*flag))->toggledChanges(
			) | rpl::on_next([=](bool value) {
				*flag = value;
				settings->save(false);
			}, box->lifetime());
		};
		toggle(tr::lng_channel_feed_wide(), &settings->wide);
		toggle(tr::lng_channel_feed_counter(), &settings->counter);
		if (EnhancedSettings::ChannelFeedCategoriesEnabled()) {
			Ui::AddSkip(content);
			button(tr::lng_channel_feed_new(), [=] { ShowCategory(controller, settings); });
			const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(content));
			rpl::single(rpl::empty) | rpl::then(settings->changes()) | rpl::on_next([=] {
				rows->clear();
				for (const auto &tab : settings->categories) {
					Settings::AddButtonWithLabel(
						rows,
						rpl::single(tab.name),
						rpl::single(QString::number(tab.channels.size())),
						st::settingsButtonNoIcon
					)->setClickedCallback([=, category = tab] {
						ShowCategory(controller, settings, category);
					});
				}
			}, box->lifetime());
		}
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
	}));
}

}
