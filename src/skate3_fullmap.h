#pragma once
#include <cstdint>
#include <string>
struct PPCContext;
namespace skate3::native_scene {struct FrameScene;}
namespace skate3::fullmap {
void Start();
void Stop();
void OnFrame(native_scene::FrameScene& scene);
void OnSkaterTick(PPCContext& ctx, uint8_t* base);
std::string StatusText();
bool SendEvent(std::string event, std::string arguments);
bool Active();
void RetrySpawnAfterTravel();
void RecordLandedScore(float points);
}
