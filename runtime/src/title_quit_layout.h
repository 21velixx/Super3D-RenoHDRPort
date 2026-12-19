#pragma once

#include "bffnt_button_remap.h"
#include "svc_am.h"
#include "title_quit_input.h"
#include <atomic>
#include <string>

namespace nx::title_quit {
using namespace detail;
inline std::atomic<bool> enabled{false};

inline std::u16string prompt() {
    // Match the language selected by the game service, including regional variants.
    const auto code = game_language_code();
    char lang[9]{};
    std::memcpy(lang, &code, sizeof code);
    const auto is = [&](const char* prefix) { return !std::strncmp(lang, prefix, std::strlen(prefix)); };
    if (is("it")) return u"Tieni premuto % per uscire";
    if (is("de")) return u"% zum Beenden halten";
    if (is("fr")) return u"Maintenir % pour quitter";
    if (is("es")) return u"Mantén % para salir";
    if (is("pt")) return u"Mantém % para sair";
    if (is("ko")) return u"% 길게 눌러 종료";
    if (is("ja")) return u"% 長押しで終了";
    if (is("nl")) return u"Houd % vast om te stoppen";
    if (is("ru")) return u"Удерживайте % для выхода";
    if (is("zh-Hans")) return u"长按 % 退出";
    if (is("zh-Hant")) return u"長按 % 離開";
    return u"Hold % to quit";
}

inline std::atomic<bool> patched{false};

inline char16_t glyph(int action) {
    // Face glyphs are already remapped in FontData.szs. For all other
    // controls use the physical binding, including stick clicks and D-pad.
    constexpr char16_t icons[] = u"\uE0E0\uE0E1\uE0E2\uE0E3\uE0E4\uE0E5\uE0E6\uE0E7\uE0EF\uE0F0\uE101\uE102\uE0AE\uE0AD\uE0AB\uE0AC";
    const auto cfg = plat::button_prompt_config();
    const int physical = cfg.bindings[action];
    if (physical < 0 || physical >= 16) return icons[action];
    if (physical < 4) {
        for (int i = 0; i < 4; ++i)
            if (cfg.bindings[i] == physical) return icons[i];
    }
    return icons[physical];
}

inline std::u16string hint(int action) {
    auto text = prompt();
    text[text.find(u'%')] = glyph(action);
    return text;
}

constexpr uint32_t pane_bytes = 512;

inline void put32(uint8_t* p, uint32_t value) {
    std::memcpy(p, &value, 4);
}

// Grow one member of a little-endian SARC. Both nested archives share
// one insertion point. Preserve alignment of every following file.
inline bool grow_member(uint8_t*& data, size_t& size, const char* name, uint32_t growth = pane_bytes,
                        uint32_t padding = 0) {
    if (size < 40 || std::memcmp(data, "SARC", 4) || rd32_le(data + 8) != size ||
        rd16_le(data + 6) != 0xfeff || std::memcmp(data + 20, "SFAT", 4)) return false;
    const size_t count = rd16_le(data + 26), strings = 40 + count * 16;
    const size_t base = rd32_le(data + 12);
    if (strings > base || base > size) return false;
    uint8_t* target = nullptr;
    for (size_t i = 0; i < count; ++i) {
        auto* entry = data + 32 + i * 16;
        const auto attr = rd32_le(entry + 4);
        const size_t offset = strings + (attr & 0xffffff) * 4;
        if (rd32_le(entry + 8) > rd32_le(entry + 12) || rd32_le(entry + 12) > size - base) return false;
        if ((attr >> 24) && offset + std::strlen(name) < base &&
            !std::memcmp(data + offset, name, std::strlen(name) + 1)) target = entry;
    }
    if (!target) return false;
    const auto start = rd32_le(target + 8), end = rd32_le(target + 12);
    for (size_t i = 0; i < count; ++i) {
        auto* entry = data + 32 + i * 16;
        if (entry == target) continue;
        if (rd32_le(entry + 8) >= end) {
            put32(entry + 8, rd32_le(entry + 8) + growth);
            put32(entry + 12, rd32_le(entry + 12) + growth);
        } else if (rd32_le(entry + 12) > start) return false;
    }
    put32(target + 12, end + growth - padding);
    put32(data + 8, uint32_t(size) + growth);
    data += base + start;
    size = end - start;
    return true;
}

inline bool patch_layout(const std::vector<uint8_t>& raw, std::vector<uint8_t>& out) {
    std::vector<uint8_t> archive;
    if (!unyaz0(raw.data(), raw.size(), archive)) return false;
    auto* layout = archive.data();
    size_t size = archive.size();
    if (!grow_member(layout, size, "layout.lyarc") ||
        !grow_member(layout, size, "blyt/RCS_TopMenu.bflyt") ||
        size < 20 || std::memcmp(layout, "FLYT", 4) || rd32_le(layout + 12) != size ||
        rd16_le(layout + 6) != 20) return false;
    const unsigned count = rd16_le(layout + 16);
    const uint8_t* source = nullptr;
    size_t pos = 20, insert = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (pos + 8 > size) return false;
        const auto* section = layout + pos;
        const auto len = rd32_le(section + 4);
        if (len < 8 || len > size - pos) return false;
        if (source && !insert && !std::memcmp(section, "pae1", 4)) insert = pos;
        if (len >= 168 && !std::memcmp(section, "txt1", 4) &&
            !std::memcmp(section + 12, "TxtAButton", 11) && rd32_le(section + 100) == 168) source = section;
        pos += len;
    }
    if (!insert || !source || pos != size || count == 65535) return false;

    // Share the confirmation prompt’s parent, font and right alignment.
    uint8_t pane[pane_bytes]{};
    std::memcpy(pane, source, 168);
    put32(pane + 4, pane_bytes);
    std::memcpy(pane + 12, "TxtPCQuit", 10);
    auto field = [&](int off, float value) { std::memcpy(pane + off, &value, 4); };
    field(44, -180); field(48, 47);
    field(76, 360); field(80, 42);
    field(112, 22); field(116, 28);
    put32(pane + 128, 0);
    const auto text = hint(overlay::title_quit_button());
    const auto bytes = (text.size() + 1) * 2;
    if (bytes > pane_bytes - 168) return false;
    wr16_le(pane + 84, pane_bytes - 168);
    wr16_le(pane + 86, uint16_t(bytes));
    std::memcpy(pane + 168, text.c_str(), bytes);
    put32(layout + 12, uint32_t(size) + pane_bytes);
    wr16_le(layout + 16, uint16_t(count + 1));
    archive.insert(archive.begin() + (layout - archive.data()) + insert, pane, pane + pane_bytes);
    wrap_raw_yaz0(archive, out);
    std::memcpy(out.data() + 8, raw.data() + 8, 8);
    return true;
}
} // namespace nx::title_quit
