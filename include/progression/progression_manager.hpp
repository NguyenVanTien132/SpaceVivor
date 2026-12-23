#pragma once

#include <string>

#include "nlohmann/json.hpp"

enum class ProgressionError {
    None,
    UnknownWeapon,
    InsufficientEC,
    AlreadyUnlocked,
    InvalidBranch,
    ValidationFailed,
    SaveFailed,
};

struct WeaponUnlockResult {
    bool ok = false;
    int ecRemaining = 0;
    ProgressionError error = ProgressionError::None;
};

struct UpgradeMutationResult {
    bool ok = false;
    int newLevel = 0;
    int ecTotal = 0;
    int ecRefunded = 0;
    ProgressionError error = ProgressionError::None;
};

const char* ProgressionErrorMessage(ProgressionError error);

class LocalProgressionManager {
public:
    void load();
    const nlohmann::json& syncMeta();

    WeaponUnlockResult unlockWeapon(const std::string& weaponId);
    UpgradeMutationResult purchaseUpgrade(const std::string& branch, int levels);
    UpgradeMutationResult respec();

private:
    nlohmann::json& ensureMeta();
};

extern LocalProgressionManager gProgression;
