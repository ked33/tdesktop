#pragma once

namespace Platform {

[[nodiscard]] bool WindowTitleChatIconShown();
void SetWindowTitleChatIconShown(bool shown);
[[nodiscard]] rpl::producer<> WindowTitleCustomizationChanges();

} // namespace Platform
