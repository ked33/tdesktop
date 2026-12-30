#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Speech {

[[nodiscard]] bool LiveTextEnabled();
void SetLiveTextEnabled(bool enabled);
[[nodiscard]] rpl::producer<bool> LiveTextEnabledChanges();

void SetVoiceCloudChosen(bool cloud);
[[nodiscard]] bool VoiceOnDevice(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<bool> VoiceOnDeviceValue(
	not_null<Main::Session*> session);

[[nodiscard]] std::vector<QString> EnabledLanguages();
void SetEnabledLanguages(const std::vector<QString> &bases);

[[nodiscard]] QString PickedVariant(const QString &base);
void SetPickedVariant(const QString &base, const QString &code);

[[nodiscard]] QString RememberedLanguage();
void SetRememberedLanguage(const QString &base);

} // namespace Speech
