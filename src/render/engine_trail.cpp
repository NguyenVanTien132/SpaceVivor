#include "render/engine_trail.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
std::array<TrailPuff, kTrailPuffCapacity> sPuffs;
int sSlots = 0, sNext = 0;

float Phase01(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return static_cast<float>(v & 0xffffu) / 65536.f;
}
} // namespace

void ClearEngineTrail() {
    sSlots = 0;
    sNext = 0;
}

bool TrailEmitDue(float prevTime, float now, float interval, uint32_t phaseSeed) {
    if (!(now > prevTime) || !(interval > 0.f))
        return false;
    const float phase = Phase01(phaseSeed);
    return std::floor(now / interval + phase) > std::floor(prevTime / interval + phase);
}

void AddTrailPuff(const TrailPuff& puff) {
    sPuffs[static_cast<size_t>(sNext)] = puff;
    sNext = (sNext + 1) % kTrailPuffCapacity;
    sSlots = std::min(sSlots + 1, kTrailPuffCapacity);
}

const TrailPuff* TrailPuffBegin() {
    return sPuffs.data();
}

int TrailPuffSlots() {
    return sSlots;
}

int CountLiveTrailPuffs(float now) {
    return static_cast<int>(std::count_if(sPuffs.begin(), sPuffs.begin() + sSlots, [now](const TrailPuff& puff) {
        return now >= puff.born && now - puff.born < puff.life;
    }));
}
