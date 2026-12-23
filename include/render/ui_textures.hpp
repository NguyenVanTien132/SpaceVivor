#pragma once

#include <raylib.h>

// Required UI icons are preloaded outside the world SpriteType set. Startup
// reports a missing required icon. Invalid/uninitialized getters return {};
// no caller should invent replacement art.

int GetUITextureLoadStepCount();
bool LoadUITextureStep(int stepIndex);
void UnloadUITextures();

// Weapon icon by weapon def id (0-7 normal, 20-27 ultimate). Returns {} if the
// id is out of range or the file is missing.
Texture2D GetWeaponIcon(int weaponDefId);

// Upgrade icon by UpgradeID index (0..kUpgradeCount-1). Returns {} if missing.
Texture2D GetUpgradeIcon(int upgradeId);

// Source rectangle of one frame of an icon sheet: a single row of square frames (frames = width / height). A negative
// time gives frame 0 (a still icon, e.g. in the HUD); otherwise the frame plays at 8 fps. A plain square icon returns itself.
Rectangle UiIconFrame(Texture2D icon, double timeSeconds);

// Tech-tree branch icon by TechBranch index (0..COUNT-1). Returns {} if the
// index is out of range or the art file is absent — the tech tree row then
// simply renders without an icon.
Texture2D GetBranchIcon(int branchIndex);
