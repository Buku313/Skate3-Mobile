// Narrow TU3 gameplay observations, informed by SK8's MIT trick-pipeline
// research (provenance/license: server/dedicated/UPSTREAM.txt). No custom trick
// modifications: every wrapper calls the original guest implementation.
#include "generated/skate3_init.h"
#include "skate3_fullmap.h"
#include "native/skate3_native_guest_read.h"
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>

namespace {
std::atomic<uint32_t> local_actor{0},local_holder{0};
std::mutex ownership_mutex;
struct Path {uint32_t entry=0,member=0;bool direct=false;};
Path holder_path;
uint32_t cached_actor=0,cached_phys=0;
std::map<uint32_t,uint64_t> retry_after;
uint64_t ClockUs(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
bool Heap(uint32_t address,uint32_t count=4){return address>=0x40000000u&&address<=0x72000000u-count&&(address&3)==0;}
uint32_t Word(uint8_t* base,uint32_t address){
 uint32_t raw=0;if(!Heap(address)||!skate3::native_scene::GuestTryCopy(&raw,base+address,4))return 0;
 return __builtin_bswap32(raw);
}
bool Bounds(uint8_t* base,uint32_t actor,uint32_t& begin,uint32_t& end){
 begin=Word(base,actor+4);end=Word(base,actor+8);
 return Heap(begin)&&end>=begin&&end<=0x72000000u&&end-begin<=4096&&(end-begin)%8==0;
}
bool Validate(uint8_t* base,uint32_t actor,uint32_t phys,const Path& path){
 uint32_t begin,end;if(!Bounds(base,actor,begin,end)||path.entry>=end-begin)return false;
 uint32_t component=Word(base,begin+path.entry);
 return path.direct?component==phys:Heap(component,2048)&&Word(base,component+path.member)==phys;
}
bool Find(uint8_t* base,uint32_t actor,uint32_t phys,Path& path){
 uint32_t begin,end;if(!Heap(phys)||!Bounds(base,actor,begin,end))return false;
 for(uint32_t entry=begin;entry<end;entry+=8){
  uint32_t component=Word(base,entry+4);
  if(component==phys){path={entry+4-begin,0,true};return true;}
  if(!Heap(component,2048))continue;
  std::array<uint32_t,512> words{};
  if(!skate3::native_scene::GuestTryCopy(words.data(),base+component,sizeof(words)))continue;
  for(uint32_t i=0;i<words.size();++i)if(__builtin_bswap32(words[i])==phys){path={entry+4-begin,i*4,false};return true;}
 }
 return false;
}
void ObserveModule(uint8_t* base,uint32_t module){
 if(!skate3::fullmap::Active())return;
 uint32_t actor=local_actor.load(),phys=Word(base,module),holder=Word(base,module+36);
 if(!actor||!Heap(holder,7264))return;
 std::lock_guard lock(ownership_mutex);
 if(cached_actor==actor&&cached_phys==phys&&Validate(base,actor,phys,holder_path)){local_holder=holder;return;}
 uint64_t now=ClockUs();
 if(retry_after.contains(module)&&retry_after[module]>now)return;
 if(retry_after.size()>=32)retry_after.clear();retry_after[module]=now+500000;
 Path path;if(!Find(base,actor,phys,path))return;
 cached_actor=actor;cached_phys=phys;holder_path=path;local_holder=holder;
 REXLOG_INFO("fullmap: verified player-0 score ownership actor={:08X} holder={:08X}",actor,holder);
}
}
extern "C" REX_FUNC(sub_825999F0){
 const uint32_t listener=ctx.r3.u32;
 __imp__sub_825999F0(ctx,base);
 if(!skate3::fullmap::Active()||!Heap(listener,8)||Word(base,listener)!=0)return;
 uint32_t actor=Word(base,listener+4);
 if(Heap(actor)&&local_actor.exchange(actor)!=actor){local_holder=0;}
}
extern "C" REX_FUNC(sub_82DA33E0){
 ObserveModule(base,ctx.r3.u32);
 __imp__sub_82DA33E0(ctx,base);
}
extern "C" REX_FUNC(sub_82DA6538){
 // TU3 stores this exact f1 value in the player's score display at +108.
 // Only a committed positive reward belonging to player zero is reported.
 uint32_t holder=ctx.r3.u32;
 float points=static_cast<float>(ctx.f1.f64);
 bool committed=(ctx.r5.u32&255)!=0;
 bool owned=holder&&holder==local_holder.load();
 __imp__sub_82DA6538(ctx,base);
 if(owned&&committed&&std::isfinite(points)&&points>0&&points<=1000000)
  skate3::fullmap::RecordLandedScore(points);
}

// Observe the game's own travel requests to establish the cross-map ABI.
// This wrapper does not redirect travel or change saves.
extern "C" REX_FUNC(sub_82706F50){
 if(skate3::fullmap::Active()){
  std::array<uint32_t,16> matrix{};
  if(skate3::native_scene::GuestTryCopy(matrix.data(),base+ctx.r4.u32,sizeof(matrix)))
   REXLOG_INFO("fullmap: guest travel caller={:08X} owner={:08X} args={},{},{},{},{} xyz={},{},{}",
    uint32_t(ctx.lr),ctx.r3.u32,ctx.r5.u32,ctx.r6.u32,ctx.r7.u32,ctx.r8.u32,ctx.r9.u32,
    std::bit_cast<float>(__builtin_bswap32(matrix[12])),std::bit_cast<float>(__builtin_bswap32(matrix[13])),std::bit_cast<float>(__builtin_bswap32(matrix[14])));
 }
 __imp__sub_82706F50(ctx,base);
 skate3::fullmap::RetrySpawnAfterTravel();
}
