#pragma once

#include "spellcheck/spellcheck_types.h"

namespace Ui {

[[nodiscard]] inline bool HasTranslationTargetCode(LanguageId id) {
	return (QLocale::languageToCode(id.language()) == id.twoLetterCode());
}

} // namespace Ui
