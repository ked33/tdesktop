#pragma once

namespace style {
class palette;
} // namespace style

namespace Ui {

struct BubblesReadabilityArgs {
	bool dark = false;
	std::vector<QColor> outgoingGradient;
	bool deriveOutgoingSelection = false;
	const style::palette *reference = nullptr;
};

// With a reference palette the floors never exceed the reference's own.
void EnsureBubblesReadable(
	const style::palette &palette,
	const BubblesReadabilityArgs &args);

[[nodiscard]] bool IsDarkPalette(const style::palette &palette);

[[nodiscard]] QColor EnsurePeerNameReadable(
	const QColor &color,
	const QColor &background,
	bool dark);

[[nodiscard]] std::vector<QColor> DarkenUnderWhiteText(
	std::vector<QColor> colors);

} // namespace Ui
