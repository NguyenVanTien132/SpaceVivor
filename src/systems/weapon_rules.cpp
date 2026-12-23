#include "systems/weapon_rules.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#ifdef _DEBUG
#include <iostream>
#endif
#include <vector>

namespace {
// Compact in place so merge/removal preserve slot order and clear the tail.
void EraseWeaponSlot(PlayerWeapons& pw, int index) {
    for (int i = index; i < pw.count - 1; ++i)
        pw.slots[i] = pw.slots[i + 1];
    pw.slots[--pw.count] = WeaponInstance{};
}
} // namespace

bool IsWeaponUnlockedForDrop(const WeaponDef& def, const std::vector<std::string>& unlockedWeaponKeys) {
    if (def.unlockCost <= 0)
        return true;
    return std::find(unlockedWeaponKeys.begin(), unlockedWeaponKeys.end(), def.key) != unlockedWeaponKeys.end();
}

int CountWeaponCards(const PlayerWeapons& pw) {
    int total = 0;
    for (int i = 0; i < pw.count; ++i)
        total += std::max(1, pw.slots[i].stackCount);
    return total;
}

int CountFamilyWeaponCards(const PlayerWeapons& pw, const WeaponDef& def) {
    int total = 0;
    for (int i = 0; i < pw.count; ++i)
        if (pw.slots[i].defId == def.id || (def.ultimateDefId >= 0 && pw.slots[i].defId == def.ultimateDefId))
            total += std::max(1, pw.slots[i].stackCount);
    return total;
}

float WeaponDropWeightScale(const WeaponDef& def, const PlayerWeapons& owned) {
    return CountFamilyWeaponCards(owned, def) >= 6 ? .5f : 1.f;
}

bool IsWeaponUsefulForDrop(const WeaponDef& def, const PlayerWeapons& owned) {
    if (owned.count < kMaxWeaponSlots)
        return true;
    for (int i = 0; i < owned.count; ++i) {
        if (owned.slots[i].defId == def.id || (def.ultimateDefId >= 0 && owned.slots[i].defId == def.ultimateDefId))
            return true;
    }
    return false;
}

float WeaponFamilyDamageMultiplier(const PlayerWeapons& pw, int baseDefId) {
    if (baseDefId < 0 || baseDefId >= kTrackedWeaponFamilies)
        return 1.f;
    return std::pow(1.05f, static_cast<float>(pw.overflowDamageStacks[baseDefId]));
}

int WeaponFamilyBaseDefId(const WeaponDef& def, const std::vector<WeaponDef>& allWeapons) {
    if (def.id >= 0 && def.id < kTrackedWeaponFamilies)
        return def.id;
    for (const WeaponDef& candidate : allWeapons) {
        if (candidate.id >= 0 && candidate.id < kTrackedWeaponFamilies && candidate.ultimateDefId == def.id)
            return candidate.id;
    }
    return -1;
}

float WeaponBossDamagePerProjectileMult(const WeaponDef& def, float defaultAoeDamageMult) {
    float multiplier = 1.f;
    for (const EffectDef& effect : def.effects) {
        if (effect.type == BulletEffectType::Decoy)
            return 0.f;
        if (effect.type == BulletEffectType::AOE)
            multiplier += effect.p2 > 0.f ? effect.p2 : defaultAoeDamageMult;
    }
    return multiplier;
}

int SelectWeightedWeaponCandidateIndex(const std::vector<WeaponRarity>& rarities, const PlayerData& player,
                                       float unitRoll, const std::vector<float>& weightScales) {
    if (rarities.empty())
        return -1;
    auto weightOf = [&](int i) {
        const int index = static_cast<int>(rarities[i]);
        if (index < 0 || index >= 3)
            return 0.f;
        const float scale = i < static_cast<int>(weightScales.size()) ? std::max(0.f, weightScales[i]) : 1.f;
        return std::max(0.f, player.weaponRarityWeights[index]) * scale;
    };

    float totalWeight = 0.f;
    for (int i = 0; i < static_cast<int>(rarities.size()); ++i)
        totalWeight += weightOf(i);

    const float roll = std::clamp(unitRoll, 0.f, 0.99999994f);
    if (totalWeight <= 0.f)
        return std::min(static_cast<int>(roll * rarities.size()), static_cast<int>(rarities.size()) - 1);

    const float threshold = roll * totalWeight;
    float cumulative = 0.f;
    int lastWeightedIndex = 0;
    for (int i = 0; i < static_cast<int>(rarities.size()); ++i) {
        const float weight = weightOf(i);
        if (weight <= 0.f)
            continue;
        lastWeightedIndex = i;
        cumulative += weight;
        if (threshold < cumulative)
            return i;
    }
    return lastWeightedIndex;
}

bool GiveWeaponByDef(PlayerWeapons& pw, const WeaponDef& def) {
    if (def.id < 0)
        return false;

    // Full inventory changes the meaning of a pickup: no merge or replacement.
    // The picked base family receives one compounded damage stack instead.
    if (pw.count >= kMaxWeaponSlots) {
        if (def.id < kTrackedWeaponFamilies && pw.overflowDamageStacks[def.id] < UINT16_MAX)
            ++pw.overflowDamageStacks[def.id];
        return false;
    }

    int copyCount = 0;
    std::vector<int> copyIdxVec;
    for (int i = 0; i < pw.count; ++i) {
        const WeaponInstance& inst = pw.slots[i];
        if (inst.defId == def.id && !inst.isUltimate) {
            copyIdxVec.push_back(i);
            ++copyCount;
        }
    }

    if (copyCount >= 2 && def.ultimateDefId >= 0) {
        // Remove all copies high-to-low to preserve index validity
        std::sort(copyIdxVec.rbegin(), copyIdxVec.rend());
        for (int idx : copyIdxVec) {
            EraseWeaponSlot(pw, idx);
        }
        if (pw.count < kMaxWeaponSlots)
            pw.slots[pw.count++] = {def.ultimateDefId, 0.f, 3, true};
#ifdef _DEBUG
        std::cout << "[Weapons] MERGE: " << (copyCount + 1) << "x " << def.name
                  << " -> Ultimate (id=" << def.ultimateDefId << ")\n";
#endif
        return true;
    }

    if (pw.count < kMaxWeaponSlots)
        pw.slots[pw.count++] = {def.id, 0.f, 1, false};
    return false;
}

bool RemoveWeaponByBaseDef(PlayerWeapons& pw, const WeaponDef& baseDef) {
    if (baseDef.id < 0)
        return false;

    for (int i = 0; i < pw.count; ++i) {
        if (pw.slots[i].defId == baseDef.id && !pw.slots[i].isUltimate) {
            EraseWeaponSlot(pw, i);
            return true;
        }
    }

    if (baseDef.ultimateDefId < 0 || pw.count >= kMaxWeaponSlots)
        return false;

    for (int i = 0; i < pw.count; ++i) {
        if (pw.slots[i].defId == baseDef.ultimateDefId && pw.slots[i].isUltimate) {
            EraseWeaponSlot(pw, i);
            pw.slots[pw.count++] = {baseDef.id, 0.f, 1, false};
            pw.slots[pw.count++] = {baseDef.id, 0.f, 1, false};
            return true;
        }
    }

    return false;
}
