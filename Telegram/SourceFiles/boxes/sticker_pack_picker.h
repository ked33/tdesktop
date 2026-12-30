#pragma once

class DocumentData;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
enum class StickersType : uchar;
} // namespace Data

void ShowStickerPackPicker(
	std::shared_ptr<ChatHelpers::Show> show,
	Data::StickersType type,
	Fn<void(not_null<DocumentData*>)> chosen);
