#pragma once

namespace Ui {
enum class TouchScrollState;
} // namespace Ui

namespace HistoryView {

void UpdateTouchSpeed(
	QPoint &speed,
	crl::time &speedTime,
	QPoint &prevPos,
	bool &prevPosValid,
	QPoint pos,
	Ui::TouchScrollState state);

} // namespace HistoryView
