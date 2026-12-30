#pragma once

#include <QtCore/QString>

namespace Raw {

struct GeoBounds {
	double minLat = 0.;
	double minLon = 0.;
	double maxLat = 0.;
	double maxLon = 0.;
};

[[nodiscard]] const base::flat_map<QString, GeoBounds> &CountryBounds();

} // namespace Raw
