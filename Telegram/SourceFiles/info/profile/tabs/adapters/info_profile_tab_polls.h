#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

namespace Info::Profile {

[[nodiscard]] MediaTabDescriptor MakePollsTabDescriptor(
	rpl::producer<bool> shown);

} // namespace Info::Profile
