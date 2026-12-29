/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

struct TextWithEntities;

namespace Core {

void FilterZalgo(QString &text);
void FilterZalgo(TextWithEntities &text);

} // namespace Core
