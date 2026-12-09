"""Exercise production Xbox socket option/ioctl bridges on real POSIX sockets."""
from pathlib import Path
import subprocess,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'rp6'))
from common import b,out,span,CXX
s=(b/'third_party/rexglue-sdk/src/kernel/xam/xam_net.cpp').read_text()
code=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cerrno>
#include <memory>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define REX_PLATFORM_WIN32 0
using u32=uint32_t; using X_STATUS=int;
#define XSUCCEEDED(x) ((x)>=0)
#define XFAILED(x) ((x)<0)
#define REXKRNL_INFO(...) ((void)0)
struct mapped_void {
 uint8_t* p; operator uint8_t*() const {return p;}
 explicit operator bool() const {return p;}
 uint8_t* host_address() const {return p;}
};
using mapped_u32=uint32_t*;
namespace memory {
 template<class T> T load_and_swap(const void* p) {T v;memcpy(&v,p,sizeof(v));return __builtin_bswap32(v);}
 template<class T> void store_and_swap(void* p,T v){v=__builtin_bswap32(v);memcpy(p,&v,sizeof(v));}
}
namespace rex::network {void TraceOnlineCall(const char*,uint32_t=0){}}
namespace xboxkrnl {int xeRtlNtStatusToDosError(int){return 10022;}}
struct XThread {static inline uint32_t error;static void SetLastError(uint32_t e){error=e;}};
struct XSocket {int fd; uint64_t native_handle(){return fd;} int SetOption(u32,u32,mapped_void,u32){return 0;} int IOControl(u32,mapped_void){return -1;}};
auto sock=std::make_shared<XSocket>();
struct Objects {template<class T> std::shared_ptr<T> LookupObject(u32 h){return h==7?sock:nullptr;}} objects;
#define REX_KERNEL_OBJECTS() (&objects)
bool PacketLogEnabled(){return false;}
'''
for sig in ['static uint32_t GuestSocketError(', 'u32 NetDll_setsockopt_entry(', 'u32 NetDll_getsockopt_entry(', 'u32 NetDll_ioctlsocket_entry(']:
 a,z=span(s,sig);code+=s[a:z]+'\n'
code+=r'''
int main(){
 int fds[2]; assert(socketpair(AF_UNIX,SOCK_STREAM,0,fds)==0);sock->fd=fds[0];
 uint32_t val=0;memory::store_and_swap<uint32_t>(&val,16384);
 assert(NetDll_setsockopt_entry(0,7,0xffff,0x1002,{(uint8_t*)&val},4)==0);
 uint32_t len=4;val=0;
 assert(NetDll_getsockopt_entry(0,7,0xffff,0x1002,{(uint8_t*)&val},&len)==0);
 assert(memory::load_and_swap<uint32_t>(&val)>=16384);
 uint32_t old=val;len=2;
 assert(NetDll_getsockopt_entry(0,7,0xffff,0x1002,{(uint8_t*)&val},&len)==uint32_t(-1));
 assert(XThread::error==10022&&val==old);
 memory::store_and_swap<uint32_t>(&val,1);
 assert(NetDll_ioctlsocket_entry(0,7,0x8004667e,{(uint8_t*)&val})==0);
 char c;assert(recv(fds[0],&c,1,0)==-1);assert(GuestSocketError(errno)==10035);
 assert(send(fds[1],"abc",3,0)==3);val=0;
 assert(NetDll_ioctlsocket_entry(0,7,0x4004667f,{(uint8_t*)&val})==0);
 assert(memory::load_and_swap<uint32_t>(&val)==3);
 assert(GuestSocketError(EINPROGRESS)==10035);
 assert(GuestSocketError(ECONNREFUSED)==10061);
 close(fds[0]);close(fds[1]);
}
'''
cpp=out/'posix-sockets.cpp';cpp.write_text(code);exe=out/'posix-sockets'
subprocess.run([*CXX,'-std=c++20','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
print('PASS: production POSIX bridges, real receive buffer, nonblocking I/O, readable byte count, error translation and short output guard')
