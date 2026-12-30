#pragma once

#include "ui/layers/generic_box.h"

void AboutBox(not_null<Ui::GenericBox*> box);
void ArchiveHintBox(
	not_null<Ui::GenericBox*> box,
	bool unarchiveOnNewMessage,
	Fn<void()> onUnarchive);

QString telegramFaqLink();
// The full form ends with the git commit hash; the short one omits it.
QString currentVersionText(bool withArchitecture = true);
QString currentVersionShortText();
