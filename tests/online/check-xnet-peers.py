"""Exercise production XNADDR peer mapping, using real network-byte-order fields."""
from pathlib import Path
import subprocess,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'rp6'))
from common import b,out,span,CXX
s=(b/'third_party/rexglue-sdk/src/kernel/xam/xam_net.cpp').read_text()
t=(b/'third_party/rexglue-sdk/include/rex/types.h').read_text()
code='''#include <bit>
#include <type_traits>
#include <cstdint>
#include <cstring>
#include <array>
#include <map>
#include <mutex>
#include <cassert>
#include <arpa/inet.h>
namespace rex {
'''+t[t.index('template <class T>'):t.index('template <typename T>\nusing le')]+'''}
using u32=uint32_t;
template<class T> struct ppc_ptr_t {T* p; explicit operator bool()const{return p;} T* operator->()const{return p;} T* host_address()const{return p;}};
struct mapped_void {void* p; explicit operator bool()const{return p;} void* host_address()const{return p;}};
bool online=true;
#define REXCVAR_GET(x) online
#define REXKRNL_INFO(...) ((void)0)
bool PacketLogEnabled(){return false;}
'''
a=s.index('typedef struct {\n  // FYI: IN_ADDR');z=s.index('typedef struct {',a+15);code+=s[a:z]
for sig in ['u32 NetDll_XNetXnAddrToInAddr_entry(', 'u32 NetDll_XNetInAddrToXnAddr_entry(']:
 a,z=span(s,sig);code+=s[a:z]+'\n'
code+='''int main(){
 XNADDR peer{};peer.ina.s_addr=inet_addr("192.168.40.18");peer.inaOnline=peer.ina;peer.wPortOnline=34643;
 uint8_t key[8]={1,2,3,4,5,6,7,8},outputKey[8]={};uint32_t ip=0;
 assert(NetDll_XNetXnAddrToInAddr_entry(1,{&peer},{key},{&ip})==0);
 assert(ip==inet_addr("192.168.40.18"));XNADDR restored{};
 assert(NetDll_XNetInAddrToXnAddr_entry(1,ntohl(ip),{&restored},{outputKey})==0);
 assert(memcmp(&peer,&restored,sizeof(peer))==0&&memcmp(key,outputKey,8)==0);
 assert(NetDll_XNetInAddrToXnAddr_entry(1,0x11223344,{&restored},{outputKey})!=0);
 peer.inaOnline.s_addr=0;assert(NetDll_XNetXnAddrToInAddr_entry(1,{&peer},{key},{&ip})==0);
 assert(ip==peer.ina.s_addr);peer.ina.s_addr=0;ip=0x12345678;
 assert(NetDll_XNetXnAddrToInAddr_entry(1,{&peer},{key},{&ip})!=0&&ip==0x12345678);
 online=false;assert(NetDll_XNetInAddrToXnAddr_entry(1,0xc0a82812,{&restored},{outputKey})!=0);
 assert(NetDll_XNetXnAddrToInAddr_entry(1,{nullptr},{nullptr},{&ip})!=0);
}'''
cpp=out/'xnet-peers.cpp';cpp.write_text(code);exe=out/'xnet-peers'
subprocess.run([*CXX,'-std=c++23','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
print('PASS: production peer forward/reverse mapping, XNKID preservation, network byte order, local fallback and offline/error guards')
