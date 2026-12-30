#pragma once

#include "translate_provider.h"

namespace Platform {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateTranslateProvider();

[[nodiscard]] bool IsTranslateProviderAvailable();

} // namespace Platform
