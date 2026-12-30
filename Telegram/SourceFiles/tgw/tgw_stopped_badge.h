#pragma once

namespace style {
struct TgwStoppedBadge;
} // namespace style

namespace Ui {
struct CornersPixmaps;
} // namespace Ui

namespace Tgw {

void PaintStoppedBadge(
	QPainter &p,
	QRect area,
	const style::TgwStoppedBadge &st,
	style::color bg,
	const Ui::CornersPixmaps &corners,
	style::color fg);

} // namespace Tgw
