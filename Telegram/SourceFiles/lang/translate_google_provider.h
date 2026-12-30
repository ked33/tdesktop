#pragma once

#include "translate_provider.h"

namespace Main {
class Session;
} // namespace Main

namespace Ui {

[[nodiscard]] std::unique_ptr<TranslateProvider> CreateGoogleTranslateProvider(
	not_null<Main::Session*> session);

} // namespace Ui
