#include "skate3_penguin_mod.h"
#include "skate3_penguin_pose.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <string_view>
#include <unordered_map>

#include <rex/cvar.h>
#include <rex/logging.h>

#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/rexglue-sdk/thirdparty/tracy/profiler/src/stb_image.h"

#if defined(__ANDROID__) || defined(ANDROID)
constexpr const char *kDefaultPenguinDir =
    "/storage/emulated/0/skate3/mods/penguin";
#else
constexpr const char *kDefaultPenguinDir = "mods/penguin";
#endif

REXCVAR_DEFINE_BOOL(skate3_penguin_mod, false, "Skate 3",
                    "Replace the playable create-a-skater model with the "
                    "Seiyu Paradise Penguin Mod when its assets are installed")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_STRING(skate3_penguin_mod_dir, kDefaultPenguinDir, "Skate 3",
                      "Directory containing base.obj and texture_diffuse.png "
                      "for the Seiyu Paradise Penguin Mod")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(skate3_penguin_scale, 0.62, "Skate 3",
                      "Seiyu size relative to the original skater; "
                      "scaled around the live midpoint between both feet")
    .range(0.35, 1.0)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_DOUBLE(skate3_penguin_board_offset, 0.0, "Skate 3",
                      "Vertical penguin foot offset in metres; positive lifts "
                      "both feet above the board")
    .range(-0.25, 0.25)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace skate3::penguin_mod {
namespace {

struct ObjIndex {
  int v = 0;
  int vt = 0;
  int vn = 0;

  bool operator==(const ObjIndex &) const = default;
};

struct ObjIndexHash {
  size_t operator()(const ObjIndex &i) const {
    uint64_t h = uint32_t(i.v);
    h = (h * 0x9E3779B185EBCA87ull) ^ uint32_t(i.vt);
    h = (h * 0x9E3779B185EBCA87ull) ^ uint32_t(i.vn);
    return size_t(h ^ (h >> 32));
  }
};

struct ObservedVertex {
  float p[3];
  uint32_t weights;
  uint32_t indices;
};

struct ObservedMesh {
  std::vector<ObservedVertex> vertices;
  std::vector<float> bones;
  uint64_t palette_epoch = 0;
};

std::mutex g_rig_mutex;
std::unordered_map<uint32_t, ObservedMesh> g_skater_meshes;
std::chrono::steady_clock::time_point g_last_new_skater_mesh{};
std::unique_ptr<Asset> g_rigged_asset;
uint64_t g_palette_epoch = 0;
uint64_t g_next_rig_attempt_epoch = 0;

bool IsSkateboardDeck(const native_scene::DrawItem &item) {
  // The deck is submitted through the same character shaders as the CAC.
  // Its bind box is uniquely long, wide and almost planar at sole height;
  // material family alone therefore must never decide whether it is erased.
  const float sx = std::fabs(item.bbox_max[0] - item.bbox_min[0]);
  const float sy = std::fabs(item.bbox_max[1] - item.bbox_min[1]);
  const float sz = std::fabs(item.bbox_max[2] - item.bbox_min[2]);
  const float long_axis = std::max(sx, sz);
  const float short_axis = std::min(sx, sz);
  return long_axis >= 0.45f && short_axis >= 0.10f && sy <= 0.22f &&
         item.bbox_max[1] <= 0.45f;
}

bool IsOriginalFaceFragment(const native_scene::DrawItem &item) {
  // Eyes/teeth use character.default rather than the normal CAC material,
  // which is why the family-2 replacement left two eyeballs overhead. They
  // are compact skinned pieces authored in the upper half of the player's
  // bind pose. Restrict this to non-LivingWorld items so NPC anatomy is not
  // affected if the handheld pedestrian cull is disabled.
  if (item.lw_entity != 0 || !item.skinned || item.bones.empty() ||
      (item.char_family != 1 && item.char_family != 5)) {
    return false;
  }
  const float sx = std::fabs(item.bbox_max[0] - item.bbox_min[0]);
  const float sy = std::fabs(item.bbox_max[1] - item.bbox_min[1]);
  const float sz = std::fabs(item.bbox_max[2] - item.bbox_min[2]);
  return item.bbox_min[1] >= 0.65f && std::max({sx, sy, sz}) <= 0.65f;
}

bool ParseObjIndex(std::string_view token, ObjIndex &out) {
  const size_t a = token.find('/');
  const size_t b = a == std::string_view::npos ? std::string_view::npos
                                               : token.find('/', a + 1);
  try {
    out.v = std::stoi(std::string(token.substr(0, a)));
    if (a != std::string_view::npos && b != a + 1) {
      out.vt = std::stoi(std::string(
          token.substr(a + 1, b == std::string_view::npos ? b : b - a - 1)));
    }
    if (b != std::string_view::npos && b + 1 < token.size()) {
      out.vn = std::stoi(std::string(token.substr(b + 1)));
    }
  } catch (...) {
    return false;
  }
  return out.v != 0;
}

int ResolveIndex(int raw, size_t count) {
  if (raw > 0)
    return raw - 1;
  if (raw < 0)
    return int(count) + raw;
  return -1;
}

bool LoadObj(const std::filesystem::path &path, Asset &out) {
  std::ifstream file(path);
  if (!file) {
    out.error = "could not open " + path.string();
    return false;
  }

  std::vector<std::array<float, 3>> positions;
  std::vector<std::array<float, 2>> texcoords;
  std::vector<std::array<float, 3>> normals;
  std::unordered_map<ObjIndex, uint16_t, ObjIndexHash> remap;
  out.vertices.reserve(10000 * 14);
  out.indices.reserve(30000);
  std::fill(std::begin(out.bbox_min), std::end(out.bbox_min),
            std::numeric_limits<float>::max());
  std::fill(std::begin(out.bbox_max), std::end(out.bbox_max),
            std::numeric_limits<float>::lowest());

  auto emit_vertex = [&](ObjIndex key, uint16_t &result) -> bool {
    if (auto it = remap.find(key); it != remap.end()) {
      result = it->second;
      return true;
    }
    const int pi = ResolveIndex(key.v, positions.size());
    const int ti = ResolveIndex(key.vt, texcoords.size());
    const int ni = ResolveIndex(key.vn, normals.size());
    if (pi < 0 || pi >= int(positions.size()))
      return false;
    if (out.vertices.size() / 14 >= 65535) {
      out.error = "OBJ expands beyond the native renderer's 16-bit index limit";
      return false;
    }
    const auto &p = positions[size_t(pi)];
    const std::array<float, 2> uv = ti >= 0 && ti < int(texcoords.size())
                                        ? texcoords[size_t(ti)]
                                        : std::array<float, 2>{0.0f, 0.0f};
    const std::array<float, 3> n = ni >= 0 && ni < int(normals.size())
                                       ? normals[size_t(ni)]
                                       : std::array<float, 3>{0.0f, 1.0f, 0.0f};
    for (int axis = 0; axis < 3; ++axis) {
      out.bbox_min[axis] = std::min(out.bbox_min[axis], p[axis]);
      out.bbox_max[axis] = std::max(out.bbox_max[axis], p[axis]);
    }

    // UV V is flipped because stb_image returns PNG rows top-to-bottom while
    // Blender OBJ UVs use a bottom-left origin. Every vertex is rigidly
    // attached to palette bone 0 for the first playable pass; it follows the
    // complete player transform and tricks without paying for a second rig.
    const float v = 1.0f - uv[1];
    const float weight = std::bit_cast<float>(uint32_t{0x000000FFu});
    const float bone = std::bit_cast<float>(uint32_t{0});
    const float packed[14] = {p[0],   p[1], p[2], uv[0], v,    uv[0], v,
                              weight, bone, n[0], n[1],  n[2], uv[0], v};
    result = uint16_t(out.vertices.size() / 14);
    out.vertices.insert(out.vertices.end(), std::begin(packed),
                        std::end(packed));
    out.obj_positions.push_back(uint32_t(pi));
    remap.emplace(key, result);
    return true;
  };

  std::string line;
  size_t line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    std::istringstream stream(line);
    std::string tag;
    stream >> tag;
    if (tag == "v") {
      std::array<float, 3> value{};
      if (stream >> value[0] >> value[1] >> value[2])
        positions.push_back(value);
    } else if (tag == "vt") {
      std::array<float, 2> value{};
      if (stream >> value[0] >> value[1])
        texcoords.push_back(value);
    } else if (tag == "vn") {
      std::array<float, 3> value{};
      if (stream >> value[0] >> value[1] >> value[2])
        normals.push_back(value);
    } else if (tag == "f") {
      std::vector<ObjIndex> face;
      std::string token;
      while (stream >> token) {
        ObjIndex index;
        if (!ParseObjIndex(token, index)) {
          out.error =
              "bad face index at OBJ line " + std::to_string(line_number);
          return false;
        }
        face.push_back(index);
      }
      for (size_t i = 1; i + 1 < face.size(); ++i) {
        for (ObjIndex key : {face[0], face[i], face[i + 1]}) {
          uint16_t index = 0;
          if (!emit_vertex(key, index)) {
            if (out.error.empty()) {
              out.error = "invalid vertex reference at OBJ line " +
                          std::to_string(line_number);
            }
            return false;
          }
          out.indices.push_back(index);
        }
      }
    }
  }
  if (out.vertices.empty() || out.indices.empty()) {
    out.error = "OBJ contained no drawable triangles";
    return false;
  }
  return true;
}

bool LoadTexture(const std::filesystem::path &path, Asset &out) {
  int width = 0, height = 0, components = 0;
  stbi_uc *pixels =
      stbi_load(path.string().c_str(), &width, &height, &components, 4);
  if (pixels == nullptr || width <= 0 || height <= 0) {
    out.error = "could not decode " + path.string();
    if (pixels != nullptr)
      stbi_image_free(pixels);
    return false;
  }
  out.texture_width = uint32_t(width);
  out.texture_height = uint32_t(height);
  out.rgba.assign(pixels, pixels + size_t(width) * size_t(height) * 4);
  stbi_image_free(pixels);
  return true;
}

bool LoadAuthoredSkin(const std::filesystem::path &path, Asset &out) {
  if (!std::filesystem::exists(path))
    return true; // Existing OBJ-only mods retain their original auto-rig.
  std::ifstream file(path);
  std::string magic;
  uint32_t joint_count = 0, position_count = 0;
  if (!(file >> magic >> joint_count >> position_count) ||
      (magic != "SKATE3_SKIN1" && magic != "SKATE3_SKIN2") ||
      joint_count == 0 || joint_count > 256 ||
      position_count == 0 || position_count > 65535) {
    out.error = "invalid authored skin header: " + path.string();
    return false;
  }
  out.skin_joints.resize(joint_count);
  for (auto &joint : out.skin_joints) {
    std::string name;
    if (!(file >> name >> joint.role >> joint.rest[0] >> joint.rest[1] >> joint.rest[2]) ||
        joint.role > 4 || !std::isfinite(joint.rest[0]) ||
        !std::isfinite(joint.rest[1]) || !std::isfinite(joint.rest[2])) {
      out.error = "invalid authored skin joint";
      return false;
    }
  }
  std::vector<Asset::SkinWeights> positions(position_count);
  std::vector<uint8_t> controls;
  for (auto &vertex : positions) {
    if (magic == "SKATE3_SKIN2") {
      uint32_t control;
      if (!(file >> control) || control > 4) {
        out.error = "invalid rigid component control";
        return false;
      }
      controls.push_back(uint8_t(control));
    }
    float total = 0;
    for (size_t k = 0; k < 8; ++k) {
      uint32_t joint = 0;
      if (!(file >> joint >> vertex.weights[k]) || joint >= joint_count ||
          !std::isfinite(vertex.weights[k]) || vertex.weights[k] < 0) {
        out.error = "invalid authored vertex weights";
        return false;
      }
      vertex.joints[k] = uint8_t(joint);
      total += vertex.weights[k];
    }
    if (!std::isfinite(total) || total < 0.0001f) {
      out.error = "empty authored vertex weights";
      return false;
    }
    for (float &weight : vertex.weights)
      weight /= total;
  }
  for (uint32_t position : out.obj_positions) {
    if (position >= positions.size()) {
      out.error = "authored skin does not match OBJ positions";
      return false;
    }
    out.skin_weights.push_back(positions[position]);
    if (!controls.empty()) out.rigid_controls.push_back(controls[position]);
  }
  REXLOG_INFO("penguin-mod: loaded authored skin with {} joints / {} vertices",
              joint_count, out.skin_weights.size());
  return true;
}

Asset LoadAsset() {
  Asset result;
  std::string dir(REXCVAR_GET(skate3_penguin_mod_dir));
  if (const char *env = std::getenv("SKATE3_PENGUIN_MOD_DIR");
      env != nullptr && *env != '\0') {
    dir = env;
  }
  result.source_dir = dir;
  const std::filesystem::path root(dir);
  if (!LoadObj(root / "base.obj", result) ||
      !LoadTexture(root / "texture_diffuse.png", result) ||
      !LoadAuthoredSkin(root / "base.skin", result)) {
    REXLOG_WARN("penguin-mod: disabled: {}", result.error);
    return result;
  }
  result.loaded = true;
  REXLOG_INFO(
      "penguin-mod: loaded {} vertices / {} triangles / {}x{} diffuse from {}",
      result.vertices.size() / 14, result.indices.size() / 3,
      result.texture_width, result.texture_height, result.source_dir);
  return result;
}

} // namespace

const Asset &GetAsset() {
  static const Asset asset = LoadAsset();
  return asset;
}

void ObserveSkaterMesh(const native_scene::DrawItem &item,
                       const float *vertices, uint32_t vertex_count) {
  // Capture the original CAC bind data even while Original Skater is selected.
  // Decoded guest meshes are cached, so waiting until Seiyu is enabled means
  // there may be no later decode from which to build the live rig. This is a
  // bounded, one-time CPU copy and makes the menu switch genuinely hot.
  if (!item.skinned || (item.char_family != 2 && item.char_family != 4) ||
      IsSkateboardDeck(item) || vertices == nullptr || vertex_count == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_rig_mutex);
  if (g_rigged_asset != nullptr)
    return;
  ObservedMesh &slot = g_skater_meshes[item.mesh];
  if (!slot.vertices.empty())
    return;

  slot.vertices.reserve(vertex_count);
  if (!item.bones.empty())
    slot.bones = item.bones;
  for (uint32_t i = 0; i < vertex_count; ++i) {
    const float *v = vertices + size_t(i) * 14;
    ObservedVertex sample{{v[0], v[1], v[2]}, 0, 0};
    std::memcpy(&sample.weights, v + 7, sizeof(sample.weights));
    std::memcpy(&sample.indices, v + 8, sizeof(sample.indices));
    if (sample.weights != 0 && std::isfinite(sample.p[0]) &&
        std::isfinite(sample.p[1]) && std::isfinite(sample.p[2])) {
      slot.vertices.push_back(sample);
    }
  }
  if (!slot.vertices.empty()) {
    g_last_new_skater_mesh = std::chrono::steady_clock::now();
  }
}

void ObserveSkaterPalette(const native_scene::DrawItem &item) {
  if (!item.skinned || (item.char_family != 2 && item.char_family != 4) ||
      IsSkateboardDeck(item) || item.bones.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_rig_mutex);
  if (g_rigged_asset != nullptr)
    return;
  ObservedMesh &slot = g_skater_meshes[item.mesh];
  // Refresh every visible piece from the same built frame. The old hot-switch
  // path kept the first palette seen for each asynchronously decoded mesh, so
  // the matrices came from different animation poses. Nearest-matrix matching
  // then nondeterministically collapsed Seiyu's feet and flippers onto the
  // torso root.
  slot.bones = item.bones;
  slot.palette_epoch = g_palette_epoch;
}

void BeginSkaterPaletteFrame() {
  std::lock_guard<std::mutex> lock(g_rig_mutex);
  if (g_rigged_asset != nullptr)
    return;
  ++g_palette_epoch;
  if (g_palette_epoch == 0)
    ++g_palette_epoch;
}

const Asset *GetRiggedAsset() {
  const Asset &source = GetAsset();
  if (!source.loaded)
    return nullptr;

  std::lock_guard<std::mutex> lock(g_rig_mutex);
  if (g_rigged_asset != nullptr)
    return g_rigged_asset.get();
  if (g_palette_epoch < g_next_rig_attempt_epoch)
    return nullptr;

  // Let the worker decoders see the full outfit (head, torso, trousers,
  // shoes and hair) before freezing the transfer cloud. This usually lasts
  // 10-15 gameplay frames and is hidden by the normal takeover prewarm.
  size_t total_vertices = 0;
  size_t complete_meshes = 0;
  for (const auto &[mesh, observed] : g_skater_meshes) {
    if (observed.palette_epoch == g_palette_epoch &&
        !observed.vertices.empty() && !observed.bones.empty()) {
      total_vertices += observed.vertices.size();
      ++complete_meshes;
    }
  }
  const auto now = std::chrono::steady_clock::now();
  if (complete_meshes < 3 || total_vertices < 1200 ||
      g_last_new_skater_mesh.time_since_epoch().count() == 0 ||
      now - g_last_new_skater_mesh < std::chrono::milliseconds(180)) {
    return nullptr;
  }

  // Every character piece has a compact local palette. Use the piece with the
  // greatest bind-space height as canonical. That is the lower-body garment
  // spanning shoes through hips, which was the stable anchor used by Seiyu's
  // original good rig. Picking the mesh with the most vertices instead chose
  // an upper-body palette and made both feet follow unrelated joints.
  auto canonical_it = g_skater_meshes.end();
  float canonical_height = -1.0f;
  for (auto it = g_skater_meshes.begin(); it != g_skater_meshes.end(); ++it) {
    const ObservedMesh &candidate = it->second;
    if (candidate.palette_epoch != g_palette_epoch ||
        candidate.vertices.empty() || candidate.bones.empty()) {
      continue;
    }
    float min_y = std::numeric_limits<float>::max();
    float max_y = std::numeric_limits<float>::lowest();
    for (const ObservedVertex &vertex : candidate.vertices) {
      min_y = std::min(min_y, vertex.p[1]);
      max_y = std::max(max_y, vertex.p[1]);
    }
    const float height = max_y - min_y;
    if (canonical_it == g_skater_meshes.end() ||
        height > canonical_height + 0.0001f ||
        (std::fabs(height - canonical_height) <= 0.0001f &&
         (candidate.bones.size() > canonical_it->second.bones.size() ||
          (candidate.bones.size() == canonical_it->second.bones.size() &&
           it->first < canonical_it->first)))) {
      canonical_it = it;
      canonical_height = height;
    }
  }
  if (canonical_it == g_skater_meshes.end() ||
      canonical_it->second.bones.size() < 12) {
    return nullptr;
  }
  const std::vector<float> &canonical_bones = canonical_it->second.bones;
  const size_t canonical_count = canonical_bones.size() / 12;

  std::vector<ObservedVertex> cloud;
  cloud.reserve(total_vertices);
  float worst_bone_match = 0.0f;
  std::vector<Asset::BoneSource> bone_sources;
  std::vector<uint32_t> player_meshes;
  std::vector<uint32_t> mesh_order;
  for (const auto &[mesh, observed] : g_skater_meshes) mesh_order.push_back(mesh);
  std::sort(mesh_order.begin(), mesh_order.end());
  for (uint32_t mesh : mesh_order) {
    const auto &observed = g_skater_meshes.at(mesh);
    if (observed.palette_epoch != g_palette_epoch ||
        observed.vertices.empty() || observed.bones.size() < 12) continue;
    float origin_distance = 0;
    for (int axis = 0; axis < 3; ++axis) {
      const float d = observed.bones[axis * 4 + 3] - canonical_bones[axis * 4 + 3];
      origin_distance += d * d;
    }
    // Family 2 is also used by NPC shoes. Never transfer a distant person's
    // weights or hide that person when replacing the local outfit.
    if (!std::isfinite(origin_distance) || origin_distance > 4.0f) continue;
    const size_t local_count = observed.bones.size() / 12;
    std::vector<int> remap(local_count, -1);
    for (const auto &vertex : observed.vertices) {
      for (int k = 0; k < 4; ++k) {
        if (uint8_t(vertex.weights >> (8 * k)) == 0) continue;
        const uint8_t local = uint8_t(vertex.indices >> (8 * k));
        if (local >= local_count) return nullptr;
        if (remap[local] >= 0) continue;
        if (bone_sources.size() >= 256) return nullptr;
        remap[local] = int(bone_sources.size());
        bone_sources.push_back({mesh, local});
      }
    }
    player_meshes.push_back(mesh);
    for (ObservedVertex vertex : observed.vertices) {
      uint32_t indices = 0;
      for (int k = 0; k < 4; ++k) {
        if (uint8_t(vertex.weights >> (8 * k)) == 0) continue;
        const uint8_t local = uint8_t(vertex.indices >> (8 * k));
        indices |= uint32_t(remap[local]) << (8 * k);
      }
      vertex.indices = indices;
      cloud.push_back(vertex);
    }
  }
  if (player_meshes.size() < 3 || cloud.size() < 1200) return nullptr;
  float src_min[3] = {std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max()};
  float src_max[3] = {std::numeric_limits<float>::lowest(),
                      std::numeric_limits<float>::lowest(),
                      std::numeric_limits<float>::lowest()};
  for (const ObservedVertex &v : cloud) {
    for (int axis = 0; axis < 3; ++axis) {
      src_min[axis] = std::min(src_min[axis], v.p[axis]);
      src_max[axis] = std::max(src_max[axis], v.p[axis]);
    }
  }
  const float src_span[3] = {src_max[0] - src_min[0], src_max[1] - src_min[1],
                             src_max[2] - src_min[2]};
  if (src_span[1] < 0.8f || src_span[0] < 0.25f || src_span[2] < 0.1f) {
    // An outfit piece arrived but the full body has not yet been decoded.
    return nullptr;
  }

  // Bound the one-shot nearest-neighbour work on handheld CPUs while keeping
  // dense coverage of every garment. Deterministic stride sampling retains
  // the complete head-to-shoe extent better than truncating the cloud.
  constexpr size_t kCloudLimit = 2500;
  if (cloud.size() > kCloudLimit) {
    std::vector<ObservedVertex> reduced;
    reduced.reserve(kCloudLimit);
    for (size_t i = 0; i < kCloudLimit; ++i) {
      reduced.push_back(cloud[i * (cloud.size() - 1) / (kCloudLimit - 1)]);
    }
    cloud = std::move(reduced);
  }

  auto rigged = std::make_unique<Asset>(source);
  rigged->anchor_mesh = canonical_it->first;
  rigged->bone_sources = std::move(bone_sources);
  rigged->player_meshes = std::move(player_meshes);
  const float penguin_span[3] = {source.bbox_max[0] - source.bbox_min[0],
                                 source.bbox_max[1] - source.bbox_min[1],
                                 source.bbox_max[2] - source.bbox_min[2]};
  const float lateral_scale = src_span[0] / std::max(penguin_span[0], 0.001f);
  const bool authored = !source.skin_weights.empty();
  const float authored_scale = src_span[1] / std::max(penguin_span[1], 0.001f);
  const float map_scale[3] = {
      authored ? authored_scale : lateral_scale, authored_scale,
      // Preserve the mascot's authored round cross-section. The human body
      // cloud is naturally much thinner front-to-back than it is wide; using
      // that depth directly made the penguin look paper-flat once the long
      // skateboard deck was correctly excluded from calibration.
      authored ? authored_scale : lateral_scale};
  const float src_center_z = 0.5f * (src_min[2] + src_max[2]);
  const float fit_min[3] = {authored ? 0.5f * (src_min[0] + src_max[0] -
                                               penguin_span[0] * map_scale[0])
                                      : src_min[0], src_min[1],
                            src_center_z -
                                0.5f * penguin_span[2] * map_scale[2]};
  float fit_max[3] = {fit_min[0] + penguin_span[0] * map_scale[0], src_max[1],
                      src_center_z + 0.5f * penguin_span[2] * map_scale[2]};

  // Resolve a compact mascot skeleton from the original outfit. The first
  // nearest-surface version copied human weights onto every penguin vertex;
  // because this model is one connected rounded shell, the belly inherited
  // thighs/arms and folded into a badly mangled human pose. Keep the torso
  // rigid instead, and animate only explicit anatomical regions.
  std::array<float, 256> body_influence{};
  std::array<float, 256> foot_influence[2]{};
  std::array<float, 256> arm_influence[2]{};
  std::array<std::vector<const ObservedVertex *>, 2> arm_samples;
  const float src_center_x = 0.5f * (src_min[0] + src_max[0]);
  const float src_half_x = 0.5f * src_span[0];
  const auto add_influence = [](std::array<float, 256> &dst,
                                const ObservedVertex &v, float scale) {
    for (int k = 0; k < 4; ++k) {
      const uint8_t weight = uint8_t(v.weights >> (8 * k));
      const uint8_t bone = uint8_t(v.indices >> (8 * k));
      dst[bone] += float(weight) * scale;
    }
  };
  for (const ObservedVertex &v : cloud) {
    const float yn = (v.p[1] - src_min[1]) / src_span[1];
    const float xn = (v.p[0] - src_center_x) / src_half_x;
    const int side = xn < 0.0f ? 0 : 1;
    if (yn < 0.16f)
      add_influence(foot_influence[side], v, 1.0f);
    // Human arms/hands occupy the upper outer half of the bind pose. The
    // old 0.22 lower bound admitted the wide skating stance, so the mascot
    // flippers accidentally selected leg bones (they moved for tricks but
    // ignored D-pad hand gestures). Bias the outermost samples strongly so
    // the selected end-effector is the hand/wrist rather than the sleeve.
    const float lateral = std::fabs(xn);
    if (lateral > 0.62f && yn > 0.48f && yn < 0.90f) {
      const float distal = std::clamp((lateral - 0.62f) / 0.38f, 0.0f, 1.0f);
      add_influence(arm_influence[side], v, 1.0f + 8.0f * distal * distal);
    }
    if (lateral > 0.40f && yn > 0.45f && yn < 0.90f) {
      arm_samples[side].push_back(&v);
    }
    if (std::fabs(xn) < 0.32f && yn > 0.38f && yn < 0.72f) {
      add_influence(body_influence, v, 1.0f);
    }
  }
  const auto strongest_bone = [](const std::array<float, 256> &influence) {
    return uint8_t(
        std::distance(influence.begin(),
                      std::max_element(influence.begin(), influence.end())));
  };
  const uint8_t body_bone = strongest_bone(body_influence);
  const uint8_t foot_bone[2] = {strongest_bone(foot_influence[0]),
                                strongest_bone(foot_influence[1])};
  const uint8_t arm_bone[2] = {strongest_bone(arm_influence[0]),
                               strongest_bone(arm_influence[1])};

  const auto influence_total = [](const std::array<float, 256> &influence) {
    float total = 0.0f;
    for (float value : influence)
      total += value;
    return total;
  };
  const bool collapsed =
      influence_total(body_influence) <= 0.0f ||
      influence_total(foot_influence[0]) <= 0.0f ||
      influence_total(foot_influence[1]) <= 0.0f ||
      influence_total(arm_influence[0]) <= 0.0f ||
      influence_total(arm_influence[1]) <= 0.0f || foot_bone[0] == body_bone ||
      foot_bone[1] == body_bone || foot_bone[0] == foot_bone[1] ||
      arm_bone[0] == body_bone || arm_bone[1] == body_bone ||
      arm_bone[0] == arm_bone[1] ||
      arm_bone[0] == foot_bone[0] || arm_bone[0] == foot_bone[1] ||
      arm_bone[1] == foot_bone[0] || arm_bone[1] == foot_bone[1];
  if (collapsed) {
    static uint32_t rejected = 0;
    if (rejected < 8 || (rejected & 255u) == 0) {
      REXLOG_WARN(
          "penguin-mod: rejected collapsed rig body={} feet={}/{} arms={}/{} "
          "from {} coherent meshes (n={})",
          body_bone, foot_bone[0], foot_bone[1], arm_bone[0], arm_bone[1],
          complete_meshes, rejected);
    }
    ++rejected;
    g_next_rig_attempt_epoch = g_palette_epoch + 15;
    return nullptr;
  }

  // Retarget the authored skeleton by anatomical joint, not by vertex color
  // or proximity. Disconnected hands, feet and facial pieces keep the weights
  // assigned in the GLB, and never acquire artificial shoulder/leg bridges.
  std::vector<uint8_t> authored_bones(source.skin_joints.size(), body_bone);
  for (size_t j = 0; j < source.skin_joints.size(); ++j) {
    const auto &joint = source.skin_joints[j];
    const int side = joint.rest[0] < 0 ? 0 : 1;
    if (joint.role == 4) {
      authored_bones[j] = foot_bone[side];
      continue;
    }
    float target_x = 0.0f;
    float target_y = std::clamp((joint.rest[1] - source.bbox_min[1]) /
                                    penguin_span[1], 0.38f, 0.78f);
    if (joint.role == 1) target_y = 0.94f;
    if (joint.role == 2 || joint.role == 3) {
      target_x = (side == 0 ? -1.0f : 1.0f) *
                 (joint.role == 3 ? 0.98f : 0.76f);
      target_y = 0.66f;
    }
    float best = std::numeric_limits<float>::max();
    const ObservedVertex *nearest = nullptr;
    for (const auto &sample : cloud) {
      const float x = (sample.p[0] - src_center_x) / src_half_x;
      const float y = (sample.p[1] - src_min[1]) / src_span[1];
      if (joint.role >= 2 && (y < 0.48f || y > 0.90f)) continue;
      if (joint.role < 2 && std::fabs(x) > 0.32f) continue;
      const float dx = x - target_x, dy = y - target_y;
      const float distance = dx * dx + 2.0f * dy * dy;
      if (distance < best) { best = distance; nearest = &sample; }
    }
    if (nearest) {
      uint8_t strongest = 0;
      for (int k = 0; k < 4; ++k) {
        const uint8_t weight = uint8_t(nearest->weights >> (k * 8));
        if (weight > strongest) {
          strongest = weight;
          authored_bones[j] = uint8_t(nearest->indices >> (k * 8));
        }
      }
    }
  }

  rigged->control_bones = {body_bone, arm_bone[0], arm_bone[1],
                           foot_bone[0], foot_bone[1]};
  // Fit the penguin to the skater's bind box for correct joint pivots. The
  // final 0.62 mascot scale is applied to the live bone output later.
  const size_t output_vertices = rigged->vertices.size() / 14;
  for (size_t i = 0; i < output_vertices; ++i) {
    float *v = rigged->vertices.data() + i * 14;
    const float model[3] = {v[0], v[1], v[2]};
    float mapped[3];
    for (int axis = 0; axis < 3; ++axis) {
      mapped[axis] =
          fit_min[axis] + (v[axis] - source.bbox_min[axis]) * map_scale[axis];
      v[axis] = mapped[axis];
    }
    // Correct normals for the non-uniform bind-space fit.
    float nx = v[9] / map_scale[0];
    float ny = v[10] / map_scale[1];
    float nz = v[11] / map_scale[2];
    const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (nl > 0.0001f) {
      v[9] = nx / nl;
      v[10] = ny / nl;
      v[11] = nz / nl;
    }

    if (!source.rigid_controls.empty()) {
      const uint8_t bones[5] = {body_bone, arm_bone[0], arm_bone[1],
                                 foot_bone[0], foot_bone[1]};
      // Each disconnected piece gets one affine transform. No vertex can
      // pull the face, belly, or the other end of a floating hand toward a
      // different human joint during a grab, flip or bail.
      const uint32_t weight = 255u;
      const uint32_t bone = bones[source.rigid_controls[i]];
      std::memcpy(v + 7, &weight, sizeof(weight));
      std::memcpy(v + 8, &bone, sizeof(bone));
      continue;
    }
    if (authored) {
      std::array<float, 256> blended{};
      const auto &skin = source.skin_weights[i];
      for (size_t k = 0; k < 8; ++k)
        blended[authored_bones[skin.joints[k]]] += skin.weights[k];
      std::array<uint8_t, 4> out_bones{};
      std::array<float, 4> out_values{};
      for (size_t k = 0; k < 4; ++k) {
        const auto best = std::max_element(blended.begin(), blended.end());
        out_bones[k] = uint8_t(std::distance(blended.begin(), best));
        out_values[k] = *best;
        *best = 0.0f;
      }
      float total = 0;
      for (float w : out_values) total += w;
      uint32_t packed_weights = 0, packed_bones = 0, used = 0;
      for (size_t k = 0; k < 4; ++k) {
        const uint32_t q = k == 3 ? 255u - used :
            std::min(255u - used, uint32_t(std::lround(out_values[k] * 255.0f / total)));
        used += q;
        packed_weights |= q << (8 * k);
        packed_bones |= uint32_t(out_bones[k]) << (8 * k);
      }
      std::memcpy(v + 7, &packed_weights, sizeof(packed_weights));
      std::memcpy(v + 8, &packed_bones, sizeof(packed_bones));
      continue; // Keep the authored face; old color-based relief is not used.
    }

    const float px = (model[0] - source.bbox_min[0]) / penguin_span[0];
    const float py = (model[1] - source.bbox_min[1]) / penguin_span[1];
    const float pz = (model[2] - source.bbox_min[2]) / penguin_span[2];
    const int side = px < 0.5f ? 0 : 1;

    // Feet are identified by their actual yellow atlas texels plus the low,
    // forward sole pixels. This deliberately excludes the yellow beak.
    const uint32_t tx =
        std::min(uint32_t(std::clamp(v[3], 0.0f, 1.0f) * source.texture_width),
                 source.texture_width - 1);
    const uint32_t ty =
        std::min(uint32_t(std::clamp(v[4], 0.0f, 1.0f) * source.texture_height),
                 source.texture_height - 1);
    const uint8_t *texel =
        source.rgba.data() + (size_t(ty) * source.texture_width + tx) * 4;
    const bool yellow = texel[0] > 145 && texel[1] > 95 && texel[2] < 115;
    const bool white = texel[0] > 150 && texel[1] > 150 && texel[2] > 150 &&
                       std::max({texel[0], texel[1], texel[2]}) -
                               std::min({texel[0], texel[1], texel[2]}) <
                           75;
    const bool dark_sole = texel[0] < 85 && texel[1] < 85 && texel[2] < 85;
    const bool foot = py < 0.18f && pz > 0.24f &&
                      (yellow || (dark_sole && std::fabs(px - 0.5f) > 0.07f));

    // Subtle facial relief. These tight color + bind-space masks select the
    // two eye ovals and the beak, excluding the white belly/flippers and the
    // yellow feet. Displace in the model's forward (+Z) direction after the
    // round-body fit, leaving the torso proportions untouched.
    const bool eye =
        white && py > 0.66f && pz > 0.62f && std::fabs(px - 0.5f) < 0.20f;
    const bool beak = yellow && py > 0.60f && py < 0.76f && pz > 0.70f &&
                      std::fabs(px - 0.5f) < 0.20f;
    if (beak) {
      v[2] += 0.045f;
    } else if (eye) {
      v[2] += 0.025f;
    }

    uint32_t packed_weights = 255u;
    uint32_t packed_bones = body_bone;
    if (foot) {
      packed_bones = foot_bone[side];
    } else if (py > 0.20f && py < 0.68f) {
      // Only the side protrusions become flippers. A narrow smooth shoulder
      // blend prevents cracking where each flipper meets the rigid torso.
      const float lateral = std::fabs(px - 0.5f) * 2.0f;
      float arm_weight = std::clamp((lateral - 0.56f) / 0.24f, 0.0f, 1.0f);
      arm_weight = arm_weight * arm_weight * (3.0f - 2.0f * arm_weight);
      const uint8_t aw = uint8_t(std::lround(arm_weight * 255.0f));
      if (aw != 0) {
        // Transfer the nearest authored human-arm skin weights locally.
        // A single strongest arm bone made the flipper rigid and missed the
        // wrist/hand motion used by D-pad emotes. Mapping shoulder->forearm->
        // hand across the protrusion preserves the complete gesture chain
        // without ever putting limb weights onto the connected belly.
        const float sign = side == 0 ? -1.0f : 1.0f;
        const float target_xn = sign * (0.58f + 0.42f * arm_weight);
        const float target_yn =
            0.56f + 0.16f * std::clamp((py - 0.20f) / 0.48f, 0.0f, 1.0f);
        const float target_zn = pz;
        const ObservedVertex *nearest = nullptr;
        float nearest_d2 = std::numeric_limits<float>::max();
        for (const ObservedVertex *sample : arm_samples[side]) {
          const float sxn = (sample->p[0] - src_center_x) / src_half_x;
          const float syn = (sample->p[1] - src_min[1]) / src_span[1];
          const float szn = (sample->p[2] - src_min[2]) / src_span[2];
          const float dx = sxn - target_xn;
          const float dy = syn - target_yn;
          const float dz = szn - target_zn;
          const float d2 = dx * dx + 1.5f * dy * dy + 0.35f * dz * dz;
          if (d2 < nearest_d2) {
            nearest_d2 = d2;
            nearest = sample;
          }
        }
        if (nearest != nullptr) {
          std::array<float, 256> blended{};
          blended[body_bone] = float(255 - aw);
          for (int k = 0; k < 4; ++k) {
            const uint8_t human_weight = uint8_t(nearest->weights >> (8 * k));
            const uint8_t human_bone = uint8_t(nearest->indices >> (8 * k));
            blended[human_bone] += float(aw) * float(human_weight) / 255.0f;
          }
          std::array<uint8_t, 4> out_bones{};
          std::array<float, 4> out_values{};
          for (int k = 0; k < 4; ++k) {
            const auto best = std::max_element(blended.begin(), blended.end());
            out_bones[k] = uint8_t(std::distance(blended.begin(), best));
            out_values[k] = *best;
            *best = 0.0f;
          }
          const float total =
              out_values[0] + out_values[1] + out_values[2] + out_values[3];
          if (total > 0.001f) {
            uint32_t used = 0;
            packed_weights = packed_bones = 0;
            for (int k = 0; k < 4; ++k) {
              const uint32_t q =
                  k == 3 ? 255u - used
                         : std::min(255u - used,
                                    uint32_t(std::lround(out_values[k] *
                                                         255.0f / total)));
              used += q;
              packed_weights |= q << (8 * k);
              packed_bones |= uint32_t(out_bones[k]) << (8 * k);
            }
          }
        } else {
          packed_weights = uint32_t(255 - aw) | (uint32_t(aw) << 8);
          packed_bones = uint32_t(body_bone) | (uint32_t(arm_bone[side]) << 8);
        }
      }
    }
    std::memcpy(v + 7, &packed_weights, sizeof(packed_weights));
    std::memcpy(v + 8, &packed_bones, sizeof(packed_bones));
  }
  if (!authored) fit_max[2] += 0.045f;
  std::copy(std::begin(fit_min), std::end(fit_min),
            std::begin(rigged->bbox_min));
  std::copy(std::begin(fit_max), std::end(fit_max),
            std::begin(rigged->bbox_max));

  // Pick one sole sample per side at the bottom of the original skater.
  // A tiny centre bias chooses the planted inside edge rather than a stray
  // shoelace vertex, producing a stable board-height midpoint.
  const float center_x = 0.5f * (src_min[0] + src_max[0]);
  float best_score[2] = {std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max()};
  for (const ObservedVertex &v : cloud) {
    const int side = v.p[0] < center_x ? 0 : 1;
    const float score = v.p[1] + 0.02f * std::fabs(v.p[0] - center_x);
    if (score < best_score[side]) {
      best_score[side] = score;
      std::copy(std::begin(v.p), std::end(v.p),
                std::begin(rigged->sole[side].p));
      rigged->sole[side].weights = v.weights;
      rigged->sole[side].indices = v.indices;
    }
  }

  if (!rigged->rigid_controls.empty()) {
    std::array<uint32_t, 5> counts{};
    for (size_t i = 0; i < output_vertices; ++i) {
      const uint8_t part = rigged->rigid_controls[i];
      ++counts[part];
      for (int axis = 0; axis < 3; ++axis)
        rigged->control_centers[part][axis] += rigged->vertices[i * 14 + axis];
    }
    for (size_t part = 0; part < counts.size(); ++part)
      if (counts[part])
        for (float &value : rigged->control_centers[part]) value /= counts[part];
  }

  REXLOG_INFO(
      "penguin-mod: auto-rig ready from {} CAC meshes / {} source vertices; "
      "canonical={:08X}/{} bones match_err={:.5f}; bones body={} "
      "feet={}/{} arms={}/{}; bind box "
      "({:.2f},{:.2f},{:.2f})..({:.2f},{:.2f},{:.2f})",
      complete_meshes, total_vertices, rigged->anchor_mesh, canonical_count,
      worst_bone_match, body_bone, foot_bone[0], foot_bone[1], arm_bone[0],
      arm_bone[1], fit_min[0], fit_min[1], fit_min[2], fit_max[0], fit_max[1],
      fit_max[2]);
  g_rigged_asset = std::move(rigged);
  return g_rigged_asset.get();
}

void ApplyToFrame(native_scene::FrameScene &scene) {
  // Prepare the optional rig from the first coherent local-skater frame even
  // while Original Skater is displayed. If preparation waits for the menu
  // toggle, the capture map can contain several unrelated skaters and their
  // incompatible local bone palettes make the flippers stretch.
  BeginSkaterPaletteFrame();
  for (const native_scene::DrawItem &item : scene.items) {
    ObserveSkaterPalette(item);
  }
  const Asset *rigged = GetRiggedAsset();
  if (!REXCVAR_GET(skate3_penguin_mod) || rigged == nullptr)
    return;
  const Asset &asset = *rigged;

  // The CAC family is the local player's skin/face/clothes. Select the item
  // carrying the fullest palette as the pose/lighting anchor.
  const native_scene::DrawItem *anchor = nullptr;
  for (const native_scene::DrawItem &item : scene.items) {
    if (item.char_family == 2 && item.skinned && !item.bones.empty() &&
        (anchor == nullptr || item.bones.size() > anchor->bones.size())) {
      anchor = &item;
    }
    if (item.mesh == asset.anchor_mesh && item.skinned && !item.bones.empty()) {
      anchor = &item;
      break;
    }
  }
  if (anchor == nullptr)
    return;
  if (!asset.rigid_controls.empty() && anchor->mesh != asset.anchor_mesh) {
    // Bone numbers belong to the calibrated outfit piece, not every mesh
    // with a large palette. A different palette during a trick/bail would
    // attach a hand or the whole torso to an unrelated joint.
    static uint32_t missing_anchor = 0;
    if (missing_anchor++ < 4)
      REXLOG_WARN("penguin-mod: waiting for calibrated palette {:08X}", asset.anchor_mesh);
    return;
  }

  // One-shot replacement audit. Skateboard surfaces and tiny facial
  // accessories both use character materials, so family alone is not a
  // safe deletion key. Keep enough geometry/palette identity in the log to
  // classify the outfit without another guest capture.
  static bool audited_character_items = false;
  if (!audited_character_items) {
    audited_character_items = true;
    for (const native_scene::DrawItem &item : scene.items) {
      if (item.char_family == 0)
        continue;
      uint32_t drawn_indices = 0;
      for (const native_scene::DrawEntry &draw : item.draws) {
        drawn_indices += draw.index_count;
      }
      const float *pose = item.skinned && item.bones.size() >= 12
                              ? item.bones.data()
                              : item.world;
      REXLOG_INFO(
          "penguin-mod: audit mesh={:08X} ctx={:08X} fam={} skn={} bones={} "
          "ropa={} vb={} ib={}/{} box=({:.3f},{:.3f},{:.3f}).."
          "({:.3f},{:.3f},{:.3f}) pose=({:.2f},{:.2f},{:.2f}) tex={:08X}",
          item.mesh, item.ctx, item.char_family, item.skinned ? 1 : 0,
          item.bones.size() / 12, item.ropa ? 1 : 0, item.vb_bytes,
          drawn_indices, item.ib_count, item.bbox_min[0], item.bbox_min[1],
          item.bbox_min[2], item.bbox_max[0], item.bbox_max[1],
          item.bbox_max[2], pose[3], pose[7], pose[11], item.diffuse_tex);
    }
  }

  native_scene::DrawItem penguin = *anchor;
  if (!asset.bone_sources.empty()) {
    penguin.bones.resize(asset.bone_sources.size() * 12);
    for (size_t i = 0; i < asset.bone_sources.size(); ++i) {
      const auto &source = asset.bone_sources[i];
      const auto live = std::find_if(scene.items.begin(), scene.items.end(),
          [&](const native_scene::DrawItem &item) { return item.mesh == source.mesh; });
      if (live == scene.items.end() || size_t(source.bone) * 12 + 12 > live->bones.size())
        return; // Never substitute another garment's palette during a gap.
      std::copy_n(live->bones.data() + size_t(source.bone) * 12, 12,
                  penguin.bones.data() + i * 12);
    }
  }
  // The transferred mesh occupies the original skater's bind space so every
  // limb rotates around the correct authored joint. Shrink the final skinned
  // result around the live midpoint of both soles instead: feet stay flush on
  // the board while the body, arm reach and trick motion scale together.
  const auto skin_anchor = [&](const Asset::Anchor &a, float out[3]) {
    out[0] = out[1] = out[2] = 0.0f;
    float total = 0.0f;
    for (int k = 0; k < 4; ++k) {
      const float weight = float(uint8_t(a.weights >> (8 * k))) / 255.0f;
      const uint32_t bone = uint8_t(a.indices >> (8 * k));
      if (weight <= 0.0f || size_t(bone) * 12 + 11 >= penguin.bones.size()) {
        continue;
      }
      const float *rows = penguin.bones.data() + size_t(bone) * 12;
      for (int axis = 0; axis < 3; ++axis) {
        const float *row = rows + axis * 4;
        out[axis] += weight * (a.p[0] * row[0] + a.p[1] * row[1] +
                               a.p[2] * row[2] + row[3]);
      }
      total += weight;
    }
    if (total > 0.001f) {
      out[0] /= total;
      out[1] /= total;
      out[2] /= total;
      return true;
    }
    return false;
  };
  float sole_world[2][3] = {};
  const bool have_left = skin_anchor(asset.sole[0], sole_world[0]);
  const bool have_right = skin_anchor(asset.sole[1], sole_world[1]);
  float scale_origin[3] = {};
  if (have_left && have_right) {
    for (int axis = 0; axis < 3; ++axis) {
      scale_origin[axis] = 0.5f * (sole_world[0][axis] + sole_world[1][axis]);
    }
  } else {
    scale_origin[0] = penguin.bones[3];
    scale_origin[1] = penguin.bones[7];
    scale_origin[2] = penguin.bones[11];
  }
  if (!asset.rigid_controls.empty() && have_left && have_right) {
    static pose::State motion;
    static auto last_pose = std::chrono::steady_clock::time_point{};
    static uint32_t pose_anchor = 0;
    const auto now = std::chrono::steady_clock::now();
    if (pose_anchor != asset.anchor_mesh) motion.ready = false;
    const float elapsed = last_pose.time_since_epoch().count() == 0
                              ? 1.0f
                              : std::chrono::duration<float>(now - last_pose).count();
    pose::Rig controls;
    controls.bones = asset.control_bones;
    controls.centers = asset.control_centers;
    controls.torso_gap = .22f; // About 14 cm after the default mascot scale.
    for (int axis = 0; axis < 3; ++axis)
      controls.rest_sole_midpoint[axis] =
          0.5f * (asset.sole[0].p[axis] + asset.sole[1].p[axis]);
    pose::Update(penguin.bones, controls,
                 {scale_origin[0], scale_origin[1], scale_origin[2]}, elapsed, motion);
    last_pose = now;
    pose_anchor = asset.anchor_mesh;
  }
  const float mascot_scale = float(REXCVAR_GET(skate3_penguin_scale));
  const float board_offset = float(REXCVAR_GET(skate3_penguin_board_offset));
  for (size_t bone = 0; bone + 11 < penguin.bones.size(); bone += 12) {
    for (int axis = 0; axis < 3; ++axis) {
      float *row = penguin.bones.data() + bone + axis * 4;
      row[0] *= mascot_scale;
      row[1] *= mascot_scale;
      row[2] *= mascot_scale;
      row[3] =
          scale_origin[axis] + mascot_scale * (row[3] - scale_origin[axis]);
      if (axis == 1)
        row[3] += board_offset;
    }
  }
  penguin.mesh = kMeshKey;
  penguin.vb_obj = penguin.ib_obj = 0;
  penguin.vb_addr = penguin.ib_addr = 0;
  penguin.vb_bytes = uint32_t(asset.vertices.size() * sizeof(float));
  penguin.ib_count = uint32_t(asset.indices.size());
  penguin.diffuse_tex = penguin.lightmap_tex = 0;
  penguin.macro_tex = penguin.hair_alpha_tex = 0;
  penguin.decal_art = penguin.water_normal = penguin.water_normal2 = 0;
  penguin.water_env = penguin.spec_tex = penguin.detail_tex = 0;
  std::fill(std::begin(penguin.diffuse_fetch), std::end(penguin.diffuse_fetch),
            0);
  std::fill(std::begin(penguin.decal_fetch), std::end(penguin.decal_fetch), 0);
  penguin.hair = penguin.decal = penguin.decal_tileable = false;
  penguin.transparent = penguin.water = penguin.water_flowing = false;
  penguin.water_ocean = 0;
  penguin.ropa = penguin.char_alpha = penguin.cloth_quads = false;
  penguin.env_family = penguin.dynobj = 0;
  penguin.pending = penguin.retained = penguin.selected = false;
  penguin.shadow_caster = true;
  penguin.fingerprint = 0x50454E4755494E32ull; // "PENGUIN2"
  std::copy(std::begin(asset.bbox_min), std::end(asset.bbox_min),
            std::begin(penguin.bbox_min));
  std::copy(std::begin(asset.bbox_max), std::end(asset.bbox_max),
            std::begin(penguin.bbox_max));
  penguin.draws = {{4, 0, 0, uint32_t(asset.indices.size())}};

  const std::array<float, 3> player_origin = {anchor->bones[3], anchor->bones[7], anchor->bones[11]};
  scene.items.erase(
      std::remove_if(scene.items.begin(), scene.items.end(),
                     [&](const native_scene::DrawItem &item) {
                       // Family 2 is CAC skin/face/clothes; family 4 is the
                       // CAC-only hair pass. Keeping family 4 leaves the
                       // original skater's hair floating behind the penguin.
                       // The deck can use family 2 as well, so preserve its
                       // long planar mesh explicitly. Eyes/teeth instead use
                       // family 1 and are removed by their compact high bind
                       // bounds; trucks/wheels remain below that region.
                       if (std::find(asset.player_meshes.begin(), asset.player_meshes.end(),
                                     item.mesh) != asset.player_meshes.end()) return true;
                       if (!IsOriginalFaceFragment(item) || item.bones.size() < 12) return false;
                       float distance = 0;
                       for (int axis = 0; axis < 3; ++axis) {
                         const float d = item.bones[axis * 4 + 3] - player_origin[axis];
                         distance += d * d;
                       }
                       return distance < 4.0f;
                     }),
      scene.items.end());
  scene.items.push_back(std::move(penguin));

  static bool announced = false;
  if (!announced) {
    announced = true;
    REXLOG_INFO("penguin-mod: playable character replacement active");
  }
}

} // namespace skate3::penguin_mod
