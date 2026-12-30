#pragma once

#include "calls/broadcast/calls_broadcast_controller.h"

namespace Calls::Broadcast {

[[nodiscard]] AudioPartInfo ReadAudioPartInfo(const QByteArray &bytes);

} // namespace Calls::Broadcast
