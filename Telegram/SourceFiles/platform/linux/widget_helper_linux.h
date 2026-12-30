#pragma once

namespace Platform::WidgetHelper {

#ifdef Q_OS_LINUX
void Hold();
#else // Q_OS_LINUX
inline void Hold() {
}
#endif // Q_OS_LINUX

} // namespace Platform::WidgetHelper
