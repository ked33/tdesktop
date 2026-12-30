#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Test {

struct LangIdsMigrationReport {
	bool passed = false;
	QStringList failures;
};

[[nodiscard]] LangIdsMigrationReport RunLangIdsMigrationSelfTest();

} // namespace Test
