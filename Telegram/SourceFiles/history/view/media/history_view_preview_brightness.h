#pragma once

class QImage;
class QColor;

namespace HistoryView {

[[nodiscard]] bool PreviewBrightnessEnabled();
[[nodiscard]] int PreviewBrightnessPercent();

[[nodiscard]] int PreviewBrightnessKey();

void ApplyPreviewBrightness(QImage &image);
[[nodiscard]] QColor PreviewBrightnessColor(QColor color);

} // namespace HistoryView
