// Two-peer Local Wireless backend. Only accept control traffic from the
// configured peer. LDN ABI: https://switchbrew.org/wiki/LDN_services
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include "ipc.h"
#include "lan.h"
#include "platform.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>

namespace nx::lan {
namespace {
using Clock = std::chrono::steady_clock;
constexpr uint16_t port = 39822;
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid = INVALID_SOCKET;
#else
using Socket = int;
constexpr Socket invalid = -1;
#endif
Socket fd = invalid;
sockaddr_in local{}, peer{};
std::atomic<bool> active = false;
auto path() { return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(plat::data_root().c_str()))) / "lan.ini"; }
bool parse(const std::string &s, in_addr &addr) {
  if (inet_pton(AF_INET, s.c_str(), &addr) != 1)
    return false;
  auto a = ntohl(addr.s_addr);
  return (a >> 24) == 127 || (a >> 24) == 10 || (a >> 20) == 0xac1 ||
         (a >> 16) == 0xc0a8 || (a & 0xffc00000u) == 0x64400000u;
}
struct Node {
  uint32_t ip;
  uint8_t mac[6], id, present;
  char name[33];
  uint8_t platform;
  uint16_t version;
  uint8_t reserved[16];
};
struct ConfigData {
  uint8_t intent[16];
  uint16_t channel;
  uint8_t limit, pad;
  uint16_t version;
  uint8_t reserved[10];
};
struct Info {
  uint8_t intent[16], session[16], mac[6], ssid_len;
  char ssid[33];
  uint16_t channel;
  uint8_t quality, type, pad[4], random[16];
  uint16_t security;
  uint8_t policy, version, unused[2], limit, count;
  Node nodes[8];
  uint16_t reserved, size;
  uint8_t ad[384], tail[148];
};
static_assert(sizeof(Node) == 64 && sizeof(Info) == 0x480 &&
              offsetof(Info, ad) == 0x26c && sizeof(ConfigData) == 32);
enum State : uint32_t { Off, Ready, AP, Hosting, Station, Joined };
enum Kind : uint32_t { Offer = 1, Join, Accept, Leave, Alive };
struct Packet {
  uint32_t magic = 0x31443353;
  Kind kind{};
  Info info{};
};
std::mutex mu;
Status info;
std::atomic<unsigned> options{0};
// Separate datagram format from the game advertisement. Older builds ignore it.
struct Echo {
  uint32_t magic = 0x32443353, reply = 0;
  uint64_t serial = 0;
  uint32_t flags = 0, reserved = 0;
};
uint64_t serial = 0;
Clock::time_point requested{}, measured{};
void probe() {
  Echo e;
  e.flags = options.load();
  e.serial = ++serial;
  requested = Clock::now();
  info.testing = true;
  sendto(fd, reinterpret_cast<const char*>(&e), sizeof e, 0,
         reinterpret_cast<const sockaddr*>(&peer), sizeof peer);
}
void echo(Echo e, Clock::time_point now) {
  if (e.magic != Echo{}.magic) return;
  if (!e.reply) {
    e.reply = 1;
    e.flags = options.load();
    sendto(fd, reinterpret_cast<const char*>(&e), sizeof e, 0,
           reinterpret_cast<const sockaddr*>(&peer), sizeof peer);
  } else if (e.reply == 1 && info.testing && e.serial == serial) {
    info.ping_ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now - requested).count());
    info.mismatch = e.flags != options.load();
    info.testing = info.timeout = false;
    measured = now;
  }
}

struct Room {
  State state = Off;
  std::shared_ptr<KEvent> event = std::make_shared<KEvent>();
  Info room{}, offer{};
  ConfigData config{};
  Node me{};
  bool joining = false;
  uint64_t changes[8]{};
  Clock::time_point last{}, sent{}, seen{};
  Room() { event->state = std::make_shared<EventState>(); }
  void notify() { signal_event(*event->state); }
  void transition(State to) {
    if (state != to) {
      log("lan: state %u -> %u", unsigned(state), unsigned(to));
      state = to;
      active = to == Hosting || to == Joined;
      info.paired = to == Joined;
      if (!info.paired) info.mismatch = false;
      if (to == Hosting || to == Joined) info.timeout = false;
      notify();
    }
  }
  void send(Kind kind) {
    Packet p{};
    p.kind = kind;
    p.info = room;
    if (kind == Join) {
      p.info = offer;
      p.info.nodes[1] = me;
    }
    if (sendto(fd, reinterpret_cast<const char *>(&p), sizeof p, 0,
               reinterpret_cast<const sockaddr *>(&peer), sizeof peer) < 0)
      log("lan: control send failed");
    sent = Clock::now();
  }
  void remove_peer() {
    info.paired = info.mismatch = false;
    room.nodes[1] = {};
    room.count = 1;
    changes[1] |= 2;
    notify();
  }
  void pump() {
    auto now = Clock::now();
    for (int i = 0; i < 16; ++i) {
      Packet p{};
      sockaddr_in from{};
      socklen_t len = sizeof from;
      int n = recvfrom(fd, reinterpret_cast<char *>(&p), sizeof p, 0,
                       reinterpret_cast<sockaddr *>(&from), &len);
      if (n < 0)
        break;
      if (from.sin_addr.s_addr != peer.sin_addr.s_addr || from.sin_port != peer.sin_port)
        continue;
      if (n == sizeof(Echo)) {
        Echo e;
        memcpy(&e, &p, sizeof e);
        echo(e, Clock::now());
        continue;
      }
      if (n != sizeof p || p.magic != Packet{}.magic)
        continue;
      auto &r = p.info;
      if (r.size > 384 || r.ssid_len > 32 || r.limit < 2 || r.limit > 8 ||
          r.count > 2)
        continue;
      if (p.kind == Offer && (state == Ready || state == Station) && !joining &&
          r.nodes[0].ip == ntohl(guest_peer_be()) && r.count == 1) {
        r.ssid[r.ssid_len] = 0;
        r.nodes[0].name[32] = 0;
        offer = r;
        seen = now;
        continue;
      }
      if (memcmp(room.session, r.session, 16) != 0)
        continue;
      if (state == Hosting) {
        if (p.kind == Join && (!room.policy || room.count == 2) &&
            r.nodes[1].ip == ntohl(guest_peer_be()) &&
            r.nodes[1].version == room.nodes[0].version) {
          if (room.count == 1) {
            room.nodes[1] = r.nodes[1];
            room.nodes[1].name[32] = 0;
            room.nodes[1].id = 1;
            room.nodes[1].present = 1;
            room.count = 2;
            changes[1] |= 1;
            notify();
            info.paired = true;
            log("lan: peer joined");
          }
          last = now;
          send(Accept);
        } else if (p.kind == Alive)
          last = now;
        else if (p.kind == Leave && room.count == 2)
          remove_peer();
      } else if ((state == Station && joining) || state == Joined) {
        if (p.kind == Leave) {
          joining = false;
          offer = {};
          transition(Station);
        }
        if (p.kind == Accept && r.count == 2 &&
            r.nodes[1].ip == ntohl(guest_local_be()) &&
            r.nodes[0].ip == ntohl(guest_peer_be())) {
          r.ssid[r.ssid_len] = 0;
          for (auto &node : r.nodes)
            node.name[32] = 0;
          bool changed = memcmp(&room, &r, sizeof room) != 0;
          room = r;
          last = now;
          joining = false;
          if (state != Joined) {
            changes[0] = changes[1] = 1;
            transition(Joined);
          } else if (changed)
            notify();
        }
      }
    }
    if (info.testing && now - requested >= std::chrono::seconds(3)) {
      info.testing = false;
      info.timeout = true;
      info.ping_ms = -1;
      measured = now;
    }
    if (info.paired && !info.testing && now - measured >= std::chrono::seconds(1))
      probe();
    if (now - last > std::chrono::seconds(10)) {
      if (info.paired) { info.timeout = true; info.ping_ms = -1; }
      if (state == Hosting && room.count == 2)
        remove_peer();
      if (state == Joined) {
        offer = {};
        transition(Station);
      }
    }
    if (now - sent > std::chrono::milliseconds(250)) {
      if (state == Hosting)
        send(room.count == 2 ? Accept : Offer);
      if (state == Joined)
        send(Alive);
    }
  }
  void make_node(IpcCtx &c, size_t user, uint16_t version, int id) {
    me = {};
    me.ip = ntohl(guest_local_be());
    me.mac[0] = 2;
    memcpy(me.mac + 2, &local.sin_addr, 4);
    me.present = 1;
    me.id = id;
    me.version = version;
    if (c.in_size >= user + 32)
      memcpy(me.name, c.in + user, 32);
  }
  uint32_t cmd(IpcCtx &c) {
    std::unique_lock lock(mu);
    pump();
    if (c.cmd == 206 && room.size != c.in_buf(0).size)
      log("lan: advertise bytes=%llu", (unsigned long long)c.in_buf(0).size);
    if (c.cmd != 0 && c.cmd != 1 && c.cmd != 101 && c.cmd != 206)
      log("lan: cmd=%u state=%u in=%zu", c.cmd, unsigned(state), c.in_size);
    auto write = [](Buffer b, const void *p, size_t size) {
      if (b.addr && b.size >= size)
        memcpy(reinterpret_cast<void *>(b.addr), p, size);
    };
    constexpr uint32_t fail = 203u | (32u << 9);
    switch (c.cmd) {
    case 0:
      c.push(state);
      break;
    case 1:
    case 101:
      write(c.out_buf(0), &room, sizeof room);
      if (c.cmd == 101) {
        auto b = c.out_buf(1);
        write(b, changes, std::min<size_t>(b.size, sizeof changes));
        memset(changes, 0, sizeof changes);
      }
      break;
    case 2:
      c.push<uint32_t>(ntohl(guest_local_be()));
      c.push<uint32_t>(0xffffff00u);
      break;
    case 3:
      c.push<uint16_t>(0);
      break;
    case 4:
      c.push(room.random);
      c.push(room.session);
      break;
    case 5:
      log("lan: config channel=%u version=%u max=%u ad=%u", config.channel, config.version, config.limit, room.size);
      c.push(config);
      break;
    case 100:
      c.out_copy.push_back(handle_add(event));
      break;
    case 102:
    case 103: {
      // The game issues a single Scan immediately after OpenStation.
      // Allow two beacon periods even if the first packet hasn't arrived.
      auto fresh = [&] {
        return offer.count && Clock::now() - seen < std::chrono::milliseconds(600);
      };
      const auto deadline = Clock::now() + std::chrono::milliseconds(650);
      while (state == Station && !fresh() && Clock::now() < deadline) {
        lock.unlock();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        lock.lock();
        pump();
      }
      const auto out = c.out_buf(0);
      bool found = state == Station && fresh() && out.addr && out.size >= sizeof offer;
      log("lan: scan found=%d buffer=%llu ad=%u", int(found),
          (unsigned long long)out.size, unsigned(offer.size));
      if (found) {
        write(c.out_buf(0), &offer, sizeof offer);
        log("lan: scan found host");
      }
      c.push<int32_t>(found);
      break;
    }
    case 200:
      transition(AP);
      break;
    case 201:
    case 301:
    case 401:
    case 204:
    case 304:
      if (active)
        send(Leave);
      room = {};
      // CloseStation can separate the room picker from a subsequent Connect.
      if (c.cmd != 301)
        offer = {};
      joining = false;
      memset(changes, 0, sizeof changes);
      transition(c.cmd == 401   ? Off
                 : c.cmd == 204 ? AP
                 : c.cmd == 304 ? Station
                                : Ready);
      break;
    case 202:
    case 203: {
      bool priv = c.cmd == 203;
      config = c.arg<ConfigData>(priv ? 152 : 120);
      // Super3D sets the AP advertisement before CreateNetwork. Keep those
      // bytes across session initialization, but never inherit a joined room.
      Info fresh{};
      if (state == AP) {
        fresh.size = room.size;
        memcpy(fresh.ad, room.ad, fresh.size);
        fresh.policy = room.policy;
      }
      room = fresh;
      memcpy(room.intent, config.intent, 16);
      std::random_device rng;
      for (auto &x : room.session)
        x = uint8_t(rng());
      for (auto &x : room.random)
        x = uint8_t(rng());
      if (priv && c.in_size >= 100) {
        memcpy(room.random, c.in + 68, 16);
        memcpy(room.session, c.in + 84, 16);
      }
      room.channel = config.channel ? config.channel : 6;
      room.quality = 3;
      room.type = 2;
      room.security = c.arg<uint16_t>(0);
      room.limit = std::clamp<int>(config.limit, 2, 8);
      room.count = 1;
      make_node(c, priv ? 100 : 68, config.version, 0);
      log("lan: create channel=%u version=%u max=%u ad=%u", config.channel, config.version, config.limit, room.size);
      room.nodes[0] = me;
      memcpy(room.mac, me.mac, 6);
      strcpy(room.ssid, "Super3D");
      room.ssid_len = 7;
      changes[0] = 1;
      transition(Hosting);
      sent = Clock::now() - std::chrono::milliseconds(200);
      break;
    }
    case 205:
      if (room.count == 2) {
        send(Leave);
        remove_peer();
      }
      break;
    case 206: {
      auto b = c.in_buf(0);
      if (b.size > 384 || (!b.addr && b.size))
        return fail;
      room.size = uint16_t(b.size);
      memset(room.ad, 0, sizeof room.ad);
      if (b.size)
        memcpy(room.ad, reinterpret_cast<void *>(b.addr), b.size);
      sent = {};
      break;
    }
    case 207:
      room.policy = c.arg<uint8_t>(0);
      break;
    case 300:
      transition(Station);
      break;
    case 302:
    case 303: {
      if (!offer.count || state != Station || Clock::now() - seen > std::chrono::seconds(2))
        return fail;
      if (c.cmd == 302) {
        const auto selected = c.in_buf(0);
        if (!selected.addr || selected.size < sizeof(Info) ||
            memcmp(reinterpret_cast<const void *>(selected.addr + offsetof(Info, session)),
                   offer.session, sizeof offer.session))
          return fail;
      }
      const bool priv = c.cmd == 303;
      make_node(c, priv ? 100 : 68, c.arg<uint16_t>(priv ? 148 : 116), 1);
      room = offer;
      joining = true;
      memcpy(config.intent, room.intent, 16);
      config.limit = room.limit;
      config.channel = room.channel;
      config.version = me.version;
      for (int i = 0; i < 300 && joining; ++i) {
        if (i % 10 == 0)
          send(Join);
        lock.unlock();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        lock.lock();
        pump();
      }
      joining = false;
      if (state != Joined) {
        info.timeout = true;
        send(Leave);
        return fail;
      }
      send(Alive);
      break;
    }
    case 400:
    case 402:
    case 404:
      transition(Ready);
      break;
    }
    return 0;
  }
};
std::weak_ptr<Room> current;
} // namespace
Config read_config() {
  Config c;
  std::ifstream f(path());
  f >> c.local >> c.peer;
  if (c.local == "auto") c.local.clear();
  return c;
}
bool valid(const Config &c) {
  in_addr a{}, b{};
  return parse(c.local, a) && parse(c.peer, b) && a.s_addr != b.s_addr;
}
// UDP connect selects a source interface via the OS routing table. No
// datagram is sent. Fail closed if a Tailscale peer routes via regular LAN.
std::string resolve_local(const Config &c) {
  in_addr dst{};
  if (!parse(c.peer, dst)) return {};
  if (!c.local.empty()) return valid(c) ? c.local : std::string{};
#ifdef _WIN32
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa)) return {};
#endif
  auto s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in target{}, source{};
  target.sin_family = AF_INET;
  target.sin_addr = dst;
  target.sin_port = htons(port);
  socklen_t len = sizeof source;
  char addr[INET_ADDRSTRLEN]{};
  if (s != invalid) {
    if (::connect(s, reinterpret_cast<sockaddr*>(&target), sizeof target) == 0 &&
        getsockname(s, reinterpret_cast<sockaddr*>(&source), &len) == 0)
      inet_ntop(AF_INET, &source.sin_addr, addr, sizeof addr);
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
  }
#ifdef _WIN32
  WSACleanup();
#endif
  auto tailscale = [](in_addr ip) { return (ntohl(ip.s_addr) & 0xffc00000u) == 0x64400000u; };
  if (tailscale(dst) && !tailscale(source.sin_addr)) return {};
  return valid({addr, c.peer}) ? std::string(addr) : std::string{};
}
bool save_config(const Config &c) {
  if ((!c.local.empty() || !c.peer.empty()) && resolve_local(c).empty())
    return false;
  std::ofstream f(path());
  if (!c.peer.empty())
    f << (c.local.empty() ? "auto" : c.local) << " " << c.peer << "\n";
  f.flush();
  return bool(f);
}
bool enabled() { return fd != invalid; }
bool connected() { return active.load(); }
uint32_t local_be() { return local.sin_addr.s_addr; }
uint32_t peer_be() { return peer.sin_addr.s_addr; }
// Present a private /24 even when both endpoints use loopback or a routed VPN.
// Derive complementary addresses without depending on which side boots first.
uint32_t guest_local_be() {
  return htonl(ntohl(local_be()) < ntohl(peer_be()) ? 0xc0a82d01u : 0xc0a82d02u);
}
uint32_t guest_peer_be() {
  return htonl(ntohl(local_be()) < ntohl(peer_be()) ? 0xc0a82d02u : 0xc0a82d01u);
}
std::string tailscale_ip() {
  auto match = [](sockaddr* sa) -> std::string {
    if (!sa || sa->sa_family != AF_INET) return {};
    auto ip = reinterpret_cast<sockaddr_in*>(sa)->sin_addr;
    if ((ntohl(ip.s_addr) & 0xffc00000u) != 0x64400000u) return {};
    char buf[INET_ADDRSTRLEN]{};
    return inet_ntop(AF_INET, &ip, buf, sizeof buf) ? buf : std::string{};
  };
  std::string ip;
#ifdef _WIN32
  ULONG bytes = 16384;
  std::vector<unsigned char> data(bytes);
  for (int attempt = 0; attempt < 3; ++attempt) {
    auto list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data());
    auto rc = GetAdaptersAddresses(AF_INET, 0, nullptr, list, &bytes);
    if (rc == ERROR_BUFFER_OVERFLOW) { data.resize(bytes); continue; }
    if (rc != NO_ERROR) break;
    for (auto a = list; a && ip.empty(); a = a->Next) {
      if (a->OperStatus != IfOperStatusUp || !a->FriendlyName ||
          !wcsstr(a->FriendlyName, L"Tailscale")) continue;
      for (auto it = a->FirstUnicastAddress; it && ip.empty(); it = it->Next)
        ip = match(it->Address.lpSockaddr);
    }
    break;
  }
#elif !defined(__ANDROID__) || __ANDROID_API__ >= 24
  ifaddrs* list = nullptr;
  if (!getifaddrs(&list)) {
    for (auto a = list; a && ip.empty(); a = a->ifa_next)
      if (a->ifa_name && !strncmp(a->ifa_name, "tailscale", 9)) ip = match(a->ifa_addr);
    freeifaddrs(list);
  }
#endif
  return ip;
}
Status status() { std::lock_guard lock(mu); return info; }
void set_options(unsigned flags) { options.store(flags); }
void test_connection() {
  std::lock_guard lock(mu);
  if (enabled()) {
    info.timeout = false;
    info.ping_ms = -1;
    probe();
  }
}
void close_preview() {
  std::lock_guard lock(mu);
  if (enabled()) {
#ifdef _WIN32
    closesocket(fd);
    WSACleanup();
#else
    close(fd);
#endif
    fd = invalid;
  }
  info = {};
  requested = measured = {};
}
void init() {
  if (enabled()) return;
  auto cfg = read_config();
  if (cfg.peer.empty()) return;
  info.bind_error = true;
  cfg.local = resolve_local(cfg);
  if (!valid(cfg)) {
    log("lan: no valid local route for configured peer");
    return;
  }
#ifdef _WIN32
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa))
    return;
#endif
  local.sin_family = peer.sin_family = AF_INET;
  local.sin_port = peer.sin_port = htons(port);
  parse(cfg.local, local.sin_addr);
  parse(cfg.peer, peer.sin_addr);
  auto s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == invalid) {
#ifdef _WIN32
    WSACleanup();
#endif
    return;
  }
  bool ok = bind(s, reinterpret_cast<sockaddr *>(&local), sizeof local) == 0;
#ifdef _WIN32
  u_long flag = 1;
  if (!ok || ioctlsocket(s, FIONBIO, &flag)) {
    closesocket(s);
    WSACleanup();
    log("lan: bind failed");
    return;
  }
#else
  if (!ok || fcntl(s, F_SETFL, O_NONBLOCK) < 0) {
    close(s);
    log("lan: bind failed");
    return;
  }
#endif
  info.bind_error = false;
  fd = s;
  log("lan: local=%s peer=%s UDP %u", cfg.local.c_str(), cfg.peer.c_str(),
      unsigned(port));
}
void poll() {
  if (!enabled())
    return;
  std::lock_guard lock(mu);
  auto r = current.lock();
  // Handle diagnostics before Local Wireless has been opened.
  static Room idle;
  (r ? *r : idle).pump();
}
std::shared_ptr<Service> service() {
  auto r = std::make_shared<Room>();
  {
    std::lock_guard lock(mu);
    current = r;
  }
  auto s = std::make_shared<Service>("IUserLocalCommunicationService");
  for (unsigned id : {0,   1,   2,   3,   4,   5,   100, 101, 102, 103, 104,
                      106, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209,
                      300, 301, 302, 303, 304, 400, 401, 402, 404})
    s->cmds[id] = [r](IpcCtx &c) { return r->cmd(c); };
  log("lan: Local Wireless service opened");
  return s;
}
} // namespace nx::lan
