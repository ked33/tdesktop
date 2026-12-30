#pragma once

namespace Data {

enum class StickerSuggestions {
	All,
	MySets,
	None,
};

[[nodiscard]] StickerSuggestions GetStickerSuggestions();
[[nodiscard]] rpl::producer<StickerSuggestions> StickerSuggestionsValue();
void SetStickerSuggestions(StickerSuggestions value);

[[nodiscard]] bool DynamicPackOrder();
[[nodiscard]] rpl::producer<bool> DynamicPackOrderValue();
void SetDynamicPackOrder(bool enabled);

} // namespace Data
