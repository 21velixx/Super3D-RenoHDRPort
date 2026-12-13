#pragma once
#include "imgui.h"
#include "lan.h"
#include "platform.h"
#include <cstdio>

namespace nx::lan {
struct Labels {
    const char *peer, *local, *save, *disable, *help, *saved, *error;
};
inline const Labels& labels(int lang) {
    static constexpr Labels text[] = {
        {"Friend's IPv4", "Local IPv4", "Save", "Disable", "Enter your friend's LAN or Tailscale IPv4. Leave your IP blank for automatic selection. Both players must select Local Wireless Play.", "Saved. Applies on next game start.", "Check both private IP addresses, VPN and write permissions."},
        {"IPv4 amico", "IPv4 locale", "Salva", "Disattiva", "Inserisci l’IPv4 LAN o Tailscale del tuo amico. Lascia vuoto il tuo IP per la selezione automatica. Nel gioco scegliete entrambi la modalità wireless locale.", "Salvato. Le modifiche si applicano al prossimo avvio.", "Verifica gli IP privati, la VPN e i permessi di scrittura."},
        {"IPv4 des Freundes", "Lokale IPv4", "Speichern", "Deaktivieren", "LAN- oder Tailscale-IP des Freundes eingeben. Für automatische Auswahl eigene IP leer lassen. Im Spiel lokal drahtlos spielen.", "Gespeichert. Gilt ab dem nächsten Spielstart.", "Private IPs, VPN und Schreibrechte prüfen."},
        {"IPv4 de l’ami", "IPv4 locale", "Enregistrer", "Désactiver", "Saisissez l’IPv4 LAN ou Tailscale de votre ami. Laissez votre IP vide pour la sélection automatique. Sélectionnez le jeu sans fil local.", "Enregistré pour le prochain démarrage.", "Vérifiez les IP privées, le VPN et les droits d’écriture."},
        {"IPv4 del amigo", "IPv4 local", "Guardar", "Desactivar", "Introduce la IPv4 LAN o Tailscale de tu amigo. Deja tu IP en blanco para elegirla automáticamente. Seleccionad el juego local inalámbrico.", "Guardado para el próximo inicio.", "Comprueba las IP privadas, la VPN y los permisos de escritura."},
        {"친구 IPv4", "로컬 IPv4", "저장", "끄기", "친구의 LAN 또는 Tailscale IPv4를 입력하세요. 내 IP를 비워 두면 자동 선택됩니다. 게임에서 로컬 통신을 선택하세요.", "저장했습니다. 다음 실행 시 적용됩니다.", "사설 IP, VPN 및 쓰기 권한을 확인하세요."},
        {"フレンドのIPv4", "自分のIPv4", "保存", "無効化", "フレンドのLANまたはTailscaleのIPv4を入力してください。自分のIPは空欄で自動選択されます。ゲームではローカル通信を選択してください。", "次回起動時に反映されます。", "プライベートIP、VPN、書き込み権限を確認してください。"},
        {"IPv4 للصديق", "IPv4 المحلي", "حفظ", "تعطيل", "أدخل عنوان صديقك على LAN أو Tailscale واترك عنوانك فارغًا للاختيار التلقائي. اختارا اللعب اللاسلكي المحلي.", "تم الحفظ للتشغيل القادم.", "تحقق من العناوين الخاصة والشبكة وأذونات الكتابة."},
        {"IPv4 друга", "Свой IPv4", "Сохранить", "Отключить", "Введите IPv4 друга в LAN или Tailscale. Оставьте свой IP пустым для автовыбора. Выберите локальную беспроводную игру.", "Сохранено до следующего запуска игры.", "Проверьте частные IP, VPN и права записи."},
        {"Arkadaşın IPv4 adresi", "Yerel IPv4", "Kaydet", "Devre dışı bırak", "Arkadaşının LAN veya Tailscale IPv4 adresini gir. Otomatik seçim için kendi IP adresini boş bırak. Yerel kablosuz oyunu seçin.", "Kaydedildi. Sonraki açılışta uygulanacak.", "Özel IP adreslerini, VPN ve yazma izinlerini kontrol et."},
        {"IPv4 van vriend", "Lokale IPv4", "Opslaan", "Uitschakelen", "Vul de LAN- of Tailscale-IPv4 van je vriend in. Laat je eigen IP leeg voor automatische selectie. Kies lokaal draadloos spelen.", "Opgeslagen voor de volgende start.", "Controleer privé-IP’s, VPN en schrijfrechten."},
        {"好友 IPv4", "本机 IPv4", "保存", "禁用", "输入好友的局域网或 Tailscale IPv4。本机地址留空可自动选择。双方在游戏中选择本地无线联机。", "已保存，下次启动游戏时生效。", "请检查私有 IP、VPN 和写入权限。"},
        {"好友 IPv4", "本機 IPv4", "儲存", "停用", "輸入好友的區域網路或 Tailscale IPv4。本機位址留空可自動選擇。雙方在遊戲中選擇鄰近主機通訊。", "已儲存，下次啟動遊戲時生效。", "請檢查私人 IP、VPN 和寫入權限。"}
    };
    return text[lang >= 0 && lang < 13 ? lang : 0];
}

inline void settings_panel(int lang, bool reset = false) {
    static std::string root;
    static char local[16]{}, peer[16]{};
    static int result = 0;
    static std::string resolved;
    const auto& l = labels(lang);
    if (reset || root != plat::data_root()) {
        root = plat::data_root();
        const auto cfg = read_config();
        std::snprintf(local, sizeof local, "%s", cfg.local.c_str());
        std::snprintf(peer, sizeof peer, "%s", cfg.peer.c_str());
        result = 0;
        resolved = resolve_local(cfg);
    }
    ImGui::TextWrapped("%s", l.help);
    ImGui::Spacing();
    auto input = [&](const char* label, const char* id, char (&value)[16]) {
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText(id, value, sizeof value, ImGuiInputTextFlags_CharsDecimal)) {
            result = 0;
            resolved.clear();
        }
    };
    input(l.peer, "##lan_peer", peer);
    input(l.local, "##lan_local", local);
    if (ImGui::Button(l.save)) {
        const Config config{local, peer};
        resolved = resolve_local(config);
        result = !resolved.empty() && save_config(config) ? 1 : -1;
    }
    ImGui::SameLine();
    if (ImGui::Button(l.disable)) {
        result = save_config({}) ? 1 : -1;
        if (result == 1) {
            local[0] = peer[0] = 0;
            resolved.clear();
        }
    }
    if (!resolved.empty()) ImGui::Text("%s: %s", l.local, resolved.c_str());
    if (result) ImGui::TextWrapped("%s", result > 0 ? l.saved : l.error);
}
} // namespace nx::lan
