#pragma once

#include <QtCore/QTranslator>

namespace Lang {

class Translator : public QTranslator {
public:
	QString translate(const char *context, const char *sourceText, const char *disambiguation = 0, int n = -1) const override;

};

} // namespace Lang
