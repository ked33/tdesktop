#pragma once

#include "core/launcher.h"

namespace Platform {

class Launcher : public Core::Launcher {
public:
	Launcher(int argc, char *argv[]);

private:
	void initHook() override;

	bool launchUpdater(UpdaterLaunch action) override;

};

} // namespace Platform
