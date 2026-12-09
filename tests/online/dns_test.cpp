#include "../../third_party/rexglue-sdk/include/rex/network/ipv4_dns.h"
#include <cassert>
#include <iostream>
#include <string>
int main() {
  using namespace rex::network;
  assert(ResolveIpv4(nullptr).status == 10022);
  assert(ResolveIpv4("").status == 10022);
  assert(ResolveIpv4(std::string(254, 'a').c_str()).status == 10022);
  auto loopback = ResolveIpv4("127.0.0.1");
  assert(loopback.status == 0 && loopback.count == 1);
  auto* bytes = reinterpret_cast<unsigned char*>(&loopback.addresses[0]);
  assert(bytes[0] == 127 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 1);
  assert(CollectIpv4Addresses(nullptr).status == 11001);
  sockaddr_in addresses[12]{};
  addrinfo entries[12]{};
  for (int i = 0; i < 12; ++i) {
    addresses[i].sin_addr.s_addr = htonl(0x0A000001 + i);
    entries[i].ai_family = AF_INET;
    entries[i].ai_addr = reinterpret_cast<sockaddr*>(&addresses[i]);
    entries[i].ai_addrlen = sizeof(sockaddr_in);
    if (i < 11) entries[i].ai_next = &entries[i + 1];
  }
  auto bounded = CollectIpv4Addresses(entries);
  assert(bounded.count == 8 && bounded.status == 0);
  for (auto& address : addresses) address.sin_addr = addresses[0].sin_addr;
  assert(CollectIpv4Addresses(entries).count == 1);
  for (auto& entry : entries) entry.ai_addrlen = 1;
  assert(CollectIpv4Addresses(entries).count == 0);
  std::cout << "PASS: numeric host resolution, IPv4 byte order, deduplication, eight-address bound, invalid inputs and malformed results\n";
}
