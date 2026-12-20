#pragma once
#include "imgui.h"
#include "lan.h"
#include "platform.h"
#include <cstdio>
#if defined(__linux__) && !defined(__ANDROID__)
#include <SDL3/SDL_clipboard.h>
#endif

namespace nx::lan {
inline const char* cheats_disabled_note(int lang) {
    static constexpr const char* notes[] = {
        "Cheats are disabled while LAN is active.",
        "I trucchi sono disabilitati quando la LAN è attiva.",
        "Bei aktivem LAN sind Cheats deaktiviert.",
        "Les codes de triche sont désactivés en mode LAN.",
        "Los trucos están desactivados en modo LAN.",
        "LAN이 활성화되면 치트를 사용할 수 없습니다.",
        "LAN有効時はチートを使用できません。",
        "تُعطّل الغشّات عند تفعيل الشبكة المحلية.",
        "При включённой локальной сети читы отключены.",
        "LAN etkinken hileler devre dışıdır.",
        "Cheats zijn uitgeschakeld als LAN actief is.",
        "启用局域网时无法使用作弊功能。",
        "啟用區域網路時無法使用作弊功能。"
    };
    return notes[lang];
}

struct Labels {
    const char *peer, *local, *save, *disable, *help, *saved, *error;
};
inline const Labels& labels(int lang) {
    static constexpr Labels text[] = {
        {"Friends’ IPv4 addresses", "Local IPv4", "Save", "Disable", "On each PC, enter the other PCs’ LAN or Tailscale IPv4 addresses, separated by commas (1 to 3). Leave your own IP blank for automatic selection. Use Local Wireless Play.", "Saved. Applies on next game start.", "Check the private IP addresses, VPN and write permissions."},
        {"IPv4 degli amici", "IPv4 locale", "Salva", "Disattiva", "Su ogni PC inserisci gli IPv4 LAN o Tailscale degli altri PC (da 1 a 3), separati da virgole. Lascia vuoto il tuo IP per la selezione automatica. Scegli la modalità wireless locale.", "Salvato. Le modifiche si applicano al prossimo avvio.", "Verifica gli IP privati, la VPN e i permessi di scrittura."},
        {"IPv4-Adressen der Freunde", "Lokale IPv4", "Speichern", "Deaktivieren", "Auf jedem PC die LAN- oder Tailscale-Adressen der anderen PCs eingeben (1 bis 3, durch Kommas getrennt). Eigene IP für automatische Auswahl leer lassen. Lokal drahtlos spielen.", "Gespeichert. Gilt ab dem nächsten Spielstart.", "Private IPs, VPN und Schreibrechte prüfen."},
        {"IPv4 des amis", "IPv4 locale", "Enregistrer", "Désactiver", "Sur chaque PC, saisissez les IPv4 LAN ou Tailscale des autres PC (1 à 3), séparées par des virgules. Laissez votre IP vide pour la sélection automatique. Jouez en mode sans fil local.", "Enregistré pour le prochain démarrage.", "Vérifiez les IP privées, le VPN et les droits d’écriture."},
        {"IPv4 de amigos", "IPv4 local", "Guardar", "Desactivar", "En cada PC, introduce las IPv4 LAN o Tailscale de los demás PC (de 1 a 3), separadas por comas. Deja tu IP en blanco para la selección automática. Elige el juego local inalámbrico.", "Guardado para el próximo inicio.", "Comprueba las IP privadas, la VPN y los permisos de escritura."},
        {"친구 IPv4", "로컬 IPv4", "저장", "끄기", "각 PC에서 다른 PC의 LAN 또는 Tailscale IPv4 주소 1~3개를 쉼표(,)로 구분해 입력하세요. 내 IP를 비워 두면 자동 선택됩니다. 게임에서 로컬 통신을 선택하세요.", "저장했습니다. 다음 실행 시 적용됩니다.", "사설 IP, VPN 및 쓰기 권한을 확인하세요."},
        {"フレンドのIPv4", "自分のIPv4", "保存", "無効化", "各PCで他のPCのLANまたはTailscaleのIPv4を1～3件、半角コンマ(,)で区切って入力します。自分のIPは空欄で自動選択されます。ローカル通信を選択してください。", "次回起動時に反映されます。", "プライベートIP、VPN、書き込み権限を確認してください。"},
        {"عناوين IPv4 للأصدقاء", "IPv4 المحلي", "حفظ", "تعطيل", "على كل جهاز أدخل عناوين IPv4 للأجهزة الأخرى عبر LAN أو Tailscale من 1 إلى 3 وافصل بينها بفاصلة (,). اترك عنوانك فارغًا للاختيار التلقائي. اختر اللعب اللاسلكي المحلي.", "تم الحفظ للتشغيل القادم.", "تحقق من العناوين الخاصة والشبكة وأذونات الكتابة."},
        {"IPv4 друзей", "Свой IPv4", "Сохранить", "Отключить", "На каждом ПК укажите через запятую IPv4 других ПК в LAN или Tailscale (от 1 до 3). Оставьте свой IP пустым для автовыбора. Выберите локальную беспроводную игру.", "Сохранено до следующего запуска игры.", "Проверьте частные IP, VPN и права записи."},
        {"Arkadaşların IPv4 adresleri", "Yerel IPv4", "Kaydet", "Devre dışı bırak", "Her PC’de diğer PC’lerin LAN veya Tailscale IPv4 adreslerini (1-3) virgülle ayırarak girin. Otomatik seçim için kendi IP adresinizi boş bırakın. Yerel kablosuz oyunu seçin.", "Kaydedildi. Sonraki açılışta uygulanacak.", "Özel IP adreslerini, VPN ve yazma izinlerini kontrol et."},
        {"IPv4 van vrienden", "Lokale IPv4", "Opslaan", "Uitschakelen", "Vul op elke pc de LAN- of Tailscale-adressen van de andere pc’s in (1 tot 3), gescheiden door komma’s. Laat je eigen IP leeg voor automatische selectie. Kies lokaal draadloos spelen.", "Opgeslagen voor de volgende start.", "Controleer privé-IP’s, VPN en schrijfrechten."},
        {"好友 IPv4", "本机 IPv4", "保存", "禁用", "在每台电脑上输入其他电脑的局域网或 Tailscale IPv4 地址（1 到 3 个），用英文逗号 (,) 分隔。本机地址留空可自动选择。在游戏中选择本地无线联机。", "已保存，下次启动游戏时生效。", "请检查私有 IP、VPN 和写入权限。"},
        {"好友 IPv4", "本機 IPv4", "儲存", "停用", "在每台電腦上輸入其他電腦的區域網路或 Tailscale IPv4 位址（1 到 3 個），用英文逗號 (,) 分隔。本機位址留空可自動選擇。在遊戲中選擇鄰近主機通訊。", "已儲存，下次啟動遊戲時生效。", "請檢查私人 IP、VPN 和寫入權限。"}
    };
    return text[lang >= 0 && lang < 13 ? lang : 0];
}

struct NetworkText { const char *copy, *test, *ready, *timeout, *failed, *different, *waiting; };
inline const NetworkText& net_text(int lang) {
    static const NetworkText translations[] = {
        {"Copy my IP","Test connection","Ready","Peer timed out. Check all IPs and UDP 39822.","Cannot open LAN. Check the interface and port.","Different cheats or physics settings. Match them to avoid desync.","Waiting for peer"},
        {"Copia il mio IP","Prova connessione","Pronto","Nessuna risposta. Controlla gli IP e la porta UDP 39822.","LAN non disponibile. Controlla interfaccia e porta.","Trucchi o fisica diversi. Allineateli per evitare desincronizzazioni.","In attesa del compagno"},
        {"IP kopieren","Verbindung testen","Bereit","Zeitüberschreitung. IPs und UDP 39822 prüfen.","LAN nicht verfügbar. Schnittstelle und Port prüfen.","Cheats oder Physik unterscheiden sich.","Warten auf Mitspieler"},
        {"Copier mon IP","Tester la connexion","Prêt","Délai dépassé. Vérifiez les IP et UDP 39822.","LAN indisponible. Vérifiez le réseau et le port.","Les codes ou la physique diffèrent.","En attente du joueur"},
        {"Copiar mi IP","Probar conexión","Listo","Sin respuesta. Comprueba las IP y UDP 39822.","LAN no disponible. Revisa la interfaz y el puerto.","Trucos o física diferentes.","Esperando jugador"},
        {"내 IP 복사","연결 테스트","준비 완료","응답 없음. IP와 UDP 39822를 확인하세요.","LAN 연결 오류. 포트와 네트워크를 확인하세요.","치트 또는 물리 설정이 다릅니다.","상대 대기 중"},
        {"IPをコピー","接続テスト","準備完了","応答なし。IPとUDP 39822を確認してください。","LAN接続エラー。ポートと設定を確認してください。","チートまたは物理設定が異なります。","相手を待っています"},
        {"نسخ عنواني","اختبار الاتصال","جاهز","لا استجابة. تحقق من العناوين ومنفذ UDP 39822.","تحقق من الشبكة والمنفذ.","إعدادات الغش أو الفيزياء مختلفة.","انتظار اللاعب"},
        {"Копировать IP","Проверить связь","Готово","Нет ответа. Проверьте IP и UDP 39822.","Проверьте сетевой интерфейс и порт.","Различаются читы или физика.","Ожидание игрока"},
        {"IP kopyala","Bağlantıyı dene","Hazır","Yanıt yok. IP ve UDP 39822 kontrol edin.","LAN açılamadı. Ağı ve bağlantı noktasını kontrol edin.","Hile veya fizik ayarları farklı.","Oyuncu bekleniyor"},
        {"IP kopiëren","Verbinding testen","Gereed","Geen antwoord. Controleer IP en UDP 39822.","Controleer netwerk en poort.","Cheats of fysica verschillen.","Wachten op speler"},
        {"复制我的 IP","测试连接","就绪","无响应。请检查 IP 和 UDP 39822。","请检查网络接口和端口。","作弊或物理设置不同。","等待玩家"},
        {"複製我的 IP","測試連線","就緒","沒有回應。請檢查 IP 和 UDP 39822。","請檢查網路介面和連接埠。","作弊或物理設定不同。","等待玩家"}
    };
    return translations[lang >= 0 && lang < 13 ? lang : 0];
}
inline void settings_panel(int lang, bool reset = false, bool launcher = false) {
    static std::string root;
    static char local[16]{}, peer[96]{};
    static int result = 0;
    static std::string resolved, vpn;
    static bool dirty = false;
    const auto& net = net_text(lang);
    const auto& l = labels(lang);
    if (reset || root != plat::data_root()) {
        root = plat::data_root();
        vpn = tailscale_ip();
        dirty = false;
        const auto cfg = read_config();
        std::snprintf(local, sizeof local, "%s", cfg.local.c_str());
        std::snprintf(peer, sizeof peer, "%s", cfg.peer.c_str());
        result = 0;
        resolved = resolve_local(cfg);
    }
    ImGui::TextWrapped("%s", l.help);
    ImGui::Spacing();
    auto input = [&](const char* label, const char* id, auto& value) {
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText(id, value, sizeof value)) {
            result = 0;
            dirty = true;
            resolved.clear();
        }
    };
    input(l.peer, "##lan_peer", peer);
    input(l.local, "##lan_local", local);
    bool saved = false;
    if (ImGui::Button(l.save)) {
        const Config config{local, peer};
        resolved = resolve_local(config);
        saved = !resolved.empty() && save_config(config);
        result = saved ? 1 : -1;
    }
    ImGui::SameLine();
    if (ImGui::Button(l.disable)) {
        result = save_config({}) ? 1 : -1;
        if (result == 1) {
            saved = true;
            local[0] = peer[0] = 0;
            resolved.clear();
        }
    }
    if (saved) {
        dirty = false;
        if (launcher) { close_preview(); init(); }
    }
    const auto st = status();
    if (result < 0 || (result > 0 && !launcher)) ImGui::TextWrapped("%s", result > 0 ? l.saved : l.error);
    if (!vpn.empty()) ImGui::Text("Tailscale: %s", vpn.c_str());
    const auto& ip = resolved.empty() ? vpn : resolved;
    if (!ip.empty()) {
        if (ImGui::Button(net.copy)) {
#if defined(__linux__) && !defined(__ANDROID__)
            SDL_SetClipboardText(ip.c_str());
#else
            ImGui::SetClipboardText(ip.c_str());
#endif
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(ip.c_str());
    }
    if (st.bind_error) ImGui::TextWrapped("%s", net.failed);
    if (enabled() && !dirty && !(result > 0 && !launcher)) {
        ImGui::BeginDisabled(st.testing);
        if (ImGui::Button(net.test)) test_connection();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (st.timeout) ImGui::TextUnformatted("—");
        else if (st.ping_ms >= 0) ImGui::Text("LAN  %d ms", st.ping_ms);
        else ImGui::TextUnformatted(st.testing ? "..." : net.ready);
        if (st.timeout) ImGui::TextWrapped("%s", net.timeout);
        if (st.mismatch && st.paired) ImGui::TextWrapped("%s", net.different);
    }
}
} // namespace nx::lan
