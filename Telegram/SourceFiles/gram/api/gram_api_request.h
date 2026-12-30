#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <optional>

namespace Gram {

struct HttpRequest {
	bool post = false;
	QString endpoint;
	QString query;
	QByteArray payload;
};

struct ApiError {
	int code = 0;
	QString message;
};

[[nodiscard]] std::optional<ApiError> ParseApiError(
	const QByteArray &json);

} // namespace Gram

namespace Gram::ApiDetails {

[[nodiscard]] QString PercentEncoded(const QString &value);

} // namespace Gram::ApiDetails
