#pragma once

#include "base/object_ptr.h"

class PeerData;

namespace Data {
class ForumTopic;
class SavedSublist;
} // namespace Data

namespace Ui {
class MultiSlideTracker;
class RpWidget;
template <typename Widget>
class SlideWrap;
} // namespace Ui

namespace Info {
class Controller;
} // namespace Info

namespace Info::Profile {

[[nodiscard]] object_ptr<Ui::SlideWrap<Ui::RpWidget>> SetupSharedMediaClassic(
	not_null<Ui::RpWidget*> parent,
	not_null<Controller*> controller,
	not_null<PeerData*> peer,
	Data::ForumTopic *topic,
	Data::SavedSublist *sublist,
	PeerData *migrated,
	Ui::MultiSlideTracker &tracker);

} // namespace Info::Profile
