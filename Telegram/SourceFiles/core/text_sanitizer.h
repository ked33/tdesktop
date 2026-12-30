#pragma once

#include <QtCore/QString>

struct TextWithEntities;

namespace Core {

void FilterZalgo(QString &text);
void FilterZalgo(TextWithEntities &text);

} // namespace Core
