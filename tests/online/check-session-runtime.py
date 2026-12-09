from pathlib import Path
root=Path(__file__).resolve().parents[2]
p=root/'third_party/rexglue-sdk'
s=(p/'src/system/xsession.cpp').read_text();s='\n'.join(x for x in s.splitlines() if not x.startswith('#include <rex/'))
h=(p/'include/rex/system/xsession.h').read_text();h='\n'.join(x for x in h.splitlines() if not x.startswith('#include <rex/') and x!='#pragma once')
prefix='''#include <cstdint>
#include <vector>
#include <optional>
#include <cassert>
#include <cstring>
#define REXKRNL_INFO(...) ((void)0)
namespace rex::memory {
template<class T> T load_and_swap(const void* p){T v=0;for(size_t i=0;i<sizeof(T);++i)v=(v<<8)|((const uint8_t*)p)[i];return v;}
template<class T> void store_and_swap(void* p,T v){for(size_t i=0;i<sizeof(T);++i){((uint8_t*)p)[sizeof(T)-1-i]=v;v>>=8;}}
}
namespace rex::system {
struct X_DISPATCH_HEADER {uint8_t data[16];};
struct Profile {uint64_t xuid(){return 0x12345678;}};
struct Memory {std::vector<uint8_t> data=std::vector<uint8_t>(65536);uint8_t* TranslateVirtual(uint32_t p){assert(p<data.size());return data.data()+p;}};
struct KernelState {Memory mem;Profile profile;Profile* user_profile(){return &profile;}std::optional<uint32_t> GetUserContext(uint32_t,uint32_t){return 0;}};
class XObject {public:enum class Type{Session};XObject(KernelState* k,Type):k(k){}Memory* memory(){return &k->mem;}KernelState* kernel_state(){return k;}uint32_t handle(){return 42;}uint8_t* CreateNative(uint32_t){return memory()->TranslateVirtual(16);}KernelState* k;};
}
namespace rex::kernel::xam {void FillSessionHostAddress(void* p){std::memset(p,0x41,36);}}
'''
test='''
int main(){using namespace rex::system;using namespace rex::memory;
KernelState kernel;XSession host(&kernel);assert(host.Initialize());uint8_t args[28]{};
auto set=[&](size_t offset,uint32_t value){store_and_swap<uint32_t>(args+offset,value);};
set(4,0x2f);set(8,2);set(12,1);set(20,1024);set(24,1200);
assert(host.Dispatch(0xB0010,args)==0);assert(kernel.mem.data[1024]==0xAE);
assert(load_and_swap<uint64_t>(&kernel.mem.data[1200])!=0);
assert(host.Dispatch(0xB0010,args)==87);
set(4,1);set(8,0);set(12,1300);set(16,1400);
assert(host.Dispatch(0xB0012,args)==0);assert(host.Dispatch(0xB0012,args)==0);
set(4,143);set(8,2000);assert(host.Dispatch(0xB001D,args)==122);
set(4,144);kernel.mem.data[2144]=0xAA;assert(host.Dispatch(0xB001D,args)==0);
assert(load_and_swap<uint32_t>(&kernel.mem.data[2032])==1);
assert(load_and_swap<uint32_t>(&kernel.mem.data[2124])==2128);
assert(load_and_swap<uint64_t>(&kernel.mem.data[2128])==0x12345678);
assert(kernel.mem.data[2144]==0xAA);
assert(host.Dispatch(0xB0014,args)==0);assert(host.Dispatch(0xB0015,args)==0);
assert(host.Dispatch(0xB0011,args)==0);assert(host.Dispatch(0xB0014,args)==6);
XSession client(&kernel);set(4,0x2e);set(8,2);set(12,1);set(16,0);set(20,1024);set(24,1200);
assert(client.Dispatch(0xB0010,args)==0);
}
'''
import tempfile, subprocess
with tempfile.TemporaryDirectory() as directory:
    source=Path(directory)/'session.cpp'
    executable=Path(directory)/'session-test'
    source.write_text(prefix+h+'\n'+s+test)
    subprocess.run(['clang++','-std=c++20','-fsanitize=address,undefined',str(source),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
print('Production session lifecycle and guest output bounds passed')
