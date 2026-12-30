#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"

namespace Main {
class Session;
} // namespace Main

namespace Info::Profile {

[[nodiscard]] rpl::producer<TextWithEntities> SavedChatsCountStatus(
	not_null<Main::Session*> session);

[[nodiscard]] MediaTabDescriptor MakeChatsTabDescriptor();

} // namespace Info::Profile
