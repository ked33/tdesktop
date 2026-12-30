#pragma once

#include "base/basic_types.h"
#include "gram/api/gram_api_request.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <optional>

namespace Gram {

struct AddressFunds {
	int64 balanceNano = 0;
	bool neverUsed = false;
};

// The same read the engine refreshes its own account with.
[[nodiscard]] HttpRequest AddressInformationRequest(const QString &address);
[[nodiscard]] std::optional<AddressFunds> ParseAddressFunds(
	const QByteArray &json);

} // namespace Gram
