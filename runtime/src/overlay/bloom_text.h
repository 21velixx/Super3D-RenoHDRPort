#pragma once

namespace nx::overlay {
struct BloomText { const char* label; const char* help; };
inline constexpr BloomText kBloomText[] = {
    {"Disable Bloom", "Remove the glow around bright areas."},
    {"Disattiva bloom", "Rimuove l'alone attorno alle zone luminose."},
    {"Bloom deaktivieren", "Entfernt den Lichtschein um helle Bereiche."},
    {"Désactiver le bloom", "Supprime le halo autour des zones lumineuses."},
    {"Desactivar bloom", "Elimina el resplandor alrededor de las zonas luminosas."},
    {"블룸 끄기", "밝은 부분 주변의 빛 번짐 효과를 끕니다."},
    {"ブルームを無効化", "明るい部分の周りの光のにじみを消します。"},
    {"تعطيل التوهج", "يزيل الهالة حول المناطق الساطعة."},
    {"Отключить свечение", "Убирает ореол вокруг ярких участков."},
    {"Bloom efektini kapat", "Parlak alanların etrafındaki ışık halesini kaldırır."},
    {"Bloom uitschakelen", "Verwijdert de gloed rond heldere delen."},
    {"关闭泛光", "移除明亮区域周围的光晕。"},
    {"關閉泛光", "移除明亮區域周圍的光暈。"},
};
}  // namespace nx::overlay
