#pragma once

#include "base/object_ptr.h"

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Ui {

[[nodiscard]] object_ptr<RpWidget> MakeCustomEmojiToastIcon(
	not_null<Main::Session*> session,
	DocumentId emojiId,
	QSize size);

} // namespace Ui
