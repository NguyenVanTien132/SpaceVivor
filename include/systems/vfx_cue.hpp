#pragma once

#include <cstdint>

enum class VfxCueLook : uint8_t {
    ShatterSteel, // enemy shatter
    ShatterRust,
    ShatterToxic,
    ShatterViolet,
    BossBlast,
    AbsorbTeal, // pickup absorb ring
    AbsorbHeal,
    AbsorbGold,
    WeaponVanish,
};

struct VfxCue {
    VfxCueLook look = VfxCueLook::ShatterSteel;
    bool fresh = false; // spawned this step: the first tick skips it and the counters leave it out
    float x = 0.f, y = 0.f;
    float remaining = 0.f; // seconds left
    float duration = 0.f;
    float size = 0.f;     // BossBlast: spread of the blasts; WeaponVanish: icon diameter
    int weaponDefId = -1; // WeaponVanish only
};

constexpr int kVfxCueCapacity = 1024;

bool SpawnShatterCue(float x, float y, VfxCueLook tone);
bool SpawnBossBlastCue(float x, float y, float hullSize);
bool SpawnAbsorbCue(float x, float y, VfxCueLook tone);
bool SpawnWeaponVanishCue(float x, float y, int weaponDefId, float diameter);

void TickVfxCues(float dt);
void ClearVfxCues();
int CountDeathCues();
int CountAbsorbCues();
const VfxCue* VfxCueBegin();
int VfxCueSize();
