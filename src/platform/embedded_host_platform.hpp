#pragma once

#include <cstdint>

namespace gauderio::ui {

class ApplicationContext;
class EmbeddedPluginHostBridge;

namespace detail {

#if !defined(_WIN32)
void* createEmbeddedPlatformChild(void* parentHandle,
                                  int32_t logicalW,
                                  int32_t logicalH,
                                  float& ioDpiScale,
                                  EmbeddedPluginHostBridge* owner,
                                  ApplicationContext* ctx,
                                  void** outPlatformState);

void resizeEmbeddedPlatformChild(void* platformState, int32_t logicalW, int32_t logicalH, float dpiScale);
void pumpEmbeddedPlatformEvents(void* platformState);
[[nodiscard]] int getEmbeddedPlatformEventFd(const void* platformState) noexcept;
void destroyEmbeddedPlatformChild(void* platformState);
[[nodiscard]] void* getEmbeddedPlatformChildHandle(const void* platformState) noexcept;
#endif

} // namespace detail
} // namespace gauderio::ui
