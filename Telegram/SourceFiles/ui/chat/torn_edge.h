#pragma once

namespace Ui {

struct TornEdgeCache {
	int width = 0;
	QImage maskTop;
	QImage maskBottom;
	QImage patternCacheTop;
	QImage patternCacheBottom;
	QImage solidCacheTop;
	QImage solidCacheBottom;
	QColor solidColorTop;
	QColor solidColorBottom;
};

void ValidateTornEdges(TornEdgeCache &cache, int width);

} // namespace Ui
