#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace skate3::penguin_mod::pose {
using Vec = std::array<float, 3>;
using Quat = std::array<float, 4>;     // x, y, z, w
using Rotation = std::array<float, 9>; // row-major
inline Vec Add(Vec a, Vec b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec Sub(Vec a, Vec b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec Mul(Vec a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline float Dot(Vec a, Vec b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline Vec Cross(Vec a, Vec b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
          a[0] * b[1] - a[1] * b[0]};
}
inline Vec Unit(Vec v, Vec fallback) {
  const float n = std::sqrt(Dot(v, v));
  return n > 1e-6f ? Mul(v, 1 / n) : fallback;
}
inline Vec Rotate(const Rotation &r, Vec v) {
  return {r[0] * v[0] + r[1] * v[1] + r[2] * v[2],
          r[3] * v[0] + r[4] * v[1] + r[5] * v[2],
          r[6] * v[0] + r[7] * v[1] + r[8] * v[2]};
}
inline Rotation Transpose(const Rotation &r) {
  return {r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8]};
}
inline Rotation Product(const Rotation &a, const Rotation &b) {
  Rotation r{};
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++)
      for (int k = 0; k < 3; k++)
        r[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
  return r;
}
inline Rotation ReadRotation(const float *m) {
  // Remove tiny accumulated shear so smoothing cannot squash a rigid flipper.
  const Vec x = Unit({m[0], m[4], m[8]}, {1, 0, 0});
  Vec y = {m[1], m[5], m[9]};
  y = Unit(Sub(y, Mul(x, Dot(x, y))), {0, 1, 0});
  const Vec z = Unit(Cross(x, y), {0, 0, 1});
  y = Cross(z, x);
  return {x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]};
}
inline Vec Transform(const float *m, Vec v) {
  return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3],
          m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7],
          m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11]};
}
inline Quat ToQuat(const Rotation &m) {
  Quat q{};
  const float trace = m[0] + m[4] + m[8];
  if (trace > 0) {
    const float s = 2 * std::sqrt(trace + 1);
    q = {(m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s, s * .25f};
  } else {
    const int i = m[0] > m[4] ? (m[0] > m[8] ? 0 : 2) : (m[4] > m[8] ? 1 : 2);
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    const float s =
        2 * std::sqrt(std::max(1e-8f,
                               1 + m[i * 3 + i] - m[j * 3 + j] - m[k * 3 + k]));
    q[i] = s * .25f;
    q[j] = (m[j * 3 + i] + m[i * 3 + j]) / s;
    q[k] = (m[k * 3 + i] + m[i * 3 + k]) / s;
    q[3] = (m[k * 3 + j] - m[j * 3 + k]) / s;
  }
  return q;
}
inline Rotation FromQuat(Quat q) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),
          2 * (x * z + y * w),     2 * (x * y + z * w),
          1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
          2 * (x * z - y * w),     2 * (y * z + x * w),
          1 - 2 * (x * x + y * y)};
}
inline Quat Blend(Quat a, Quat b, float t) {
  float dot = 0;
  for (int i = 0; i < 4; i++)
    dot += a[i] * b[i];
  if (dot < 0)
    for (float &v : b)
      v = -v;
  float norm = 0;
  for (int i = 0; i < 4; i++) {
    a[i] += (b[i] - a[i]) * t;
    norm += a[i] * a[i];
  }
  norm = std::sqrt(norm);
  for (float &v : a)
    v /= std::max(norm, 1e-6f);
  return a;
}
struct State {
  bool ready = false;
  Vec previous_origin{};
  float grab = 0;
  std::array<Vec, 2> hand_position{};
  std::array<Quat, 2> hand_rotation{};
};
struct Rig {
  std::array<uint8_t, 5> bones{}; // body, two hands, two feet
  std::array<Vec, 5> centers{};
  Vec rest_sole_midpoint{};
  float torso_gap = 0; // Bind-space distance, before final mascot scaling.
};

// Operates before the mascot's final uniform scale. Smooth in the moving
// torso frame, so forward skating and spins never leave hands trailing behind.
inline void Update(std::span<float> palette, const Rig &rig, Vec sole_midpoint,
                   float elapsed, State &state) {
  for (uint8_t bone : rig.bones)
    if (size_t(bone) * 12 + 11 >= palette.size())
      return;
  float *body = palette.data() + size_t(rig.bones[0]) * 12;
  Vec center = Transform(body, rig.centers[0]);
  const Rotation body_rotation = ReadRotation(body),
                 inverse = Transpose(body_rotation);
  std::array<Vec, 2> targets{};
  for (int i = 0; i < 2; i++)
    targets[i] = Transform(palette.data() + size_t(rig.bones[i + 1]) * 12,
                           rig.centers[i + 1]);
  const bool reset = !state.ready || elapsed > .25f ||
                     Dot(Sub(center, state.previous_origin),
                         Sub(center, state.previous_origin)) > 25.f;
  const float dt = std::clamp(elapsed, 0.f, .1f);
  // A hand descending close to the soles indicates the reach/grab phase.
  // Keep normal push/crouch motion; suppress the deep human torso tuck only
  // while the floating flipper reaches the board.
  const float upright = std::clamp((body_rotation[4] + .25f) / .75f, 0.f, 1.f);
  float reach = 0;
  for (const Vec &hand : targets) {
    const Vec offset = Sub(hand, sole_midpoint);
    const float horizontal =
        std::sqrt(offset[0] * offset[0] + offset[2] * offset[2]);
    reach =
        std::max(reach, std::clamp((.50f - offset[1]) / .30f, 0.f, 1.f) *
                            std::clamp((.85f - horizontal) / .25f, 0.f, 1.f));
  }
  const float grab_target = upright * reach;
  const float grab_alpha = 1 - std::exp(-dt / .045f);
  state.grab = reset ? grab_target
                     : state.grab + (grab_target - state.grab) * grab_alpha;
  const float standing_height = rig.centers[0][1] - rig.rest_sole_midpoint[1];
  const float lift =
      upright * state.grab *
      std::max(0.f, sole_midpoint[1] + standing_height - .08f - center[1]);
  body[7] += lift;
  center[1] += lift;
  // Spread the disconnected pieces along the character's own up axis, so
  // the extra height rotates naturally through tricks and inverted bails.
  const Vec gap = Rotate(body_rotation, {0, rig.torso_gap, 0});
  for (int axis = 0; axis < 3; axis++)
    body[axis * 4 + 3] += gap[axis];
  center = Add(center, gap);
  for (Vec &target : targets)
    target = Add(target, Mul(gap, 1 - state.grab));
  const float pos_alpha = 1 - std::exp(-dt / .035f),
              rot_alpha = 1 - std::exp(-dt / .050f);
  for (int i = 0; i < 2; i++) {
    float *hand = palette.data() + size_t(rig.bones[i + 1]) * 12;
    const Vec target = Rotate(inverse, Sub(targets[i], center));
    const Quat rotation = ToQuat(Product(inverse, ReadRotation(hand)));
    if (reset) {
      state.hand_position[i] = target;
      state.hand_rotation[i] = rotation;
    } else {
      state.hand_position[i] =
          Add(state.hand_position[i],
              Mul(Sub(target, state.hand_position[i]), pos_alpha));
      state.hand_rotation[i] =
          Blend(state.hand_rotation[i], rotation, rot_alpha);
    }
    const Vec world_center =
        Add(center, Rotate(body_rotation, state.hand_position[i]));
    const Rotation world_rotation =
        Product(body_rotation, FromQuat(state.hand_rotation[i]));
    const Vec translation =
        Sub(world_center, Rotate(world_rotation, rig.centers[i + 1]));
    for (int row = 0; row < 3; row++) {
      for (int col = 0; col < 3; col++)
        hand[row * 4 + col] = world_rotation[row * 3 + col];
      hand[row * 4 + 3] = translation[row];
    }
  }
  state.ready = true;
  state.previous_origin = center;
}
} // namespace skate3::penguin_mod::pose
