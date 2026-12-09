"""Exercise production XSocket datagram paths and endian wrappers on real UDP."""
from pathlib import Path
import subprocess,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'rp6'))
from common import b,out,span,CXX
sdk=b/'third_party/rexglue-sdk'
s=(sdk/'src/system/xsocket.cpp').read_text()
t=(sdk/'include/rex/types.h').read_text()
h=(sdk/'include/rex/system/xsocket.h').read_text()
code='''#include <bit>
#include <type_traits>
#include <cstdint>
#include <cstring>
#include <cassert>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
namespace rex {
'''+t[t.index('template <class T>'):t.index('template <typename T>\nusing le')]+'''}
'''
code+=h[h.index('struct XSOCKADDR_IN {'):h.index('class XSocket :')]
code+='''struct XSocket {int native_handle_; int SendTo(uint8_t*,uint32_t,uint32_t,N_XSOCKADDR_IN*,uint32_t); int RecvFrom(uint8_t*,uint32_t,uint32_t,N_XSOCKADDR_IN*,uint32_t*);};\n'''
for sig in ['int XSocket::SendTo(', 'int XSocket::RecvFrom(']:
 a,z=span(s,sig);code+=s[a:z]+'\n'
code+='''int main(){
 int a=socket(AF_INET,SOCK_DGRAM,0),b=socket(AF_INET,SOCK_DGRAM,0);assert(a>=0&&b>=0);
 sockaddr_in endpoint{};endpoint.sin_family=AF_INET;endpoint.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(b,(sockaddr*)&endpoint,sizeof(endpoint))==0);
 socklen_t size=sizeof(endpoint);assert(getsockname(b,(sockaddr*)&endpoint,&size)==0);
 timeval timeout{1,0};setsockopt(b,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
 XSocket sender{a},receiver{b};N_XSOCKADDR_IN destination{};destination.sin_family=AF_INET;destination.sin_addr=INADDR_LOOPBACK;destination.sin_port=ntohs(endpoint.sin_port);
 uint8_t data[4]={1,2,3,4},received[4]={};assert(sender.SendTo(data,4,0,&destination,sizeof(destination))==4);
 N_XSOCKADDR_IN source{};uint32_t len=sizeof(source);assert(receiver.RecvFrom(received,4,0,&source,&len)==4);assert(memcmp(data,received,4)==0);
 sockaddr_in actual{};size=sizeof(actual);assert(getsockname(a,(sockaddr*)&actual,&size)==0);
 assert(uint32_t(source.sin_addr)==INADDR_LOOPBACK);assert(uint16_t(source.sin_port)==ntohs(actual.sin_port));
 assert(receiver.SendTo(received,4,0,&source,len)==4);assert(recv(a,received,4,0)==4);
 auto saved=source;len=123;assert(receiver.RecvFrom(received,4,MSG_DONTWAIT,&source,&len)==-1);assert(memcmp(&saved,&source,sizeof(source))==0&&len==123);
 close(a);close(b);
}'''
cpp=out/'udp-addresses.cpp';cpp.write_text(code);exe=out/'udp-addresses'
subprocess.run([*CXX,'-std=c++23','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
print('PASS: production UDP send/receive, exact peer address/port, round trip, failed receive preserves outputs')
