#pragma once
#include <climits>

namespace nx::fps {
// The settings file uses zero. Internally the limit must compare higher
// than every finite cap, including temporary scene restrictions.
inline constexpr int unlimited = INT_MAX;
inline constexpr int choices[] = {30, 60, 72, 80, 90, 120, 144, 240, 0};

constexpr int validate(int value) {
    for (int cap : choices)
        if (value == cap) return value;
    return 60;
}
constexpr int effective(int setting, bool ready, bool interpolate, bool lan) {
    if (setting != 0) return setting;
    return ready && interpolate && !lan ? unlimited : 60;
}
constexpr int driver_limit(int cap) { return cap == unlimited ? 0 : cap; }
}  // namespace nx::fps
