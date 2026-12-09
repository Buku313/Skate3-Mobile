#include "rex/network/async_udp.h"
#include <cassert>
#include <future>
#include <unistd.h>
using namespace std::chrono_literals;
int main() {
 int a=socket(AF_INET, SOCK_DGRAM, 0), b=socket(AF_INET, SOCK_DGRAM, 0); assert(a>=0&&b>=0);
 sockaddr_in address{}; address.sin_family=AF_INET; address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(b,(sockaddr*)&address,sizeof(address))==0);
 socklen_t len=sizeof(address); assert(getsockname(b,(sockaddr*)&address,&len)==0);
 auto send=[&]{assert(sendto(a,"test",4,0,(sockaddr*)&address,len)==4);};
 std::promise<int> cancelled, destroyed;
 {
 rex::network::AsyncUdpReceiver receiver(b);
 std::promise<int> packet;
 assert(receiver.Submit(16,0,[&](int e,size_t n,const uint8_t* data,const sockaddr_in& peer){assert(!e&&n==4&&data[0]=='t'&&ntohl(peer.sin_addr.s_addr)==INADDR_LOOPBACK);packet.set_value(1);}));
 auto f=packet.get_future(); assert(f.wait_for(10ms)==std::future_status::timeout); send(); assert(f.wait_for(2s)==std::future_status::ready&&f.get()==1);
 std::promise<int> truncated; assert(receiver.Submit(2,0,[&](int e,size_t,const uint8_t*,const sockaddr_in&){truncated.set_value(e);}));send();auto t=truncated.get_future();assert(t.wait_for(2s)==std::future_status::ready&&t.get()==EMSGSIZE);
 assert(receiver.Submit(16,0,[&](int e,size_t n,const uint8_t*,const sockaddr_in&){assert(n==0);cancelled.set_value(e);}));receiver.Cancel();assert(cancelled.get_future().get()==ECANCELED);
 assert(receiver.Submit(16,0,[&](int e,size_t,const uint8_t*,const sockaddr_in&){destroyed.set_value(e);}));
 }
 assert(destroyed.get_future().get()==ECANCELED);close(a);close(b);
}
