#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

class PeerData;

namespace Info::Profile {

[[nodiscard]] MediaTabDescriptor MakeMembersTabDescriptor(
	not_null<PeerData*> peer,
	rpl::producer<bool> shown);

} // namespace Info::Profile
