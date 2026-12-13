#pragma once
#include <cstdint>
#include <string>
namespace nx {
struct Service;
}
#include <memory>
namespace nx::lan {
std::shared_ptr<Service> service();
struct Config {
  std::string local, peer;
};
Config read_config();
bool save_config(const Config &);
bool valid(const Config &);
std::string resolve_local(const Config &);
void init();
bool enabled();
bool connected();
uint32_t local_be();
uint32_t peer_be();
uint32_t guest_local_be();
uint32_t guest_peer_be();
void poll();
} // namespace nx::lan
