#pragma once

namespace Tgw {

void PostToRenderThread(Fn<void()> task);
[[nodiscard]] bool RenderThreadStarted();
[[nodiscard]] bool OnRenderThread();
[[nodiscard]] bool RenderThreadBarrier(Fn<void()> done);
void FinishRenderThread(Fn<void()> last);

} // namespace Tgw
