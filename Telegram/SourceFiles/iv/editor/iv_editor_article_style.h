#pragma once

#include "styles/style_iv.h"

class QTextDocument;

namespace Iv::Editor {

[[nodiscard]] style::Markdown CreateEditorMarkdownStyle();

[[nodiscard]] const style::margins &EditorBodyPadding();

[[nodiscard]] int MaxVisualLineWidth(not_null<const QTextDocument*> document);

[[nodiscard]] int MaxVisualLineWidthForWidth(
	not_null<const QTextDocument*> document,
	int width);

} // namespace Iv::Editor
