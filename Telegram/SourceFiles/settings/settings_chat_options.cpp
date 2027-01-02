#include "settings/settings_chat_options.h"
#include "base/weak_ptr.h"
#include "ui/layers/show.h"

#include "core/chat_options.h"
#include "data/components/local_chats.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_builder.h"
#include "settings/settings_chat_cleanup.h"
#include "settings/settings_enhanced.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using EnhancedSettings::ChatOption;

template <typename Callback>
void ForEachChatOption(Callback callback) {
	callback(ChatOption::LocalPins,
		u"enhanced/local_extra_pins"_q,
		&tr::lng_local_extra_pins);
	callback(ChatOption::Reading,
		u"enhanced/restore_reading_position"_q,
		&tr::lng_restore_reading_position);
	callback(ChatOption::Online,
		u"enhanced/sender_online_badge"_q,
		&tr::lng_sender_online_badge);
	callback(ChatOption::Exact,
		u"enhanced/exact_message_counters"_q,
		&tr::lng_exact_message_counters);
	callback(ChatOption::Forwards,
		u"enhanced/show_forward_count"_q,
		&tr::lng_show_forward_count);
	callback(ChatOption::ProfileDc,
		u"enhanced/show_profile_dc"_q,
		&tr::lng_show_profile_dc);
}

void LocalPinsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session) {
	const auto local = &session->data().localChats();
	box->setTitle(tr::lng_local_pins_manage());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		tr::lng_local_pins_about(),
		st::boxLabel));
	const auto rows = box->addRow(
		object_ptr<Ui::VerticalLayout>(box),
		style::margins());
	const auto clear = box->addLeftButton(tr::lng_local_pins_clear(), [=] {
		box->uiShow()->showBox(Ui::MakeConfirmBox({
			.text = tr::lng_local_pins_confirm(),
			.confirmed = [=, weak = base::make_weak(box)](Fn<void()> close) {
				close();
				if (weak) {
					local->clearPins();
				}
			},
			.confirmText = tr::lng_local_pins_clear(),
		}));
	});
	local->pinsValue() | rpl::on_next([=] {
		rows->clear();
		const auto &pins = local->pins();
		clear->setDisabled(pins.empty());
		if (pins.empty()) {
			rows->add(object_ptr<Ui::FlatLabel>(
				rows,
				tr::lng_local_pins_empty(),
				st::boxLabel), st::boxRowPadding);
		}
		for (const auto id : pins) {
			const auto peer = session->data().peerLoaded(id);
			const auto history = session->data().historyLoaded(id);
			const auto listed = history && history->inChatList();
			const auto row = AddButtonWithLabel(
				rows,
				rpl::single(peer ? peer->name() : QString::number(id.value)),
				listed ? rpl::single(QString()) : tr::lng_local_pins_missing(),
				st::settingsButtonNoIcon);
			row->setClickedCallback([=] {
				crl::on_main(box, [=] { local->unpin(id); });
			});
		}
		rows->resizeToWidth(box->width());
	}, rows->lifetime());
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
}

} // namespace

void Enhanced::setupChatOptions(not_null<Ui::VerticalLayout*> container) {
	const auto window = controller();
	const auto session = &window->session();
	ForEachChatOption([&](
			ChatOption option,
			const QString &id,
			const tr::phrase<> *title) {
		trackSearch(AddButtonWithIcon(
			container,
			(*title)(),
			st::settingsButtonNoIcon), id
		)->toggleOn(EnhancedSettings::ChatOptionValue(option)
		)->toggledChanges() | rpl::on_next([=](bool enabled) {
			EnhancedSettings::SetChatOption(option, enabled);
		}, container->lifetime());
		if (option == ChatOption::LocalPins) {
			const auto local = &session->data().localChats();
			trackSearch(AddButtonWithLabel(
				container,
				tr::lng_local_pins_manage(),
				local->pinsValue() | rpl::map([=] {
					return QString::number(int(local->pins().size()));
				}),
				st::settingsButtonNoIcon),
				u"enhanced/local_pins_manage"_q
			)->addClickHandler([=] {
				window->show(Box(LocalPinsBox, session));
			});
		}
	});
	trackSearch(AddButtonWithIcon(
		container,
		tr::lng_chat_cleanup(),
		st::settingsButtonNoIcon),
		u"enhanced/chat_cleanup"_q
	)->addClickHandler([=] {
		ShowChatCleanup(window);
	});
}

void AddChatOptionsSearch(Builder::SectionBuilder &builder) {
	ForEachChatOption([&](
			ChatOption option,
			const QString &id,
			const tr::phrase<> *title) {
		builder.add(nullptr, [=] {
			return Builder::SearchEntry{
				.id = id,
				.title = (*title)(tr::now),
				.checkIcon = EnhancedSettings::Enabled(option)
					? Builder::SearchEntryCheckIcon::Checked
					: Builder::SearchEntryCheckIcon::Unchecked,
			};
		});
	});
	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/local_pins_manage"_q,
			.title = tr::lng_local_pins_manage(tr::now),
		};
	});
	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/chat_cleanup"_q,
			.title = tr::lng_chat_cleanup(tr::now),
			.keywords = {
				tr::lng_chat_cleanup_deleted(tr::now),
				tr::lng_chat_cleanup_bots(tr::now),
				tr::lng_chat_cleanup_groups(tr::now),
			},
		};
	});
}

} // namespace Settings
