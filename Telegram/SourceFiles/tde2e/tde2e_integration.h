#pragma once

namespace TdE2E {

struct UserId;
struct PublicKey;

[[nodiscard]] UserId MakeUserId(not_null<UserData*> user);
[[nodiscard]] UserId MakeUserId(::UserId id);

[[nodiscard]] MTPint256 PublicKeyToMTP(const PublicKey &key);

} // namespace TdE2E
