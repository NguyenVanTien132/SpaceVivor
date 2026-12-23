#pragma once

struct HPComponent {
    float current = 100.f;
    float max = 100.f;
};

struct BulletComponent {
    float damage = 0.f;
    float lifetime = 5.f;
    float speed = 20.f;
    int weaponId = 0;
    // per-volley id so Lasso/Helix energy ropes only connect bullets
    // fired together in the SAME volley (0 = no link group).
    int linkGroup = 0;
    // Ship passives and bullet-behaviour cards only touch bullets that opt in:
    // Decoy and BlackHole bullets never do (WeaponDef::acceptsBulletMods).
    bool acceptsMods = false;
    // Blast is withheld from bullets released by an on-kill burst so a kill
    // cannot chain into more bursts and blasts.
    bool allowsBlast = false;
};
