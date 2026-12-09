#include "../src/skate3_penguin_pose.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace skate3::penguin_mod::pose;

std::vector<float> Palette() {
  std::vector<float> p(60);
  for (int b = 0; b < 5; b++)
    p[b * 12] = p[b * 12 + 5] = p[b * 12 + 10] = 1;
  return p;
}
Rig Controls() {
  Rig r;
  r.bones = {0, 1, 2, 3, 4};
  r.centers = {Vec{0, 1, 0}, Vec{-.7f, .8f, 0}, Vec{.7f, .8f, 0},
               Vec{-.2f, 0, 0}, Vec{.2f, 0, 0}};
  return r;
}
float GrabHeight(int fps) {
  State s;
  auto r = Controls();
  auto p = Palette();
  Update(p, r, {0, 0, 0}, 1, s);
  for (int i = 0; i < fps / 2; i++) {
    p = Palette();
    p[7] = -.6f;
    p[19] = -.7f;
    p[15] = .2f;
    Update(p, r, {0, 0, 0}, 1.f / fps, s);
  }
  return Transform(p.data(), r.centers[0])[1];
}
int main() {
  auto r = Controls();
  auto p = Palette();
  State s;
  Update(p, r, {0, 0, 0}, 1, s);
  assert(std::abs(Transform(p.data(), r.centers[0])[1] - 1) < 1e-6f);
  // A normal crouch without reaching the board is unchanged.
  p = Palette();
  p[7] = -.25f;
  Update(p, r, {0, 0, 0}, 1.f / 60, s);
  assert(std::abs(Transform(p.data(), r.centers[0])[1] - .75f) < 1e-6f);
  // During a grab, the torso stays near its normal height above the soles.
  float h30 = GrabHeight(30), h60 = GrabHeight(60), h120 = GrabHeight(120);
  assert(h60 > .91f && h60 < .93f);
  assert(std::abs(h30 - h120) < .001f);
  // World movement is immediate; smoothing is local to the moving torso.
  s = {};
  p = Palette();
  Update(p, r, {0, 0, 0}, 1, s);
  Vec old = Transform(p.data() + 12, r.centers[1]);
  p = Palette();
  for (int b = 0; b < 5; b++)
    p[b * 12 + 3] = 1;
  Update(p, r, {1, 0, 0}, 1.f / 60, s);
  Vec moved = Transform(p.data() + 12, r.centers[1]);
  assert(std::abs(moved[0] - old[0] - 1) < 1e-6f);
  // Hand pose steps are eased, but a teleport/pause cannot leave a stale hand.
  p = Palette();
  p[15] = .4f;
  Update(p, r, {0, 0, 0}, 1.f / 60, s);
  Vec eased = Transform(p.data() + 12, r.centers[1]);
  assert(eased[0] > -.7f && eased[0] < -.3f);
  p = Palette();
  p[15] = .4f;
  Update(p, r, {0, 0, 0}, 1, s);
  assert(std::abs(Transform(p.data() + 12, r.centers[1])[0] + .3f) < 1e-5f);
  // Quaternion smoothing preserves a proper rigid rotation through 180 degrees.
  s = {};
  p = Palette();
  Update(p, r, {0, 0, 0}, 1, s);
  p = Palette();
  p[12] = -1;
  p[17] = -1;
  Update(p, r, {0, 0, 0}, 1.f / 60, s);
  for (int col = 0; col < 3; col++) {
    Vec axis = {p[12 + col], p[16 + col], p[20 + col]};
    assert(std::abs(Dot(axis, axis) - 1) < 1e-5f);
  }
  Vec x = {p[12], p[16], p[20]}, y = {p[13], p[17], p[21]},
      z = {p[14], p[18], p[22]};
  assert(std::abs(Dot(x, y)) < 1e-5f && Dot(Cross(x, y), z) > .999f);
  // Inverted bail poses must not be pulled upright by the grab correction.
  s = {};
  p = Palette();
  p[0] = -1;
  p[5] = -1;
  p[19] = -.7f;
  Update(p, r, {0, 0, 0}, 1, s);
  assert(p[7] == 0);
  // Extra Rayman height moves torso and idle hands, never the feet.
  r.torso_gap = .22f;
  s = {};
  p = Palette();
  auto feet = std::vector<float>(p.begin() + 36, p.end());
  Update(p, r, {0, 0, 0}, 1, s);
  assert(std::abs(p[7] - .22f) < 1e-6f);
  assert(std::abs(p[19] - .22f) < 1e-6f);
  assert(std::equal(feet.begin(), feet.end(), p.begin() + 36));
  // A grabbing flipper still reaches its original board target.
  s = {};
  p = Palette();
  p[7] = -.6f;
  p[19] = -.7f;
  p[15] = .2f;
  Update(p, r, {0, 0, 0}, 1, s);
  assert(std::abs(Transform(p.data(), r.centers[0])[1] - 1.14f) < 1e-5f);
  assert(std::abs(Transform(p.data() + 12, r.centers[1])[1] - .1f) < 1e-5f);
  assert(std::equal(feet.begin(), feet.end(), p.begin() + 36));
  // The spacing follows an upside-down body instead of lifting it world-up.
  s = {};
  p = Palette();
  p[0] = p[5] = -1;
  Update(p, r, {0, 0, 0}, 1, s);
  assert(std::abs(p[7] + .22f) < 1e-6f);
  assert(std::equal(feet.begin(), feet.end(), p.begin() + 36));
  std::cout << "PASS: grab torso separation, normal crouch, 30/60/120 FPS "
               "consistency, local flipper easing, pause reset, rigid "
               "rotations and inverted bails.\n";
}
