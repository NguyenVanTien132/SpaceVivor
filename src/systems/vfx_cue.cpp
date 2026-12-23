#include "systems/vfx_cue.hpp"

#include <algorithm>
#include <array>

namespace {
std::array<VfxCue, kVfxCueCapacity> sCues;
int sCueCount = 0;

bool spawn(VfxCueLook look, float x, float y, float duration, float size = 0.f, int weaponDefId = -1) {
    if (sCueCount >= kVfxCueCapacity)
        return false;
    sCues[static_cast<size_t>(sCueCount++)] = {look, true, x, y, duration, duration, size, weaponDefId};
    return true;
}

bool isDeath(VfxCueLook look) {
    return look <= VfxCueLook::BossBlast;
}
bool isAbsorb(VfxCueLook look) {
    return look >= VfxCueLook::AbsorbTeal && look <= VfxCueLook::AbsorbGold;
}

int countSettled(bool (*match)(VfxCueLook)) {
    return static_cast<int>(std::count_if(sCues.begin(), sCues.begin() + sCueCount,
                                          [match](const VfxCue& cue) { return !cue.fresh && match(cue.look); }));
}
} // namespace

bool SpawnShatterCue(float x, float y, VfxCueLook tone) {
    return spawn(tone, x, y, .6f);
}

bool SpawnBossBlastCue(float x, float y, float hullSize) {
    return spawn(VfxCueLook::BossBlast, x, y, .92f, std::clamp(hullSize * 1.65f, 18.f, 96.f));
}

bool SpawnAbsorbCue(float x, float y, VfxCueLook tone) {
    return spawn(tone, x, y, .22f);
}

bool SpawnWeaponVanishCue(float x, float y, int weaponDefId, float diameter) {
    return spawn(VfxCueLook::WeaponVanish, x, y, .3f, diameter, weaponDefId);
}

void TickVfxCues(float dt) {
    int kept = 0;
    for (int i = 0; i < sCueCount; ++i) {
        VfxCue cue = sCues[static_cast<size_t>(i)];
        if (cue.fresh) {
            cue.fresh = false;
        } else {
            cue.remaining -= dt;
            if (cue.remaining <= 0.f)
                continue;
        }
        sCues[static_cast<size_t>(kept++)] = cue;
    }
    sCueCount = kept;
}

void ClearVfxCues() {
    sCueCount = 0;
}

int CountDeathCues() {
    return countSettled(isDeath);
}

int CountAbsorbCues() {
    return countSettled(isAbsorb);
}

const VfxCue* VfxCueBegin() {
    return sCues.data();
}

int VfxCueSize() {
    return sCueCount;
}
