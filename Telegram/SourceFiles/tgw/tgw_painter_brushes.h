#pragma once

#include "core/src/display_list.h"

#include <QtGui/QBrush>
#include <QtGui/QPen>

namespace Tgw {

[[nodiscard]] QColor ToColor(twlite::Color color);
[[nodiscard]] QBrush SolidBrush(twlite::Color color);
[[nodiscard]] QBrush BackgroundBrush(const twlite::Command &command);
[[nodiscard]] QBrush PathBrush(const twlite::Path &path);
[[nodiscard]] int64 StrokeStops(const twlite::Path &path);
[[nodiscard]] float64 MiterLimit(const twlite::Path &path);
[[nodiscard]] QPen PathPen(const twlite::Path &path);

} // namespace Tgw
