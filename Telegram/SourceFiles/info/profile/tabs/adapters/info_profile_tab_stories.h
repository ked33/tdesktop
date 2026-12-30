#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

namespace Info::Profile {

[[nodiscard]] MediaTabDescriptor MakeStoriesTabDescriptor(
	not_null<PeerData*> peer);

} // namespace Info::Profile
