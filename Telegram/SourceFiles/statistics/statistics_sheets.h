#pragma once

#include "statistics/statistics_xlsx.h"

namespace Data {
struct AnyStatistics;
struct StatisticalGraph;
} // namespace Data

namespace Statistic {

[[nodiscard]] std::vector<Xlsx::Sheet> Sheets(
	const Data::AnyStatistics &stats,
	const Data::StatisticalGraph &pollVotes);

} // namespace Statistic
