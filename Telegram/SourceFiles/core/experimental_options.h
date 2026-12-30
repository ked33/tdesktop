#pragma once

#include <QtCore/QString>
#include <QtCore/QJsonObject>

namespace Core {

[[nodiscard]] QJsonObject ExportExperimentalBackup();

void InitExperimentalOptions(const QString &path);
[[nodiscard]] QString MigrateExperimentalOptions(const QString &json);

} // namespace Core
