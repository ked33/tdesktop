#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

class UserData;

namespace Info::Profile {

[[nodiscard]] MediaTabDescriptor MakeBotMediaPreviewsTab(
	not_null<UserData*> bot);

} // namespace Info::Profile
