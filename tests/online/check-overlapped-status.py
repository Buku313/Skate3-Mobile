from pathlib import Path
import subprocess,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'rp6'))
from common import b,out,span,CXX
sdk=b/'third_party/rexglue-sdk'
s=(sdk/'src/kernel/xam/xam_net.cpp').read_text();t=(sdk/'include/rex/types.h').read_text()
code='#include <bit>\n#include <type_traits>\n#include <cstdint>\n#include <mutex>\n#include <cassert>\nnamespace rex {\n'+t[t.index('template <class T>'):t.index('template <typename T>\nusing le')]+'}\n'
a=s.index('struct XWSAOVERLAPPED {');z=s.index('\n};',a)+3;code+=s[a:z]+'\nstatic std::mutex overlapped_status_mutex;\n'
for sig in ['static void StoreOverlappedStatus(', 'static uint32_t LoadOverlappedStatus(']:
 a,z=span(s,sig);code+=s[a:z]+'\n'
code+='''int main(){ XWSAOVERLAPPED o{}; o.internal=123; o.event_handle=0x11223344;
 StoreOverlappedStatus(&o,997);assert(LoadOverlappedStatus(&o)==997&&o.offset.high==0);
 StoreOverlappedStatus(&o,0);assert(LoadOverlappedStatus(&o)==0&&o.offset.high==1&&o.internal==123&&o.internal_high==0);
 const auto* raw=(const uint8_t*)&o; assert(raw[3]==123&&raw[15]==1&&raw[16]==0x11);
 StoreOverlappedStatus(&o,995);assert(LoadOverlappedStatus(&o)==995&&o.internal_high==995&&o.offset.high==1);
}'''
cpp=out/'overlapped-status.cpp';cpp.write_text(code);exe=out/'overlapped-status'
subprocess.run([*CXX,'-std=c++23','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
print('PASS Xbox WSA completion layout, pending/success/cancel and byte order')
