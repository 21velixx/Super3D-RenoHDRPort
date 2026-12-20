// Local Wireless over a configured mesh of two to four trusted PCs.
// LDN ABI: https://switchbrew.org/wiki/LDN_services
#include <array>
#include <sstream>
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
sockaddr_in local{};
std::array<sockaddr_in, 3> peers{};
unsigned total = 0;
std::array<uint32_t, 4> addresses{}; // sorted, network byte order
int peer_index(uint32_t ip) {
  for (unsigned i = 0; i < total; ++i)
    if (peer_be(i) == ip) return int(i);
  return -1;
}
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
unsigned pending = 0;
void probe() {
  Echo e;
  e.flags = options.load();
  e.serial = ++serial;
  requested = Clock::now();
  info.testing = true;
  pending = (1u << total) - 1;
  for (unsigned i = 0; i < total; ++i)
    sendto(fd, reinterpret_cast<const char*>(&e), sizeof e, 0,
           reinterpret_cast<const sockaddr*>(&peers[i]), sizeof peers[i]);
}
void echo(Echo e, Clock::time_point now, unsigned i) {
  if (e.magic != Echo{}.magic) return;
  if (!e.reply) {
    e.reply = 1;
    e.flags = options.load();
    sendto(fd, reinterpret_cast<const char*>(&e), sizeof e, 0,
           reinterpret_cast<const sockaddr*>(&peers[i]), sizeof peers[i]);
  } else if (e.reply == 1 && info.testing && e.serial == serial && (pending & (1u << i))) {
    if (pending == (1u << total) - 1) info.mismatch = false;
    info.mismatch |= e.flags != options.load();
    pending &= ~(1u << i);
    if (pending) return;
    info.ping_ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now - requested).count());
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
  std::array<Clock::time_point, 3> heard{};
  int host = -1;
  int slot(unsigned i) const {
    for (int j = 1; j < 4; ++j)
      if (room.nodes[j].present && room.nodes[j].ip == ntohl(to_guest_be(peer_be(i)))) return j;
    return 0;
  }
  bool valid_roster(Info& r, unsigned i) {
    if (!r.nodes[0].present || r.nodes[0].ip != ntohl(to_guest_be(peer_be(i))) ||
        r.count > r.limit || r.count > total + 1) return false;
    unsigned count = 0, mask = 0;
    for (unsigned j = 0; j < 8; ++j) {
      auto& node = r.nodes[j];
      if (!node.present) continue;
      auto ip = to_host_be(htonl(node.ip));
      if (j >= 4 || j >= r.limit || node.id != j || !ip ||
          memcmp(node.mac + 2, &ip, 4) || node.version != r.nodes[0].version) return false;
      unsigned bit = 1u << (node.ip & 7);
      if (mask & bit) return false;
      mask |= bit;
      node.name[32] = 0;
      ++count;
    }
    r.ssid[r.ssid_len] = 0;
    return count == r.count;
  }
  void send_to(Kind kind, int i) {
    if (i < 0 || unsigned(i) >= total) return;
    Packet p{};
    p.kind = kind;
    p.info = room;
    // Join carries only the applicant in slot 1. The host assigns its real slot.
    if (kind == Join) p.info.nodes[1] = me;
    if (sendto(fd, reinterpret_cast<const char*>(&p), sizeof p, 0,
               reinterpret_cast<const sockaddr*>(&peers[i]), sizeof peers[i]) < 0)
      log("lan: control send failed");
  }
  void send(Kind kind) {
    if (state == Hosting) {
      for (unsigned i = 0; i < total; ++i) {
        if (slot(i)) send_to(kind, i);
        else if (kind == Accept && !room.policy && room.count < room.limit) send_to(Offer, i);
      }
    } else send_to(kind, host);
    sent = Clock::now();
  }
  void remove_peer(unsigned i, const char* reason) {
    const int j = slot(i);
    if (!j) return;
    log("lan: removed node %d (%s)", j, reason);
    room.nodes[j] = {};
    --room.count;
    info.paired = room.count > 1;
    if (!info.paired) info.mismatch = false;
    changes[j] |= 2;
    notify();
    send(Accept);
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
      const int src = peer_index(from.sin_addr.s_addr);
      if (src < 0 || from.sin_port != htons(port))
        continue;
      if (n == sizeof(Echo)) {
        Echo e;
        memcpy(&e, &p, sizeof e);
        echo(e, now, src);
        continue;
      }
      if (n != sizeof p || p.magic != Packet{}.magic)
        continue;
      auto &r = p.info;
      if (r.size > 384 || r.ssid_len > 32 || r.limit < 2 || r.limit > 8 ||
          r.count > 4 || !r.count) continue;
      if (p.kind == Offer && (state == Ready || state == Station) && !joining &&
          r.count < r.limit && !r.policy && valid_roster(r, src)) {
        if (offer.count && host != src && now - seen < std::chrono::milliseconds(600)) continue;
        offer = r;
        host = src;
        seen = now;
        continue;
      }
      if (memcmp(room.session, r.session, 16) != 0) continue;
      if (state == Hosting) {
        int j = slot(src);
        if (p.kind == Join) {
          const auto& applicant = r.nodes[1];
          const auto ip = peer_be(src);
          if (applicant.ip != ntohl(to_guest_be(ip)) || memcmp(applicant.mac + 2, &ip, 4) ||
              applicant.version != room.nodes[0].version) continue;
          if (!j) {
            if (room.policy || room.count >= room.limit) continue;
            for (j = 1; j < room.limit && room.nodes[j].present; ++j) {}
            if (j >= room.limit) continue;
            auto& node = room.nodes[j];
            node = applicant;
            node.name[32] = 0;
            node.id = uint8_t(j);
            node.present = 1;
            ++room.count;
            changes[j] |= 1;
            notify();
            info.paired = true;
            log("lan: peer joined node=%d count=%u", j, room.count);
          }
          heard[src] = now;
          send(Accept);
        } else if (j && p.kind == Alive) heard[src] = now;
        else if (j && p.kind == Leave) remove_peer(src, "leave");
      } else if (host == src && ((state == Station && joining) || state == Joined)) {
        if (p.kind == Leave) {
          joining = false;
          offer = {};
          transition(Station);
        } else if (p.kind == Accept && valid_roster(r, src) && r.nodes[0].version == me.version) {
          bool included = false;
          for (int j = 1; j < 4; ++j)
            included |= r.nodes[j].present && r.nodes[j].ip == me.ip;
          if (!included) continue;
          bool changed = memcmp(&room, &r, sizeof room) != 0;
          for (int j = 0; j < 4; ++j) {
            const auto& prev = room.nodes[j];
            const auto& next = r.nodes[j];
            if (state == Joined && prev.present && (!next.present || prev.ip != next.ip)) changes[j] |= 2;
            if (next.present && (state != Joined || !prev.present || prev.ip != next.ip)) changes[j] |= 1;
          }
          room = r;
          last = now;
          joining = false;
          if (state != Joined) transition(Joined);
          else if (changed) notify();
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
    if (state == Hosting) {
      for (unsigned i = 0; i < total; ++i)
        if (slot(i) && now - heard[i] > std::chrono::seconds(10)) remove_peer(i, "timeout");
    } else if (state == Joined && now - last > std::chrono::seconds(10)) {
      info.timeout = true;
      info.ping_ms = -1;
      offer = {};
      transition(Station);
    }
    if (now - sent > std::chrono::milliseconds(250)) {
      if (state == Hosting) send(Accept);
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
      room.limit = std::clamp<int>(config.limit, 2, 4);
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
    case 205: {
      if (state != Hosting) return fail;
      const auto target = c.arg<uint32_t>(0);
      for (unsigned i = 0; i < total; ++i) {
        const auto j = slot(i);
        if (j && (unsigned(j) == target || total == 1)) {
          send_to(Leave, i);
          remove_peer(i, "rejected");
          break;
        }
      }
      break;
    }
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
  if (f >> c.local) {
    std::getline(f >> std::ws, c.peer);
    if (!c.peer.empty() && c.peer.back() == '\r') c.peer.pop_back();
  }
  if (c.local == "auto") c.local.clear();
  return c;
}
static std::vector<std::string> split_peers(const std::string& list) {
  std::vector<std::string> result;
  std::istringstream input(list);
  if (list.empty() || list.back() == ',') return {};
  for (std::string value; std::getline(input, value, ',');) {
    value.erase(0, value.find_first_not_of(" \t"));
    value.erase(value.find_last_not_of(" \t") + 1);
    in_addr addr{};
    if (!parse(value, addr) || result.size() == 3 ||
        std::find(result.begin(), result.end(), value) != result.end()) return {};
    result.push_back(value);
  }
  return result;
}
bool valid(const Config &c) {
  in_addr a{};
  auto list = split_peers(c.peer);
  return parse(c.local, a) && !list.empty() &&
         std::find(list.begin(), list.end(), c.local) == list.end();
}
// UDP connect selects a source interface via the OS routing table. No
// datagram is sent. Fail closed if a Tailscale peer routes via regular LAN.
static std::string route(const Config &c) {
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
std::string resolve_local(const Config &c) {
  std::string source;
  for (const auto& peer : split_peers(c.peer)) {
    auto ip = route({c.local, peer});
    if (ip.empty() || (!source.empty() && source != ip)) return {};
    source = ip;
  }
  return source;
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
unsigned peer_count() { return total; }
uint32_t peer_be(unsigned i) { return i < total ? peers[i].sin_addr.s_addr : 0; }
// Stable virtual /24 for every PC, independent of host and entry order.
uint32_t to_guest_be(uint32_t host) {
  for (unsigned i = 0; i <= total; ++i)
    if (addresses[i] == host) return htonl(0xc0a82d01u + i);
  return 0;
}
uint32_t to_host_be(uint32_t guest) {
  const unsigned i = ntohl(guest) - 0xc0a82d01u;
  return i <= total ? addresses[i] : 0;
}
uint32_t guest_local_be() { return to_guest_be(local_be()); }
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
  local.sin_family = AF_INET;
  local.sin_port = htons(port);
  parse(cfg.local, local.sin_addr);
  addresses[0] = local_be();
  total = 0;
  for (const auto& name : split_peers(cfg.peer)) {
    auto& p = peers[total];
    p = local;
    parse(name, p.sin_addr);
    addresses[++total] = p.sin_addr.s_addr;
  }
  std::sort(addresses.begin(), addresses.begin() + total + 1,
            [](uint32_t a, uint32_t b) { return ntohl(a) < ntohl(b); });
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
