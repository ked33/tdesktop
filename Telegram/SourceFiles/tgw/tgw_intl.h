#pragma once

namespace twidget {
class IntlProvider;
class Json;
} // namespace twidget

namespace Tgw {

[[nodiscard]] QString UiLanguageTag();
[[nodiscard]] std::shared_ptr<twidget::IntlProvider> CreateIntl();
[[nodiscard]] std::shared_ptr<twidget::IntlProvider> CreateHostIntl();
[[nodiscard]] bool BasicCanConvert(const twidget::Json &value);

} // namespace Tgw
