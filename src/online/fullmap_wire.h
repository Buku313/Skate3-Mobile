#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>
namespace skate3::fullmap {
constexpr uint32_t kFrameMagic=0x52463353; // S3FR, separate from SK8's pose codec.
constexpr uint16_t kFrameVersionRaw=1, kFrameVersionCompact=2;
constexpr size_t kChunkBytes=1080, kMaxFrameBytes=65536, kMaxParts=24, kMaxBones=131;
constexpr float kCompactRotScale=4096.0f, kCompactPosScale=2048.0f;
#pragma pack(push,1)
struct Fragment {
  uint32_t magic=kFrameMagic;
  uint16_t version=kFrameVersionRaw, bytes=0;
  uint32_t role=0, session=0, sequence=0, total=0;
  uint16_t index=0, count=0;
  uint8_t payload[kChunkBytes]{};
};
#pragma pack(pop)
struct Part { uint64_t asset=0; float world[16]{}; std::vector<float> bones; };
struct Frame { float position[3]{}; std::vector<Part> parts; };
// All supported Android devices and the server use little endian. Explicit
// scalar encoding keeps this format independent of host struct padding.
inline void U16(std::vector<uint8_t>& o,uint16_t v){o.push_back(uint8_t(v));o.push_back(uint8_t(v>>8));}
inline void U32(std::vector<uint8_t>& o,uint32_t v){for(int i=0;i<4;i++)o.push_back(uint8_t(v>>(8*i)));}
inline void F32(std::vector<uint8_t>& o,float v){uint32_t u;std::memcpy(&u,&v,4);U32(o,u);}
inline bool Encode(const Frame& f,std::vector<uint8_t>& out){
 out.clear(); if(f.parts.empty()||f.parts.size()>kMaxParts)return false;
 for(float v:f.position){if(!std::isfinite(v))return false;F32(out,v);} U32(out,f.parts.size());
 for(auto& p:f.parts){
  if(!p.asset||p.bones.size()%12||p.bones.size()>kMaxBones*12)return false;
  U32(out,uint32_t(p.asset));U32(out,uint32_t(p.asset>>32));U32(out,p.bones.size());
  for(float v:p.world){if(!std::isfinite(v))return false;F32(out,v);}
  for(float v:p.bones){if(!std::isfinite(v))return false;F32(out,v);}
 }
 return out.size()<=kMaxFrameBytes;
}
inline bool Decode(std::span<const uint8_t> in,Frame& output){
 if(in.size()>kMaxFrameBytes||in.size()<16)return false;
 size_t offset=0;bool ok=true;
 auto u32=[&](){uint32_t v=0;if(offset+4>in.size()){ok=false;return v;}for(int i=0;i<4;i++)v|=uint32_t(in[offset++])<<(8*i);return v;};
 auto f32=[&](){uint32_t u=u32();float v;std::memcpy(&v,&u,4);if(!std::isfinite(v))ok=false;return v;};
 Frame f;for(float& v:f.position)v=f32();uint32_t count=u32();if(!count||count>kMaxParts)return false;
 for(uint32_t i=0;i<count;++i){Part p;p.asset=u32();p.asset|=uint64_t(u32())<<32;uint32_t n=u32();
  if(!p.asset||n%12||n>kMaxBones*12||offset+64+size_t(n)*4>in.size())return false;
  for(float& v:p.world)v=f32();p.bones.resize(n);for(float& v:p.bones)v=f32();f.parts.push_back(std::move(p));}
 if(!ok||offset!=in.size())return false;output=std::move(f);return true;
}
// Compact v2 codec: quantizes 3x4 bone matrices to int16 (50% smaller payload).
// Rotation/scale elements use +/-7.99 range (1/4096 precision); bone translations
// are relative to frame.position in +/-15.99m range (0.5mm precision).
inline bool EncodeCompact(const Frame& f,std::vector<uint8_t>& out){
 out.clear(); if(f.parts.empty()||f.parts.size()>kMaxParts)return false;
 for(float v:f.position){if(!std::isfinite(v))return false;F32(out,v);} U32(out,f.parts.size());
 for(auto& p:f.parts){
  if(!p.asset||p.bones.size()%12||p.bones.size()>kMaxBones*12)return false;
  U32(out,uint32_t(p.asset));U32(out,uint32_t(p.asset>>32));U32(out,p.bones.size());
  for(float v:p.world){if(!std::isfinite(v))return false;F32(out,v);}
  for(size_t i=0;i<p.bones.size();++i){
   float v=p.bones[i]; if(!std::isfinite(v))return false;
   size_t elem=i%12, col=elem&3, row=elem>>2;
   float scaled=0.f;
   if(col==3){
    float rel=v-f.position[row];
    if(std::fabs(rel)>15.99f)return false;
    scaled=rel*kCompactPosScale;
   }else{
    if(std::fabs(v)>7.99f)return false;
    scaled=v*kCompactRotScale;
   }
   int32_t q=int32_t(std::lround(scaled));
   if(q<-32767||q>32767)return false;
   U16(out,uint16_t(int16_t(q)));
  }
 }
 return out.size()<=kMaxFrameBytes;
}
inline bool DecodeCompact(std::span<const uint8_t> in,Frame& output){
 if(in.size()>kMaxFrameBytes||in.size()<16)return false;
 size_t offset=0;bool ok=true;
 auto u16=[&](){uint16_t v=0;if(offset+2>in.size()){ok=false;return v;}v=uint16_t(in[offset])|(uint16_t(in[offset+1])<<8);offset+=2;return v;};
 auto u32=[&](){uint32_t v=0;if(offset+4>in.size()){ok=false;return v;}for(int i=0;i<4;i++)v|=uint32_t(in[offset++])<<(8*i);return v;};
 auto f32=[&](){uint32_t u=u32();float v;std::memcpy(&v,&u,4);if(!std::isfinite(v))ok=false;return v;};
 Frame f;for(float& v:f.position)v=f32();uint32_t count=u32();if(!count||count>kMaxParts)return false;
 for(uint32_t i=0;i<count;++i){Part p;p.asset=u32();p.asset|=uint64_t(u32())<<32;uint32_t n=u32();
  if(!p.asset||n%12||n>kMaxBones*12||offset+64+size_t(n)*2>in.size())return false;
  for(float& v:p.world)v=f32();p.bones.resize(n);
  for(size_t j=0;j<n;++j){
   int16_t q=int16_t(u16());
   size_t elem=j%12, col=elem&3, row=elem>>2;
   p.bones[j]=(col==3)?(f.position[row]+float(q)/kCompactPosScale):(float(q)/kCompactRotScale);
  }
  f.parts.push_back(std::move(p));
 }
 if(!ok||offset!=in.size())return false;output=std::move(f);return true;
}
inline bool EncodeBest(const Frame& f,std::vector<uint8_t>& out,uint16_t& version){
 if(EncodeCompact(f,out)){version=kFrameVersionCompact;return true;}
 if(Encode(f,out)){version=kFrameVersionRaw;return true;}
 return false;
}
inline bool DecodeVersioned(uint16_t version,std::span<const uint8_t> in,Frame& output){
 if(version==kFrameVersionCompact)return DecodeCompact(in,output);
 if(version==kFrameVersionRaw)return Decode(in,output);
 return false;
}
inline bool FramesNearlyEqual(const Frame& a,const Frame& b,float eps=0.004f){
 for(int i=0;i<3;++i)if(std::fabs(a.position[i]-b.position[i])>eps)return false;
 if(a.parts.size()!=b.parts.size())return false;
 for(size_t i=0;i<a.parts.size();++i){
  const auto& pa=a.parts[i];const auto& pb=b.parts[i];
  if(pa.asset!=pb.asset||pa.bones.size()!=pb.bones.size())return false;
  for(size_t j=0;j<pa.bones.size();++j)if(std::fabs(pa.bones[j]-pb.bones[j])>eps)return false;
 }
 return true;
}
inline void InterpolatePart(const Part& from,const Part& to,float alpha,float out_world[16],std::vector<float>& out_bones){
 float t=std::clamp(alpha,0.f,1.f);
 if(from.asset!=to.asset||from.bones.size()!=to.bones.size()||t>=0.999f){
  std::copy_n(to.world,16,out_world);out_bones=to.bones;return;
 }
 for(int i=0;i<16;++i)out_world[i]=from.world[i]+(to.world[i]-from.world[i])*t;
 out_bones.resize(to.bones.size());
 for(size_t i=0;i<to.bones.size();++i)out_bones[i]=from.bones[i]+(to.bones[i]-from.bones[i])*t;
}
}
