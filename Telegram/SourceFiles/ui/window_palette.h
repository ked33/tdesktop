#pragma once

namespace style {
class palette;
} // namespace style

namespace Ui {

class RpWidget;

void SetWindowPalette(
	not_null<RpWidget*> window,
	Fn<const style::palette*(bool child)> resolve);
[[nodiscard]] bool HasWindowPalettes();
[[nodiscard]] const style::palette *WindowPaletteFor(
	not_null<const QWidget*> widget);
void ForceFullPaletteRepaint(not_null<QWidget*> widget);
void RefreshWindowPaletteChild(not_null<QWidget*> child);
void UpdateWindowPaletteChildren(not_null<const QWidget*> window);

} // namespace Ui
