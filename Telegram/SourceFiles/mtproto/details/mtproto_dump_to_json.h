#pragma once

#include "mtproto/core_types.h"

namespace MTP::details {

[[nodiscard]] QString DumpToJson(const mtpPrime *from, const mtpPrime *end);

} // namespace MTP::details
