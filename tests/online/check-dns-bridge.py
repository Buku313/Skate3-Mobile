"""Compile the production XNet DNS bridge with host memory/event test doubles."""
from pathlib import Path
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'rp6'))
from common import b, out, span, CXX
source = (b / 'third_party/rexglue-sdk/src/kernel/xam/xam_net.cpp').read_text()
start, end = span(source, 'u32 NetDll_XNetDnsLookup_entry(')
code = r'''
#include <cassert>
#include <arpa/inet.h>
#include <cstring>
#include <memory>
#include <iostream>
#include "rex/network/ipv4_dns.h"
namespace rex::network { void TraceOnlineCall(const char*, uint32_t = 0) {} }
using u32=uint32_t;
struct XNDNS { int32_t status; uint32_t cina; in_addr aina[8]; };
struct mapped_string {
  const char* p;
  explicit operator bool() const { return p; }
  const char* host_address() const { return p; }
};
using mapped_u32=uint32_t*;
template<class T> using object_ref=std::shared_ptr<T>;
bool xnet_host_dns=true, skate3_xnet_report_online=false, fail_alloc=false, published=false;
namespace rex::cvar { template<class T> T Query(const char*) { return T("192.0.2.20"); } }
uint32_t output=0;
XNDNS storage;
struct Memory {
  uint32_t SystemHeapAlloc(size_t size) { assert(size==sizeof(storage)); return fail_alloc?0:42; }
  template<class T> T TranslateVirtual(uint32_t addr) { assert(addr==42); return reinterpret_cast<T>(&storage); }
} memory;
struct XEvent {
  int calls=0;
  void Set(int, bool) {
    assert(output==42); assert(storage.status==0); assert(storage.cina==1);
    calls++; published=true;
  }
};
auto event=std::make_shared<XEvent>();
struct Objects {
  template<class T> object_ref<T> LookupObject(uint32_t handle) {
    return handle==1 ? event : nullptr;
  }
} objects;
#define REXCVAR_GET(x) (x)
#define REX_KERNEL_MEMORY() (&memory)
#define REX_KERNEL_OBJECTS() (&objects)
#define assert_not_null(x) assert(x)
'''
for signature in ['static uint32_t BlazeRedirectNBO()', 'static bool HostIsContentDownload(']:
    a, z = span(source, signature)
    code += source[a:z] + '\n'
code += source[start:end]
code += r'''
int main() {
  assert(NetDll_XNetDnsLookup_entry(0,{"127.0.0.1"},1,&output)==0);
  assert(published && event->calls==1);
  output=77; published=false;
  assert(NetDll_XNetDnsLookup_entry(0,{"127.0.0.1"},99,&output)==10022);
  assert(output==0&&!published);
  fail_alloc=true; output=77;
  assert(NetDll_XNetDnsLookup_entry(0,{"127.0.0.1"},1,&output)==10055);
  assert(output==0&&!published); fail_alloc=false;
  assert(NetDll_XNetDnsLookup_entry(0,{nullptr},0,&output)==10022);
  assert(NetDll_XNetDnsLookup_entry(0,{"127.0.0.1"},0,nullptr)==10022);
  assert(NetDll_XNetDnsLookup_entry(0,{""},0,&output)==0);
  assert(output==42&&storage.status==10022&&storage.cina==0);
  for(auto address:storage.aina) assert(address.s_addr==0);
  xnet_host_dns=false;
  assert(NetDll_XNetDnsLookup_entry(0,{"127.0.0.1"},0,&output)==0);
  assert(storage.status==1);
  skate3_xnet_report_online=true;
  assert(NetDll_XNetDnsLookup_entry(0,{"skate3_web"},1,&output)==0);
  assert(storage.status==0&&storage.cina==1);
  assert(storage.aina[0].s_addr==inet_addr("192.0.2.20"));
  assert(NetDll_XNetDnsLookup_entry(0,{"downloads.skate.online.ea.com"},0,&output)==0);
  assert(storage.status!=0&&storage.cina==0);
  std::cout<<"PASS: production DNS bridge publishes before event, handles allocation/handle failures, zeroes failed result, retains default offline behavior\n";
}
'''
cpp = out / 'dns-bridge.cpp'
cpp.write_text(code)
exe = out / 'dns-bridge'
subprocess.run([*CXX, '-std=c++20', '-fsanitize=address,undefined',
                '-I'+str(b/'third_party/rexglue-sdk/include'), str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
