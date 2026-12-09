#include "skate3_fullmap.h"
#include "skate3_native_scene.h"
#include "skate3_penguin_mod.h"
#include "online/fullmap_wire.h"
#include "skate3_multiplayer_protocol_v12.h"
#include "skate3_multiplayer_reliable_channel.h"
#include "generated/skate3_init.h"
#include "native/skate3_native_guest_read.h"
#include <rex/logging.h>
#include <rex/kernel/guest_presence.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <memory>
#include <random>
#include <thread>
#if defined(__ANDROID__)
#include <jni.h>
#endif
#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <poll.h>
#endif
namespace skate3::fullmap {
namespace {
namespace wire=skate3::multiplayer::protocol_v12;
using Clock=std::chrono::steady_clock;
uint64_t Now(){return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();}
constexpr uint64_t kMap=0x534633504F525431ull; // Full-map Port Carverton, schema 1.
struct Remote {
 std::shared_ptr<const Frame> frame;
 std::shared_ptr<const Frame> prev_frame;
 uint64_t seen=0, prev_seen=0, interval=66667;
 uint32_t sequence=0;
};
std::mutex mutex;
std::shared_ptr<const Frame> local;
constexpr uint64_t kPoseIntervalUs=66667; // 15 Hz moving cadence + client interpolation.
constexpr uint64_t kIdleKeepaliveUs=500000; // 2 Hz keepalive when stationary.
std::map<uint64_t,Remote> remotes;
std::atomic<bool> running{false}, connected{false};
std::atomic<uint64_t> last_skater_tick_at{0}, session_gen{0};
std::atomic<bool> ever_entered_gameplay{false};
std::thread worker;
std::deque<std::pair<std::string,std::string>> outgoing_events,incoming_events;
enum class Phase { Loading, Connecting, Spawning, Ready, Reconnecting, Failed };
Phase phase=Phase::Loading;
std::string failure;
std::array<float,3> spawn_position{};
std::atomic<bool> spawn_pending{false}, spawn_posted{false}, spawn_ready{false};
std::atomic<uint64_t> spawn_requested_at{0};
std::atomic<uint64_t> spawn_posted_at{0};
std::atomic<int> spawn_attempts{0};
bool InActiveGameplay(uint64_t now) {
 if(rex::kernel::guest_presence::GameplayContextValue()==1){
  ever_entered_gameplay.store(true,std::memory_order_relaxed);
  return true;
 }
 // Map travel can leave XUserSetContext(0x8001) at 0 until Pause toggles it.
 // Once gameplay has started, live SkaterPresEntity ticks confirm active play.
 if(ever_entered_gameplay.load(std::memory_order_relaxed)){
  uint64_t tick=last_skater_tick_at.load(std::memory_order_relaxed);
  return tick!=0 && now>=tick && (now-tick)<500000;
 }
 return false;
}
void SetPhase(Phase next, std::string error={}) {
 std::lock_guard lock(mutex);phase=next;failure=std::move(error);
}
struct Assembly {uint32_t sequence=0,total=0;uint16_t count=0,version=0;uint64_t started=0;std::vector<uint8_t> bytes,received;};
#if !defined(_WIN32)
void Run(std::string host,uint16_t port){
 addrinfo hints{};hints.ai_family=AF_INET;hints.ai_socktype=SOCK_DGRAM;addrinfo* found=nullptr;
 if(getaddrinfo(host.c_str(),nullptr,&hints,&found)!=0){SetPhase(Phase::Failed,"Cannot resolve server");return;}
 sockaddr_in address=*reinterpret_cast<sockaddr_in*>(found->ai_addr);freeaddrinfo(found);address.sin_port=htons(port);
 int socket_fd=socket(AF_INET,SOCK_DGRAM,0);if(socket_fd<0){SetPhase(Phase::Failed,"Cannot open connection");return;}
 if(connect(socket_fd,reinterpret_cast<sockaddr*>(&address),sizeof(address))<0){close(socket_fd);SetPhase(Phase::Failed,"Cannot reach server");return;}
 std::random_device random;uint64_t nonce=(uint64_t(random())<<32)|random();if(!nonce)nonce=1;
 uint16_t role=0;uint32_t session=0,sequence=0;uint64_t last_register=0,last_send=0,last_beacon=0;
 std::map<uint64_t,Assembly> assemblies;
 multiplayer::ReliableSender event_sender;
 multiplayer::ReliableReceiver event_receiver;
 uint32_t event_sequence=0;
 auto send_envelope=[&](wire::MessageKind kind,std::span<const uint8_t> payload){
  std::array<uint8_t,1200> data{};wire::Envelope header{};header.kind=kind;header.payload_bytes=payload.size();
  header.sender_role=role?role:1;header.sender_session=session?session:1;header.sequence=sequence;header.sender_time_us=Now();
  if(!wire::EncodeEnvelope(header,std::span(data).first(wire::kEnvelopeBytes)))return;
  std::memcpy(data.data()+wire::kEnvelopeBytes,payload.data(),payload.size());
  send(socket_fd,data.data(),wire::kEnvelopeBytes+payload.size(),MSG_DONTWAIT);
 };
 uint32_t completed_frames=0;
 uint64_t pose_bytes=0,pose_frames=0,stats_at=Now();
 std::array<float,3> last_position{};
 bool entered_world=false;
 uint64_t first_register=0,last_ack=0;
 std::shared_ptr<const Frame> last_sent;
 while(running.load()){
  uint64_t now=Now();
  std::shared_ptr<const Frame> current;{std::lock_guard lock(mutex);current=local;}
  if(current&&!current->parts.empty()){
   if(!entered_world)SetPhase(Phase::Connecting);
   entered_world=true;std::copy_n(current->position,3,last_position.begin());
  }
  if(role&&last_ack&&now-last_ack>12000000){connected=false;SetPhase(Phase::Reconnecting);}
  if(!role&&first_register&&now-first_register>20000000){SetPhase(Phase::Failed,"Server did not answer. Leave and try again.");break;}
  if(entered_world&&now-last_register>=(role?5000000u:1000000u)){
   wire::RelayRegister request{.requested_map_hash=kMap,.token_hash=0,.client_nonce=nonce};
   std::array<uint8_t,wire::kRelayRegisterPayloadBytes> bytes{};if(!wire::EncodeRelayRegister(request,bytes))continue;
   send_envelope(wire::MessageKind::kRelayRegister,bytes);last_register=now;if(!first_register)first_register=now;
  }
  if(role&&spawn_ready&&now-last_beacon>=500000){wire::PresenceBeacon beacon{.map_hash=kMap,.x=last_position[0],.y=last_position[1],.z=last_position[2]};
    std::array<uint8_t,wire::kPresenceBeaconPayloadBytes> bytes{};if(wire::EncodePresenceBeacon(beacon,bytes))send_envelope(wire::MessageKind::kPresenceBeacon,bytes);last_beacon=now;}
  if(role&&spawn_ready&&current&&current!=last_sent&&!current->parts.empty()&&now-last_send>=kPoseIntervalUs){
   const bool unchanged=last_sent&&FramesNearlyEqual(*current,*last_sent);
   if(!unchanged||now-last_send>=kIdleKeepaliveUs){
    std::vector<uint8_t> bytes;uint16_t version=kFrameVersionRaw;
    if(EncodeBest(*current,bytes,version)){
     ++sequence;++pose_frames;pose_bytes+=bytes.size();uint16_t count=(bytes.size()+kChunkBytes-1)/kChunkBytes;
     for(uint16_t i=0;i<count;++i){Fragment part;part.version=version;part.role=role;part.session=session;part.sequence=sequence;part.total=bytes.size();part.index=i;part.count=count;
      size_t size=std::min(kChunkBytes,bytes.size()-i*kChunkBytes);part.bytes=offsetof(Fragment,payload)+size;
      std::memcpy(part.payload,bytes.data()+i*kChunkBytes,size);send(socket_fd,&part,part.bytes,MSG_DONTWAIT);}
    }
    last_send=now-(now-last_send)%kPoseIntervalUs;last_sent=current;
   }
  }
  if(role){
   {std::lock_guard lock(mutex);while(!outgoing_events.empty()){
    auto& event=outgoing_events.front();std::vector<uint8_t> message;
    if(wire::EncodeScriptEventMessage(event.first,event.second,message))event_sender.Queue(std::move(message),0);
    outgoing_events.pop_front();
   }}
   std::vector<multiplayer::ReliableOutboundFragment> fragments;event_sender.Collect(now,fragments);
   for(const auto& fragment:fragments){
    wire::Envelope h{};h.kind=wire::MessageKind::kReliableStream;h.flags=wire::kFlagReliable;
    h.payload_bytes=wire::kReliableHeaderBytes+wire::ReliableFragmentByteCount(fragment.header.total_bytes,fragment.header.fragment_index);
    h.sender_role=role;h.sender_session=session;h.stream_id=wire::kReliableChannelScriptEvent;h.sequence=++event_sequence;h.sender_time_us=now;
    std::array<uint8_t,wire::kMaximumDatagramBytes> packet{};size_t n=wire::kEnvelopeBytes+h.payload_bytes;
    if(wire::EncodeReliableDatagram(h,fragment.header,fragment.payload,std::span(packet).first(n)))send(socket_fd,packet.data(),n,MSG_DONTWAIT);
   }
  }
  if(now-stats_at>=10000000){
   const double seconds=double(now-stats_at)/1000000.0;
   REXLOG_INFO("fullmap: pose tx {:.1f} Hz {:.1f} KiB/s (payload), peers={}",double(pose_frames)/seconds,double(pose_bytes)/seconds/1024.0,assemblies.size());
   pose_frames=0;pose_bytes=0;stats_at=now;
  }
  pollfd poll_fd{socket_fd,POLLIN,0};if(poll(&poll_fd,1,10)>0){
   std::array<uint8_t,1500> bytes{};ssize_t size=recv(socket_fd,bytes.data(),bytes.size(),MSG_DONTWAIT);
   if(size<=0)continue;auto packet=std::span(bytes).first(size);wire::Envelope header;
   if(wire::DecodeEnvelope(packet,header)&&header.kind==wire::MessageKind::kRelayRegisterAck){
    wire::RelayRegisterAck ack;if(wire::DecodeRelayRegisterAck(packet.subspan(wire::kEnvelopeBytes),ack)){
     if(ack.status!=wire::RelayRegisterStatus::kOk){SetPhase(Phase::Failed,"Server refused admission");REXLOG_ERROR("fullmap: server refused admission status={}",int(ack.status));break;}
     if(!ack.assigned_role||!ack.assigned_session)continue;
     if(role!=ack.assigned_role||session!=ack.assigned_session){
      role=ack.assigned_role;session=ack.assigned_session;last_beacon=0;assemblies.clear();event_sender={};event_receiver={};
      {std::lock_guard lock(mutex);remotes.clear();incoming_events.clear();outgoing_events.clear();outgoing_events.emplace_back("social:sync","[]");}
      REXLOG_INFO("fullmap: admitted role={} session={}",role,session);
     }
     last_ack=now;connected=true;
     if(!spawn_requested_at.load()){
      {std::lock_guard lock(mutex);spawn_position={299.57f+float((role-1)%4)*2.5f,74.14f,-434.92f+float((role-1)/4)*2.5f};phase=Phase::Spawning;}
      spawn_requested_at=now;spawn_pending=true;
     }else if(spawn_ready)SetPhase(Phase::Ready);
    }continue;
   }
   if(wire::DecodeEnvelope(packet,header)&&role){
    if(header.kind==wire::MessageKind::kReliableAck){
     wire::ReliableAck ack;if(wire::DecodeReliableAckDatagram(packet,header,ack)&&ack.channel==wire::kReliableChannelScriptEvent)event_sender.Acknowledge(ack);
     continue;
    }
    if(header.kind==wire::MessageKind::kReliableStream){
     wire::ReliableHeader h;std::span<const uint8_t> fragment;
     if(!wire::DecodeReliableDatagram(packet,header,h,fragment)||header.stream_id!=wire::kReliableChannelScriptEvent||h.target_role!=role)continue;
     std::vector<std::vector<uint8_t>> delivered;event_receiver.Accept(h,fragment,delivered);
     for(auto& message:delivered){std::string event,args;if(wire::DecodeScriptEventMessage(message,event,args)&&args.size()<=32768){
      std::lock_guard lock(mutex);if(incoming_events.size()>=64)incoming_events.pop_front();incoming_events.emplace_back(std::move(event),std::move(args));
     }}
     auto ack=event_receiver.BuildAck(wire::kReliableChannelScriptEvent);
     wire::Envelope reply{};reply.kind=wire::MessageKind::kReliableAck;reply.flags=wire::kFlagReliable;reply.payload_bytes=wire::kReliableAckPayloadBytes;
     reply.sender_role=role;reply.sender_session=session;reply.stream_id=wire::kReliableChannelScriptEvent;reply.sequence=++event_sequence;reply.sender_time_us=now;
     std::array<uint8_t,wire::kEnvelopeBytes+wire::kReliableAckPayloadBytes> bytes{};
     if(wire::EncodeReliableAckDatagram(reply,ack,bytes))send(socket_fd,bytes.data(),bytes.size(),MSG_DONTWAIT);
     continue;
    }
   }
   if(size<ssize_t(offsetof(Fragment,payload)))continue;Fragment part{};std::memcpy(&part,bytes.data(),std::min(size_t(size),sizeof(part)));
   if(part.magic!=kFrameMagic||(part.version!=kFrameVersionRaw&&part.version!=kFrameVersionCompact)||part.bytes!=size||!part.role||part.role==role||!part.session||!part.total||part.total>kMaxFrameBytes||!part.count||part.count!=(part.total+kChunkBytes-1)/kChunkBytes||part.index>=part.count)continue;
   size_t offset=size_t(part.index)*kChunkBytes,want=std::min(kChunkBytes,size_t(part.total)-offset);
   if(size!=ssize_t(offsetof(Fragment,payload)+want))continue;
   uint64_t peer=(uint64_t(part.session)<<32)|part.role;
   if(!assemblies.contains(peer)&&assemblies.size()>=16)continue;
   auto& a=assemblies[peer];
   if(a.sequence!=part.sequence){if(a.started&&int32_t(part.sequence-a.sequence)<=0)continue;a={};a.sequence=part.sequence;a.total=part.total;a.count=part.count;a.version=part.version;a.started=now;a.bytes.resize(part.total);a.received.resize(part.count);}
   if(a.total!=part.total||a.count!=part.count||a.version!=part.version)continue;
   std::memcpy(a.bytes.data()+offset,part.payload,want);a.received[part.index]=1;
   if(std::all_of(a.received.begin(),a.received.end(),[](uint8_t v){return v!=0;})){
    Frame frame;if(DecodeVersioned(a.version,a.bytes,frame)){
     std::lock_guard lock(mutex);
     auto& slot=remotes[peer];
     slot.prev_frame=slot.frame;
     slot.prev_seen=slot.seen;
     slot.interval=(slot.prev_seen&&now>slot.prev_seen)?std::clamp<uint64_t>(now-slot.prev_seen,33000u,200000u):kPoseIntervalUs;
     slot.frame=std::make_shared<const Frame>(std::move(frame));
     slot.seen=now;
     slot.sequence=part.sequence;
     if(completed_frames++<4)REXLOG_INFO("fullmap: received animated frame v{} peer={} parts={}",a.version,part.role,slot.frame->parts.size());
    }
   }
  }
  for(auto i=assemblies.begin();i!=assemblies.end();)if(now-i->second.started>3000000)i=assemblies.erase(i);else++i;
  {std::lock_guard lock(mutex);for(auto i=remotes.begin();i!=remotes.end();)if(now-i->second.seen>3000000)i=remotes.erase(i);else++i;}
 }
 connected=false;close(socket_fd);
}
#endif
uint64_t AssetKey(const native_scene::DrawItem& item){
 if(item.mesh==penguin_mod::kMeshKey)return 0x5345495955525635ull;
 // Only matching mesh data may reuse resident GPU assets. A different outfit
 // remains absent until its appearance is installed, never replaced by ours.
 return item.network_asset_hash;
}
}
void Start(){
 const char* host=std::getenv("SKATE3_FULLMAP_HOST");const char* port=std::getenv("SKATE3_FULLMAP_PORT");
 if(!host||!*host||!port||running.exchange(true))return;
 unsigned long value=std::strtoul(port,nullptr,10);if(!value||value>65535){running=false;return;}
#if !defined(_WIN32)
 worker=std::thread(Run,std::string(host),uint16_t(value));
#else
 running=false;
#endif
}
void Stop(){connected=false;running=false;if(worker.joinable())worker.join();std::lock_guard lock(mutex);local={};remotes.clear();outgoing_events.clear();incoming_events.clear();spawn_pending=false;spawn_posted=false;spawn_ready=false;spawn_requested_at=0;spawn_posted_at=0;spawn_attempts=0;last_skater_tick_at=0;ever_entered_gameplay=false;++session_gen;phase=Phase::Loading;failure.clear();}
bool SendEvent(std::string event,std::string arguments){
 if(!running||!connected||arguments.size()>1024)return false;
 if(event!="social:sync"&&event!="social:name"&&event!="social:chat"&&event!="social:block"&&event!="social:report")return false;
 std::lock_guard lock(mutex);if(outgoing_events.size()>=64)return false;
 outgoing_events.emplace_back(std::move(event),std::move(arguments));return true;
}
bool Active(){return running.load();}
void RetrySpawnAfterTravel(){
 if(!running||!connected||spawn_ready)return;
 spawn_requested_at=Now();spawn_posted=false;spawn_posted_at=0;spawn_attempts=0;
 SetPhase(Phase::Spawning);spawn_pending=true;
}
void RecordLandedScore(float points){
 if(!running||!spawn_ready)return;
 REXLOG_INFO("fullmap: player-0 banked score={}",points);
}
void OnSkaterTick(PPCContext& caller, uint8_t* base) {
 if(!running)return;
 const uint64_t now=Now();
 last_skater_tick_at.store(now,std::memory_order_relaxed);
 if(!spawn_pending||!InActiveGameplay(now))return;
 // Verified against TU3 sub_827070C0: cMsgTeleport (0x60 bytes), matrix
 // at +16, flags at +80, global 0x830CFD94, queue 3. Post through the
 // engine's synchronized message queue; never write a presentation pose.
 uint32_t raw=0;
 if(!native_scene::GuestTryCopy(&raw,base+0x830CFD94u,4))return;
 uint32_t manager=__builtin_bswap32(raw);
 if(manager<0x10000u||manager>0x7fffff00u||(manager&15))return;
 std::array<uint8_t,96> readable{};
 if(!native_scene::GuestTryCopy(readable.data(),base+manager,readable.size()))return;
 if(caller.r1.u32<0x10400u||caller.r1.u32>0x7fffff00u)return;
 if(!spawn_pending.exchange(false))return;
 std::array<float,3> destination;
 {std::lock_guard lock(mutex);destination=spawn_position;}
 PPCContext ctx=caller;
 const uint32_t saved_sp=ctx.r1.u32;
 ctx.r1.u32=(saved_sp-384u)&~15u;
 REX_STORE_U32(ctx.r1.u32,saved_sp);
 const uint32_t record=ctx.r1.u32+256u,sender=ctx.r1.u32+240u;
 for(uint32_t offset=0;offset<96;offset+=4)REX_STORE_U32(record+offset,0);
 REX_STORE_U32(record,0x8FCDC5E2u);REX_STORE_U32(record+8,96);
 for(uint32_t i=0;i<16;++i){
  float value=(i%5==0)?1.f:0.f;
  if(i>=12&&i<=14)value=destination[i-12];
  REX_STORE_U32(record+16+i*4,std::bit_cast<uint32_t>(value));
 }
 REX_STORE_U8(record+80,1);REX_STORE_U8(record+81,0);
 REX_STORE_U32(sender,REX_LOAD_U32(manager+68));
 ctx.r3.u64=manager+80;__imp__RtlEnterCriticalSection(ctx,base);
 ctx.r3.u64=record;ctx.r4.u64=sender;ctx.r5.u64=3;
 sub_82B938D8(ctx,base);
 ctx.r3.u64=manager+80;__imp__RtlLeaveCriticalSection(ctx,base);
 spawn_posted=true;
 spawn_posted_at=Now();++spawn_attempts;
 REXLOG_INFO("fullmap: posted shared spawn ({},{},{})",destination[0],destination[1],destination[2]);
}
std::string StatusText() {
 std::lock_guard lock(mutex);
 switch(phase){
  case Phase::Loading:return "Online: waiting for game";
  case Phase::Connecting:return "Online: connecting";
  case Phase::Spawning:return "Online: arriving at the session";
  case Phase::Ready:return "Online: "+std::to_string(remotes.size()+1)+" skaters";
  case Phase::Reconnecting:return "Online: reconnecting…";
  case Phase::Failed:return "Online: "+failure;
 }
 return "Online";
}
void OnFrame(native_scene::FrameScene& scene){
 if(!running)return;
 const uint64_t capture_now=Now();
 if(!InActiveGameplay(capture_now)){std::unique_lock lock(mutex,std::try_to_lock);if(lock.owns_lock())local.reset();return;}
 const native_scene::DrawItem* anchor=nullptr;
 for(auto& item:scene.items)if(item.mesh==penguin_mod::kMeshKey&&!item.bones.empty()){anchor=&item;break;}
 if(!anchor) for(auto& item:scene.items) {
  if(item.char_family==2&&item.skinned&&!item.bones.empty()&&(!anchor||item.bones.size()>anchor->bones.size()))anchor=&item;
 }
 if(!anchor)return;
 Frame frame;frame.position[0]=anchor->bones[3];frame.position[1]=anchor->bones[7];frame.position[2]=anchor->bones[11];
 const auto position=std::array{frame.position[0],frame.position[1],frame.position[2]};
 if(spawn_posted&&!spawn_ready){
  std::lock_guard lock(mutex);float distance=0;
  for(int i=0;i<3;++i){float d=position[i]-spawn_position[i];distance+=d*d;}
  if(distance<2.25f){spawn_ready=true;phase=Phase::Ready;REXLOG_INFO("fullmap: shared spawn confirmed from gameplay");}
 }
 // Loading can briefly expose a skater before the gameplay controller accepts
 // its teleport message. Retry a bounded number of times, then fail visibly.
 if(spawn_posted&&!spawn_ready&&spawn_attempts<3&&Now()-spawn_posted_at.load()>5000000)spawn_pending=true;
 if(spawn_requested_at&&!spawn_ready&&Now()-spawn_requested_at.load()>25000000){
  spawn_pending=false;SetPhase(Phase::Failed,"Could not enter the session spawn");
 }
 // A busy network worker may drop this capture, never stall local skating.
 static uint64_t last_capture=0, seen_gen=0;
 static std::map<uint64_t,Remote> displayed;
 const uint64_t current_gen=session_gen.load(std::memory_order_relaxed);
 if(seen_gen!=current_gen){displayed.clear();last_capture=0;seen_gen=current_gen;}
 const bool capture=capture_now-last_capture>=kPoseIntervalUs;
 std::map<uint64_t,size_t> models;
 for(size_t index=0;index<scene.items.size();++index){
  auto& item=scene.items[index];
  bool board_part=item.char_family==1&&item.bbox_max[1]<0.45f&&item.bbox_min[1]>-0.2f;
  if(item.mesh!=penguin_mod::kMeshKey&&!((item.char_family==2||board_part)&&item.skinned))continue;
  if(item.bones.size()>kMaxBones*12||item.bones.empty())continue;
  float distance=0;for(int axis=0;axis<3;++axis){float d=item.bones[axis*4+3]-frame.position[axis];distance+=d*d;}
  if(distance>25)continue;
  uint64_t key=AssetKey(item);if(!key||models.contains(key)||models.size()>=kMaxParts)continue;
  if(capture){Part p;p.asset=key;std::copy_n(item.world,16,p.world);p.bones=item.bones;frame.parts.push_back(std::move(p));}
  models.emplace(key,index);
 }
 std::map<uint64_t,Remote> peers;
 bool have_peers=false;
 {std::unique_lock lock(mutex,std::try_to_lock);
  if(lock.owns_lock()){
   if(capture){local=std::make_shared<const Frame>(std::move(frame));last_capture=capture_now-(capture_now-last_capture)%kPoseIntervalUs;}
   peers=remotes;have_peers=true;
  }
 }
 // Reuse the last immutable peer snapshots if the worker owns the handoff.
 // Expiry is checked here too, so contention cannot retain stale players.
 if(have_peers)displayed=std::move(peers);
 for(auto i=displayed.begin();i!=displayed.end();)if(capture_now-i->second.seen>3000000)i=displayed.erase(i);else++i;
 size_t appended=0;
 for(auto& [peer,remote]:displayed){
  if(!remote.frame)continue;
  bool can_interp=false;
  float alpha=1.f;
  if(remote.prev_frame&&remote.interval>0){
   float dx=remote.frame->position[0]-remote.prev_frame->position[0];
   float dy=remote.frame->position[1]-remote.prev_frame->position[1];
   float dz=remote.frame->position[2]-remote.prev_frame->position[2];
   if(dx*dx+dy*dy+dz*dz<25.f){
    alpha=std::clamp(float(capture_now-remote.seen)/float(remote.interval),0.f,1.f);
    can_interp=alpha<0.999f;
   }
  }
  for(auto& part:remote.frame->parts){
   auto model=models.find(part.asset);if(model==models.end()||scene.items[model->second].bones.size()!=part.bones.size())continue;
   auto item=scene.items[model->second];
   const Part* prev_part=nullptr;
   if(can_interp){
    for(const auto& candidate:remote.prev_frame->parts){
     if(candidate.asset==part.asset&&candidate.bones.size()==part.bones.size()){prev_part=&candidate;break;}
    }
   }
   if(prev_part){
    InterpolatePart(*prev_part,part,alpha,item.world,item.bones);
   }else{
    item.bones=part.bones;std::copy_n(part.world,16,item.world);
   }
   item.ctx=0;item.selected=false;item.retained=false;item.lw_entity=0;item.lw_alpha=-1;
   scene.items.push_back(std::move(item));++appended;
  }
 }
 static uint64_t last_log=0;uint64_t now=Now();if(now-last_log>5000000){REXLOG_INFO("fullmap: local_parts={} peers={} rendered_parts={} position=({},{},{})",models.size(),displayed.size(),appended,position[0],position[1],position[2]);last_log=now;}
}
}
#if defined(__ANDROID__)
extern "C" JNIEXPORT jstring JNICALL
Java_chat_buku_skate3_Skate3Activity_nativeOnlineStatus(JNIEnv* env,jclass){
 return env->NewStringUTF(skate3::fullmap::StatusText().c_str());
}
extern "C" JNIEXPORT jboolean JNICALL
Java_chat_buku_skate3_Skate3Activity_nativeOnlineSend(JNIEnv* env,jclass,jstring name,jstring args){
 if(!name||!args)return false;
 const char* n=env->GetStringUTFChars(name,nullptr);if(!n)return false;
 const char* a=env->GetStringUTFChars(args,nullptr);if(!a){env->ReleaseStringUTFChars(name,n);return false;}
 bool sent=skate3::fullmap::SendEvent(n,a);env->ReleaseStringUTFChars(name,n);env->ReleaseStringUTFChars(args,a);return sent;
}
extern "C" JNIEXPORT jobjectArray JNICALL
Java_chat_buku_skate3_Skate3Activity_nativeOnlinePoll(JNIEnv* env,jclass){
 std::deque<std::pair<std::string,std::string>> events;
 {std::lock_guard lock(skate3::fullmap::mutex);events.swap(skate3::fullmap::incoming_events);}
 jclass string_class=env->FindClass("java/lang/String");
 jobjectArray result=env->NewObjectArray(events.size()*2,string_class,nullptr);
 if(!result)return nullptr;
 size_t i=0;for(auto& [event,args]:events){
  jstring name=env->NewStringUTF(event.c_str()),value=env->NewStringUTF(args.c_str());
  env->SetObjectArrayElement(result,i++,name);env->SetObjectArrayElement(result,i++,value);
  env->DeleteLocalRef(name);env->DeleteLocalRef(value);
 }return result;
}
#endif
