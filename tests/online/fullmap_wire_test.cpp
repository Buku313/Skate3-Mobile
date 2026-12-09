#include "../../src/online/fullmap_wire.h"
#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>
int main(){
 using namespace skate3::fullmap;
 Frame original;original.position[0]=100;original.position[1]=-4;original.position[2]=50;original.parts.resize(2);
 for(size_t i=0;i<2;i++){
  auto& p=original.parts[i];p.asset=100+i;p.world[15]=1;p.bones.resize(60);
  for(size_t b=0;b<5;b++){
   p.bones[b*12+0]=1.f;p.bones[b*12+5]=1.f;p.bones[b*12+10]=1.f;
   p.bones[b*12+3]=original.position[0]-0.875f+0.1f*b;
   p.bones[b*12+7]=original.position[1]-0.5f+0.2f*b;
   p.bones[b*12+11]=original.position[2]+0.25f*b;
  }
 }
 // v1 raw round-trip and negative tests
 std::vector<uint8_t> bytes;assert(Encode(original,bytes));Frame decoded;assert(Decode(bytes,decoded));
 assert(decoded.parts.size()==2&&decoded.parts[1].asset==101&&decoded.parts[0].bones[3]==original.parts[0].bones[3]);
 for(size_t i=0;i<bytes.size();++i)assert(!Decode(std::span(bytes).first(i),decoded));
 auto bad=bytes;bad.push_back(0);assert(!Decode(bad,decoded));bad=bytes;bad[12]=255;assert(!Decode(bad,decoded));

 // v2 compact round-trip, precision, size reduction, and negative tests
 std::vector<uint8_t> compact;uint16_t version=0;
 assert(EncodeBest(original,compact,version)&&version==kFrameVersionCompact);
 assert(compact.size()*10<bytes.size()*7); // >30% smaller even on small 5-bone frames
 Frame compact_decoded;assert(DecodeVersioned(version,compact,compact_decoded));
 assert(compact_decoded.parts.size()==2&&compact_decoded.parts[1].asset==101);
 for(size_t i=0;i<2;i++)for(size_t j=0;j<original.parts[i].bones.size();j++){
  assert(std::fabs(compact_decoded.parts[i].bones[j]-original.parts[i].bones[j])<0.001f);
 }
 for(size_t i=0;i<compact.size();++i)assert(!DecodeCompact(std::span(compact).first(i),compact_decoded));
 auto bad_c=compact;bad_c.push_back(0);assert(!DecodeCompact(bad_c,compact_decoded));
 assert(!DecodeVersioned(99,compact,compact_decoded));

 // FramesNearlyEqual
 assert(FramesNearlyEqual(original,compact_decoded));
 Frame moved=original;moved.position[0]+=0.1f;assert(!FramesNearlyEqual(original,moved));

 // InterpolatePart
 float out_world[16]{};std::vector<float> out_bones;
 Part p0=original.parts[0], p1=original.parts[0];
 p1.bones[3]+=1.0f;
 InterpolatePart(p0,p1,0.5f,out_world,out_bones);
 assert(std::fabs(out_bones[3]-(p0.bones[3]+0.5f))<0.0001f);

 // Fallback to v1 when a bone translation exceeds compact +/-15.99m range
 Frame far_bone=original;far_bone.parts[0].bones[3]=original.position[0]+25.f;
 assert(!EncodeCompact(far_bone,compact));
 assert(EncodeBest(far_bone,compact,version)&&version==kFrameVersionRaw);

 // NaN and overflow rejection
 original.parts[0].bones[2]=std::numeric_limits<float>::quiet_NaN();
 assert(!Encode(original,bytes)&&!EncodeCompact(original,compact));
 original.parts[0].bones.resize(kMaxBones*12+12);
 assert(!Encode(original,bytes)&&!EncodeCompact(original,compact));
 std::puts("PASS: fullmap wire v1/v2 compact codec, fallback, delta check, and interpolation");
}
