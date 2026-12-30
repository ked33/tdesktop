#pragma once

#include "base/timer.h"
#include "window/notifications_manager.h"

namespace Ui {
struct PeerUserpicView;
} // namespace Ui

namespace Window::Notifications {

[[nodiscard]] QImage GenerateUserpic(
	not_null<PeerData*> peer,
	Ui::PeerUserpicView &view);

class CachedUserpics : public QObject {
public:
	CachedUserpics();
	~CachedUserpics();

	[[nodiscard]] QString get(
		const InMemoryKey &key,
		not_null<PeerData*> peer,
		Ui::PeerUserpicView &view);

private:
	void clear();
	void clearInMs(int ms);
	crl::time clear(crl::time ms);

	struct Image {
		crl::time until = 0;
		QString path;
	};
	using Images = QMap<InMemoryKey, Image>;
	Images _images;
	bool _someSavedFlag = false;
	base::Timer _clearTimer;

};

} // namespace Window::Notifications
