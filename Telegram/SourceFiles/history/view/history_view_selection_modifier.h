#pragma once

#include "ui/text/text.h"

namespace HistoryView {

struct TextState;

[[nodiscard]] TextSelectType MouseTextSelectType(
	TextSelectType type,
	const TextState &anchor);

} // namespace HistoryView
