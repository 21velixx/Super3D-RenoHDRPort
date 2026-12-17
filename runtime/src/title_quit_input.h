#pragma once

#include "overlay/overlay.h"
#include "platform.h"
#include <atomic>

namespace nx::title_quit {
inline std::atomic<unsigned> tick{2}, last_menu{0};
inline std::atomic<int> requested{-1};

// Delay the selected action until release, only while the selector is
// polling. Multiple HID samples in one controller tick see the same tap.
inline void filter(uint64_t& buttons, bool blocked) {
    using namespace plat;
    constexpr uint64_t bits[] = {kA, kB, kX, kY, kL, kR, kZL, kZR, kPlus, kMinus,
                                 kStickL, kStickR, kLeft, kUp, kRight, kDown};
    static uint64_t since = 0, previous = 0;
    static unsigned tap_tick = 0;
    static bool armed = false;
    const unsigned now = tick.load();
    const int action = overlay::title_quit_button();
    const uint64_t bit = bits[action];
    const bool outside = now - last_menu.load() > 1;
    const bool combo = (buttons & (kPlus | kMinus)) == (kPlus | kMinus);
    if (outside || blocked || combo || previous != bit) {
        since = 0;
        tap_tick = now - 1;
        armed = !blocked && !combo && !(buttons & bit);
        requested = -1;
        previous = bit;
        if (!outside && !combo) buttons &= ~bit;
        return;
    }
    if (buttons & bit) {
        buttons &= ~bit;
        if (!armed) return;
        const auto time = monotonic_ns();
        if (!since) since = time;
        if (time - since >= 650000000ull) requested = action;
    } else {
        armed = true;
        if (since) {
            tap_tick = now;
            since = 0;
        }
        if (tap_tick == now) buttons |= bit;
    }
}
} // namespace nx::title_quit
