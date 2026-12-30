#pragma once

#include "info/profile/tabs/info_profile_tab_content.h"
#include "storage/storage_shared_media.h"

namespace Info::Profile {

extern const char kOptionProfileMediaTabsExpanded[];

[[nodiscard]] bool MediaTabsExpanded();
[[nodiscard]] rpl::producer<bool> MediaTabsExpandedValue();
void SetMediaTabsExpanded(bool expanded);

[[nodiscard]] QString MediaTabId(Storage::SharedMediaType type);

[[nodiscard]] MediaTabDescriptor MakeMediaTabDescriptor(
	Storage::SharedMediaType type,
	rpl::producer<bool> shown);

} // namespace Info::Profile
