#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace IWXMVM::ClipClock {
constexpr float Rate(float speed) { return std::max(speed, 0.0f); }
constexpr std::uint32_t CappedElapsed(std::uint32_t tick, std::uint32_t start, std::uint32_t cap) {
    return tick >= start ? std::min(tick - start, cap) : 0u;
}
// Keep float pose and double loop paths separate: rounding at a loop boundary is observable.
constexpr float PoseSeconds(float offset, float speed, std::uint32_t elapsed) {
    return offset + static_cast<float>(elapsed) / 1000.0f * Rate(speed);
}
constexpr double LoopSeconds(float offset, float speed, double elapsed) {
    return offset + elapsed / 1000.0 * Rate(speed);
}
constexpr double ReloadWindowSeconds(float offset, float speed, std::uint32_t elapsed) {
    return elapsed / 1000.0 * speed + offset;
}
// Callers still own source-range checks and the positive-rate gate.
inline float FirstCueOffsetMs(float sourceDelta, float positiveSpeed) {
    return std::ceil(sourceDelta / positiveSpeed * 1000.0f - 0.001f);
}
}
