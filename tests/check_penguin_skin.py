"""Exercise actual OBJ/skin loaders under ASAN/UBSAN with the Rayman asset."""
import sys, subprocess
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent/'rp6'))
from common import span, b, out, CXX
src=(b/'src/skate3_penguin_mod.cpp').read_text();header=(b/'src/skate3_penguin_mod.h').read_text()
def extract(text,name):
 a,z=span(text,name); return text[a:z]
code='''#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <memory>
#include <chrono>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#define REXLOG_INFO(...) ((void)0)
#define REXLOG_WARN(...) ((void)0)
'''
code+=extract(header,'struct Asset {')+';\n'
for name in ['struct ObjIndex {','struct ObjIndexHash {']:code+=extract(src,name)+';\n'
for name in ['bool ParseObjIndex(', 'int ResolveIndex(', 'bool LoadObj(', 'bool LoadAuthoredSkin(']:code+=extract(src,name)+'\n'
code+=src[src.index('struct ObservedVertex {'):src.index('bool IsSkateboardDeck(')]
code+='Asset g_source; const Asset &GetAsset(){return g_source;}\n'
code+=extract(src,'const Asset *GetRiggedAsset()')+'\n'
code+='''int main(int argc,char**argv){
 assert(argc==3);const std::filesystem::path root=argv[1],bad=argv[2];Asset a;
 assert(LoadObj(root/"base.obj",a));assert(a.indices.size()==1156*3);
 assert(LoadAuthoredSkin(root/"base.skin",a));
 assert(a.skin_joints.size()==16&&a.skin_weights.size()==a.vertices.size()/14);
 size_t hands=0,feet=0;
 for(auto &v:a.skin_weights){float total=0;for(size_t k=0;k<8;k++){
 total+=v.weights[k];assert(v.joints[k]<16);if(v.weights[k]>.5f){
 hands+=(a.skin_joints[v.joints[k]].role==2||a.skin_joints[v.joints[k]].role==3);
 feet+=a.skin_joints[v.joints[k]].role==4;}}
 assert(std::abs(total-1.f)<1e-5f);}
 assert(hands>0&&feet>0);
 assert(a.rigid_controls.size()==a.vertices.size()/14);
 a.loaded=true;g_source=a;g_palette_epoch=1;
 g_last_new_skater_mesh=std::chrono::steady_clock::now()-std::chrono::seconds(1);
 // Three coherent outfit pieces with known, distinct joint transforms.
 for(int mesh=1;mesh<=3;mesh++){
  auto &m=g_skater_meshes[mesh];m.palette_epoch=1;m.bones.resize(12*12);
  for(int bone=0;bone<12;bone++){m.bones[bone*12]=m.bones[bone*12+5]=m.bones[bone*12+10]=1;m.bones[bone*12+3]=float(bone);}
  const float points[6][3]={{0,.9f,0},{-.3f,.01f,.1f},{.3f,.01f,.1f},{-.65f,1.2f,0},{.65f,1.2f,0},{0,1.77f,0}};
  for(int i=0;i<600;i++){int bone=i%6;ObservedVertex v{};for(int j=0;j<3;j++)v.p[j]=points[bone][j];v.p[2]+=(i%2?.1f:-.1f);v.weights=255;v.indices=bone;m.vertices.push_back(v);}
 }
 // An NPC reuses the character material and an expanded palette. Its
 // distant shoe must not enter the player rig, nor may unused slots count.
 g_skater_meshes[99]=g_skater_meshes[1];
 for(size_t bone=0;bone<12;bone++)g_skater_meshes[99].bones[bone*12+11]+=40;
 auto rig=GetRiggedAsset();assert(rig);
 assert(rig->player_meshes.size()==3);
 for(const auto &source:rig->bone_sources){assert(source.mesh!=99);assert(source.bone<6);}
 assert(rig->bone_sources.size()==18);
 std::array<int,5> part_bones;part_bones.fill(-1);
 for(size_t i=0;i<a.rigid_controls.size();i++){
  uint32_t w,j;memcpy(&w,&rig->vertices[i*14+7],4);memcpy(&j,&rig->vertices[i*14+8],4);
  assert(w==255&&j<rig->bone_sources.size());int part=a.rigid_controls[i];
  if(part_bones[part]<0)part_bones[part]=int(j);assert(part_bones[part]==int(j));
 }
 for(int part=0;part<5;part++)assert(part_bones[part]>=0);
 for(int left=0;left<5;left++)for(int right=left+1;right<5;right++)assert(part_bones[left]!=part_bones[right]);
 // Apply independent trick-like rotations and translations to the actual
 // packed output. Every triangle must retain its shape in every pose.
 for(int pose=0;pose<8;pose++)for(size_t t=0;t<a.indices.size();t+=3){
  float before[3][3],after[3][3];int part=-1;
  for(int corner=0;corner<3;corner++){
   size_t i=a.indices[t+corner];if(part<0)part=a.rigid_controls[i];assert(part==a.rigid_controls[i]);
   const float *v=&rig->vertices[i*14];uint32_t bone;memcpy(&bone,v+8,4);
   float angle=float(pose)*.7f+float(bone)*.4f,c=cos(angle),sn=sin(angle);
   for(int k=0;k<3;k++)before[corner][k]=v[k];
   after[corner][0]=c*v[0]-sn*v[1]+float(bone);
   after[corner][1]=sn*v[0]+c*v[1]+float(pose);
   after[corner][2]=v[2]-.5f*float(bone);
  }
  for(int e=0;e<3;e++){int next=(e+1)%3;float d0=0,d1=0;for(int k=0;k<3;k++){float x=before[e][k]-before[next][k],y=after[e][k]-after[next][k];d0+=x*x;d1+=y*y;}assert(std::abs(d0-d1)<1e-5f);}
 }
 {std::ofstream f(bad);f<<"SKATE3_SKIN1 1 1\\nroot 0 0 0 0\\n999 1\\n";}
 Asset malformed;assert(!LoadAuthoredSkin(bad,malformed));
 Asset legacy;assert(LoadAuthoredSkin(bad.string()+".absent",legacy));assert(legacy.skin_weights.empty());
 std::cout<<"PASS: authored 16-bone skin matches expanded OBJ; hands/feet weighted; five distinct rigid controls preserve all triangle edges through eight animated poses; invalid joints rejected; OBJ-only compatibility.\\n";
}
'''
p=out/'penguin-skin.cpp';p.write_text(code);exe=out/'penguin-skin'
subprocess.run([*CXX,'-std=c++20','-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all',str(p),'-o',str(exe)],check=True)
subprocess.run([str(exe),str(b/'mods/seiyu-rayman'),str(out/'bad.skin')],check=True)
