#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
enum class StickersType : uchar;
} // namespace Data

void ShowStickerPackCreator(
	std::shared_ptr<ChatHelpers::Show> show,
	Data::StickersType type);
