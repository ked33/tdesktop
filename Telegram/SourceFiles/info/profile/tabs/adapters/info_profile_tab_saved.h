#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

class PeerData;

namespace Info::Profile {

[[nodiscard]] MediaTabDescriptor MakeSavedTabDescriptor(
	not_null<PeerData*> peer);

} // namespace Info::Profile
