#pragma once

namespace Wallet {

struct TransferItem;

void ReadOnchainGiftAction(
	TransferItem &result,
	const MTPWalletOnchainGiftAction &action);

} // namespace Wallet
