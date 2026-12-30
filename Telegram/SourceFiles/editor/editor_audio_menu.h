#pragma once

#include "base/unique_qptr.h"

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Editor {

struct AudioTrack;

[[nodiscard]] base::unique_qptr<Ui::PopupMenu> CreateAudioMenu(
	not_null<QWidget*> parent,
	std::shared_ptr<AudioTrack> track,
	Fn<void()> volumeChanged,
	Fn<void()> remove);

} // namespace Editor
