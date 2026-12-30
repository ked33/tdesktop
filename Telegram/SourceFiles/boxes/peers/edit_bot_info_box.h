#pragma once

class UserData;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class GenericBox;
} // namespace Ui

[[nodiscard]] rpl::producer<QString> BotInfoUnsavedValue(
	not_null<UserData*> bot);
void EditBotInfoBox(
	not_null<Ui::GenericBox*> box,
	std::shared_ptr<ChatHelpers::Show> show,
	not_null<UserData*> bot);
