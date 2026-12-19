#pragma once
#include "title_quit_layout.h"
#include "overlay/settings.h"
#include <string_view>
#include <cstdio>

namespace nx::hud {
inline std::string_view scene(std::string_view path) {
    for (std::string_view name : {"StageSceneLayout", "CourseSelectSceneLayout", "SingleModeSceneLayout"})
        if (path.ends_with(".szs") && path.substr(0, path.size()-4).ends_with(name) &&
            path.size() > name.size()+4 && path[path.size()-name.size()-5] == '/') return name;
    return {};
}

// Leave animated panes intact. Put an invisible, unanimated parent around
// each selected subtree, including when nested in an ultrawide wrapper.
inline bool patch(const std::vector<uint8_t>& raw, std::vector<uint8_t>& out, std::string_view name, int mask) {
    using namespace detail;
    using enum overlay::HudItem;
    static constexpr struct { const char* pane; overlay::HudItem item; } targets[] = {
        {"CounterTime", Timer}, {"CounterPlayer", Lives}, {"CounterCoin", Coins}, {"CounterScore", Score},
        {"CounterGreenStar", GreenStars}, {"CounterGreenStarTotal", GreenStars},
        {"CounterStamp", Stamps}, {"CounterStampTotale", Stamps}, {"ItemStock", Reserve},
        {"World", WorldName}, {"Menu", MenuHints}, {"CounterGoalItem", CatShines},
        {"ShardCounter", Shards}, {"CounterScenarioShine", IslandGoals}, {"AreaName", AreaName},
        {"ChallengeTimer", ChallengeTimer}
    };
    if (!mask || name.empty()) return false;
    std::vector<uint8_t> archive;
    if (!unyaz0(raw.data(), raw.size(), archive)) return false;
    auto* layout = archive.data();
    size_t size = archive.size();
    const auto member = "blyt/" + std::string(name) + ".bflyt";
    auto find = [&](uint32_t growth, uint32_t padding) {
        layout = archive.data();
        size = archive.size();
        return title_quit::grow_member(layout, size, "layout.lyarc", growth) &&
               title_quit::grow_member(layout, size, member.c_str(), growth, padding);
    };
    if (!find(0, 0) || size < 20 || std::memcmp(layout, "FLYT", 4) ||
        rd16_le(layout+6) != 20 || rd32_le(layout+12) != size) return false;
    const unsigned count = rd16_le(layout+16);
    std::vector<uint8_t> result(layout, layout+20);
    const uint8_t* root = nullptr;
    size_t pos = 20;
    unsigned depth = 0, added = 0;
    std::vector<unsigned> close;
    for (unsigned i = 0; i < count; ++i) {
        if (pos+8 > size) return false;
        auto* p = layout+pos;
        const size_t len = rd32_le(p+4);
        if (len < 8 || len > size-pos) return false;
        if (len == 84 && !std::memcmp(p, "pan1", 4)) {
            const char* label = reinterpret_cast<const char*>(p+12);
            if (!std::strncmp(label, "RootPane", 24)) root = p;
            for (const auto& t : targets) {
                if (!(mask & (1 << int(t.item))) || std::strncmp(label, t.pane, 24)) continue;
                if (!root || pos+len+8 > size || std::memcmp(p+len, "pas1", 4)) return false;
                uint8_t parent[84];
                std::memcpy(parent, root, sizeof parent);
                parent[8] &= 0xfe;
                std::memset(parent+12, 0, 24);
                std::snprintf(reinterpret_cast<char*>(parent+12), 24, "HiddenHUD%u", i);
                result.insert(result.end(), parent, parent+84);
                result.insert(result.end(), {'p','a','s','1',8,0,0,0});
                close.push_back(depth+1);
                added += 3;
                break;
            }
        }
        result.insert(result.end(), p, p+len);
        if (!std::memcmp(p, "pas1", 4)) ++depth;
        if (!std::memcmp(p, "pae1", 4)) {
            if (!depth) return false;
            if (!close.empty() && close.back() == depth) {
                result.insert(result.end(), {'p','a','e','1',8,0,0,0});
                close.pop_back();
            }
            --depth;
        }
        pos += len;
    }
    if (!added || depth || !close.empty() || pos != size || count+added > 65535) return false;
    // Keep subsequent texture and shader members aligned. The padding
    // belongs to the archive, outside the FLYT section stream.
    const uint32_t delta = uint32_t(result.size()-size);
    const uint32_t aligned = (delta + 8191u) & ~8191u;
    if (!find(aligned, aligned-delta)) return false;
    title_quit::put32(result.data()+12, uint32_t(result.size()));
    wr16_le(result.data()+16, uint16_t(count+added));
    const auto offset = layout-archive.data();
    archive.insert(archive.begin()+offset+size, aligned, 0);
    std::copy(result.begin(), result.end(), archive.begin()+offset);
    wrap_raw_yaz0(archive, out);
    std::memcpy(out.data()+8, raw.data()+8, 8);
    return true;
}
} // namespace nx::hud
