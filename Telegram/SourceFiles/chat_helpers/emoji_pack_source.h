#pragma once

namespace Ui {
class InputField;
} // namespace Ui

namespace ChatHelpers {

struct FileChosen;

void InsertEmojiFromPicker(
	not_null<Ui::InputField*> field,
	const FileChosen &chosen);
[[nodiscard]] bool HasEmojiFromPack(not_null<Ui::InputField*> field);

} // namespace ChatHelpers
