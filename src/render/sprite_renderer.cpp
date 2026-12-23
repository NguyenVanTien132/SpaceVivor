#include "render/sprite_renderer.hpp"
#include <iostream>
#include <string>
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <fstream>
#include <nlohmann/json.hpp>
#include "render/camera_state.hpp"
#include "data/weapon_data.hpp"

Texture2D gSpriteTextures[kSpriteTypeCount] = {};

namespace {
// Slots borrow handles; this cache alone owns and releases each upload.
std::unordered_map<std::string, Texture2D> gSpriteTextureCache;
std::unordered_map<unsigned int, Rectangle> gSpriteContent;
std::unordered_map<unsigned int, SpriteAnim> gSpriteAnims;
// Fast O(1) runtime lookup tables populated once during LoadArt().
std::vector<Rectangle> gSpriteContentById;
std::array<Texture2D, static_cast<size_t>(PresentationArt::COUNT)> gPresentationTextures{};
std::array<uint32_t, static_cast<size_t>(PresentationArt::COUNT)> gPresentationVariantCounts{};
std::array<Texture2D, 16> gWeaponProjectileTextures{};
Texture2D gHostileProjectileTexture{};
struct SpriteVariantSlot {
    Texture2D texture{};
    ShipEngineLayout engine{};
    std::string trailColor; // "#rrggbb" from the manifest, empty when the hull has none
    uint8_t trailRow = 0;
};
// See GetTrailAtlas. The texture cache owns the atlas under this key.
constexpr const char* kTrailAtlasKey = "<trail atlas>";
constexpr uint8_t kTrailRowVanguard = 0, kTrailRowLancer = 1, kTrailRowDemolisher = 2, kTrailRowNeutral = 3;
constexpr int kTrailAtlasMaxRows = 64;
// Saturation of the Vanguard plume body; recoloured rows scale each texel's saturation by target / this.
constexpr float kTrailSourceSaturation = .8f;
Texture2D gTrailAtlas{};
int gTrailSheetHeight = 0;
std::array<std::vector<SpriteVariantSlot>, kSpriteTypeCount> gSpriteVariantSlots{};
// Shared-art families keep readiness for tint callers without uploading
// duplicate textures into each SpriteType slot.
bool gFamilyReady[kSpriteTypeCount] = {};
// Authored families are the only source for runtime sprite and presentation art.
std::unordered_map<int, std::vector<std::string>> gSpriteVariantPaths;
std::unordered_map<int, std::vector<std::string>> gPresentationVariantPaths;
std::array<std::string, 16> gWeaponProjectilePaths{};
std::string gHostileProjectilePath;
bool gAuthoredWeaponProjectileSet = false;
std::unordered_map<std::string, Texture2D> gPixelVfx;
std::unordered_map<std::string, ShipEngineLayout> gShipEngines;
bool LoadPresentationArt() {
    for (int i = 0; i < static_cast<int>(PresentationArt::COUNT); ++i) {
        const auto family = gPresentationVariantPaths.find(i);
        if (family == gPresentationVariantPaths.end() || family->second.empty()) {
            std::cerr << "[SpriteRenderer] Missing required art presentation slot: " << i << "\n";
            return false;
        }
        for (const auto& path : family->second) {
            const auto texture = gSpriteTextureCache.find(path);
            if (texture == gSpriteTextureCache.end() || !texture->second.id) {
                std::cerr << "[SpriteRenderer] Missing loaded art presentation texture: " << path << "\n";
                return false;
            }
        }
    }
    if (gShipEngines.empty()) {
        std::cerr << "[SpriteRenderer] Required art engine socket data is incomplete\n";
        return false;
    }
    return true;
}

bool LoadArt() {
    constexpr const char* kManifestPath = "assets/art/manifest.json";
    gSpriteVariantPaths.clear();
    gPresentationVariantPaths.clear();
    gWeaponProjectilePaths.fill({});
    gHostileProjectilePath.clear();
    gAuthoredWeaponProjectileSet = false;
    gPixelVfx.clear();
    gShipEngines.clear();
    gTrailAtlas = {};
    gTrailSheetHeight = 0;
    gSpriteContentById.clear();
    gSpriteAnims.clear();
    gPresentationTextures.fill({});
    gPresentationVariantCounts.fill(0u);
    gWeaponProjectileTextures.fill({});
    gHostileProjectileTexture = {};
    for (auto& slots : gSpriteVariantSlots)
        slots.clear();
    try {
        if (!FileExists(kManifestPath))
            throw std::runtime_error("required art manifest is missing: assets/art/manifest.json");
        std::ifstream input(kManifestPath);
        if (!input)
            throw std::runtime_error("cannot open required art manifest");
        nlohmann::json manifest;
        input >> manifest;
        if (!manifest.is_object() || manifest.value("family", std::string{}) != "spacevivor-art" ||
            !manifest.contains("sprites") || !manifest.at("sprites").is_array())
            throw std::runtime_error("Art manifest has an invalid family or sprite catalog");

        std::unordered_map<std::string, nlohmann::json> records;
        for (const auto& entry : manifest.at("sprites")) {
            if (!entry.is_object() || !entry.contains("id") || !entry.at("id").is_string())
                throw std::runtime_error("Art catalog contains a record without a string id");
            if (!records.emplace(entry.at("id").get<std::string>(), entry).second)
                throw std::runtime_error("duplicate prepared sprite id in catalog");
        }
        const auto requireRole = [&](const std::string& id, const std::string& expectedRole) {
            const auto found = records.find(id);
            if (found == records.end())
                throw std::runtime_error("missing prepared sprite: " + id);
            const auto& semantics = found->second.value("semantics", nlohmann::json::object());
            if (!semantics.is_object() || semantics.value("role", std::string{}) != expectedRole)
                throw std::runtime_error("prepared sprite has the wrong semantic role: " + id + " (expected " +
                                         expectedRole + ")");
        };
        const auto pathFor = [&](const std::string& id, const std::string& expectedRole) -> std::string {
            requireRole(id, expectedRole);
            const auto found = records.find(id);
            if (!found->second.contains("prepared") || !found->second.at("prepared").is_string())
                throw std::runtime_error("prepared sprite has no raster path: " + id);
            const std::string path = found->second.at("prepared").get<std::string>();
            if (path.rfind("assets/art/", 0) != 0 || !FileExists(path.c_str()))
                throw std::runtime_error("prepared sprite path is missing or outside assets/art: " + path);
            return path;
        };
        const auto loadTexture = [&](const std::string& id, const std::string& path) -> Texture2D {
            const auto cached = gSpriteTextureCache.find(path);
            if (cached != gSpriteTextureCache.end())
                return cached->second;
            Image image = LoadImage(path.c_str());
            if (!image.data)
                throw std::runtime_error("cannot load prepared sprite: " + path);
            // Hulls keep their runtime alpha >= 128 content edge. Other
            // prepared art, especially the plume, retains its authored
            // soft falloff with the catalog's inclusive alpha >= 8 bounds.
            const auto record = records.find(id);
            const bool socketHull = record != records.end() && record->second.contains("engine_sockets");
            const float contentThreshold = socketHull ? .5f : 8.f / 255.f;
            const Rectangle content = GetImageAlphaBorder(image, contentThreshold);
            if (content.width <= 0 || content.height <= 0) {
                UnloadImage(image);
                throw std::runtime_error("prepared sprite has empty alpha bounds: " + path);
            }
            SpriteAnim anim;
            bool animated = false;
            try {
                animated = record != records.end() && ParseSpriteAnim(record->second, image.width, image.height, id, anim);
            } catch (...) {
                UnloadImage(image);
                throw;
            }
            Texture2D texture = LoadTextureFromImage(image);
            UnloadImage(image);
            if (!texture.id)
                throw std::runtime_error("GPU upload failed: " + path);
            SetTextureFilter(texture, TEXTURE_FILTER_POINT);
            gSpriteTextureCache.emplace(path, texture);
            // An animated sheet's "content" is one whole frame so animation-unaware callers stay sane.
            const Rectangle stored = animated ? Rectangle{0.f, 0.f, static_cast<float>(anim.frameWidth),
                                                          static_cast<float>(anim.frameHeight)}
                                              : content;
            if (animated)
                gSpriteAnims[texture.id] = std::move(anim);
            gSpriteContent[texture.id] = stored;
            if (texture.id < 4096u) {
                if (gSpriteContentById.size() <= texture.id)
                    gSpriteContentById.resize(texture.id + 1u, Rectangle{0, 0, 0, 0});
                gSpriteContentById[texture.id] = stored;
            }
            return texture;
        };
        const auto addEngineSockets = [&](const std::string& id, const std::string& path, Texture2D texture) {
            const auto found = records.find(id);
            if (found == records.end() || !found->second.contains("engine_sockets") ||
                !found->second.at("engine_sockets").is_object() ||
                !found->second.at("engine_sockets").contains("texel_xy") ||
                !found->second.at("engine_sockets").at("texel_xy").is_array())
                throw std::runtime_error("required hull engine socket metadata is missing: " + id);
            const auto anim = gSpriteAnims.find(texture.id);
            if (anim == gSpriteAnims.end())
                throw std::runtime_error("hull with engine sockets is not an animated sheet: " + id);
            const float frameWidth = static_cast<float>(anim->second.frameWidth);
            const float frameHeight = static_cast<float>(anim->second.frameHeight);
            ShipEngineLayout layout{};
            for (const auto& socket : found->second.at("engine_sockets").at("texel_xy")) {
                if (layout.count >= 3)
                    throw std::runtime_error("too many engine sockets: " + id);
                if (!socket.is_array() || socket.size() != 2 || !socket.at(0).is_number() || !socket.at(1).is_number())
                    throw std::runtime_error("invalid engine socket tuple: " + id);
                const float x = socket.at(0).get<float>(), y = socket.at(1).get<float>();
                if (!(x >= 0.f && x <= frameWidth && y >= 0.f && y <= frameHeight))
                    throw std::runtime_error("engine socket outside its frame: " + id);
                layout.sockets[layout.count++] = {x - frameWidth * .5f, y - frameHeight * .5f};
            }
            if (layout.count == 0)
                throw std::runtime_error("hull has no engine socket: " + id);
            gShipEngines[path] = layout;
        };
        std::unordered_map<std::string, std::string> trailColors; // by raster path
        const auto setSpriteFamily = [&](SpriteType type, const std::vector<std::string>& ids,
                                         const std::string& expectedRole) {
            if (ids.empty())
                throw std::runtime_error("required art sprite family is empty");
            std::vector<std::string> paths;
            paths.reserve(ids.size());
            for (const auto& id : ids) {
                const auto path = pathFor(id, expectedRole);
                const auto texture = loadTexture(id, path);
                if (!texture.id)
                    throw std::runtime_error("prepared sprite upload is empty: " + id);
                paths.push_back(path);
                if (expectedRole == "player_hull" || expectedRole == "enemy_hull")
                    addEngineSockets(id, path, texture);
                if (const auto& record = records.at(id); record.contains("trail_color")) {
                    const auto& colour = record.at("trail_color");
                    if (!colour.is_string() || colour.get<std::string>().size() != 7 ||
                        colour.get<std::string>()[0] != '#' ||
                        colour.get<std::string>().find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
                        throw std::runtime_error("trail_color is not #rrggbb: " + id);
                    trailColors[path] = colour.get<std::string>();
                }
            }
            const int index = static_cast<int>(type);
            gSpriteVariantPaths[index] = paths;
            gSpriteTextures[index] = gSpriteTextureCache.at(paths.front());
            auto& slots = gSpriteVariantSlots[index];
            slots.clear();
            slots.reserve(paths.size());
            for (const auto& p : paths) {
                const auto engIt = gShipEngines.find(p);
                const auto colourIt = trailColors.find(p);
                slots.push_back({gSpriteTextureCache.at(p), engIt != gShipEngines.end() ? engIt->second : ShipEngineLayout{},
                                 colourIt != trailColors.end() ? colourIt->second : std::string{}});
            }
        };
        const auto collectFamilyIds = [&](const std::string& family, const std::string& expectedRole,
                                          const std::string& baseId = std::string{}) {
            std::vector<std::pair<std::string, std::string>> ordered;
            std::unordered_map<std::string, bool> seenVariantIds;
            if (!baseId.empty()) {
                if (!records.count(baseId))
                    throw std::runtime_error("missing base prepared sprite: " + baseId);
                requireRole(baseId, expectedRole);
                ordered.emplace_back(std::string{}, baseId);
            }
            for (const auto& entry : manifest.at("sprites")) {
                const auto semantics = entry.value("semantics", nlohmann::json::object());
                const auto familyField = semantics.find("variant_family");
                if (familyField == semantics.end() || !familyField->is_string() ||
                    familyField->get<std::string>() != family)
                    continue;
                if (semantics.value("role", std::string{}) != expectedRole)
                    throw std::runtime_error("variant family contains a sprite with the wrong role: " + family);
                if (!semantics.value("visual_variation_only", false))
                    throw std::runtime_error("variant family is not marked art-only: " + family);
                const std::string id = entry.at("id").get<std::string>();
                const auto variantField = semantics.find("variant_id");
                const std::string variantId = variantField != semantics.end() && variantField->is_string()
                                                  ? variantField->get<std::string>()
                                                  : std::string{};
                if (variantId.empty() || !seenVariantIds.emplace(variantId, true).second)
                    throw std::runtime_error("missing or duplicate variant_id in family: " + family);
                ordered.emplace_back(variantId, id);
            }
            if (ordered.empty() || seenVariantIds.empty())
                throw std::runtime_error("missing prepared sprite family variants: " + family);
            std::stable_sort(ordered.begin() + (baseId.empty() ? 0 : 1), ordered.end(),
                             [](const auto& left, const auto& right) { return left.first < right.first; });
            std::vector<std::string> ids;
            ids.reserve(ordered.size());
            for (const auto& item : ordered)
                ids.push_back(item.second);
            return ids;
        };
        setSpriteFamily(SpriteType::PlayerVanguard, {"vanguard"}, "player_hull");
        setSpriteFamily(SpriteType::Player, {"vanguard"}, "player_hull");
        setSpriteFamily(SpriteType::PlayerLancer, {"lancer"}, "player_hull");
        setSpriteFamily(SpriteType::PlayerDemolisher, {"demolisher"}, "player_hull");
        // Enemies with two art variants: the pick is stable per entity.
        setSpriteFamily(SpriteType::Mimic, {"mimic_01", "mimic_02", "mimic_03"}, "enemy_hull");
        setSpriteFamily(SpriteType::Beta, {"beta_01", "beta_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Gamma, {"gamma_01", "gamma_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Hollow, {"hollow_01", "hollow_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Collector, {"collector_01", "collector_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Carrier, {"carrier_01", "carrier_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Toxic, {"toxic_01", "toxic_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Bomber, {"bomber_01", "bomber_02"}, "enemy_hull");
        setSpriteFamily(SpriteType::Sonic, {"sonic_01", "sonic_02"}, "enemy_hull");
        // Boss: five size tiers x two looks, tier-major (index = tier * 2 + look). world_renderer picks the tier from the boss's size.
        std::vector<std::string> bossIds;
        for (int tier = 0; tier < 5; ++tier)
            for (int look = 1; look <= 2; ++look)
                bossIds.push_back("boss_t" + std::to_string(tier) + "_0" + std::to_string(look));
        setSpriteFamily(SpriteType::Boss, bossIds, "enemy_hull");
        // Rocks: size class (s, m, l) x material (iron, rust, ice) x shape (lump, shard). hazard_renderer indexes this list.
        std::vector<std::string> rockIds;
        for (const char* cls : {"s", "m", "l"})
            for (const char* mat : {"iron", "rust", "ice"})
                for (const char* shape : {"lump", "shard"})
                    rockIds.push_back(std::string("asteroid_") + cls + "_" + mat + "_" + shape);
        setSpriteFamily(SpriteType::Asteroid, rockIds, "environment_hazard");
        setSpriteFamily(SpriteType::HealthPickup, {"health_pickup"}, "health_pickup");
        setSpriteFamily(SpriteType::Magnet, {"magnet_pickup"}, "magnet_pickup");
        const auto setPresentation = [&](PresentationArt art, const std::string& id, const std::string& expectedRole) {
            const int index = static_cast<int>(art);
            const auto path = pathFor(id, expectedRole);
            const Texture2D tex = loadTexture(id, path);
            gPresentationVariantPaths[index] = {path};
            gPresentationTextures[static_cast<size_t>(index)] = tex;
            gPresentationVariantCounts[static_cast<size_t>(index)] = 1u;
        };

        // Projectile artwork is selected by explicit weapon/stage semantics,
        // never by a renderer-family index. The paired normal and ultimate
        // silhouettes must be separate prepared files and share the declared
        // weapon identity.
        std::array<std::string, 16> projectilePairs{};
        std::array<std::string, 16> projectileKeys{};
        std::array<std::string, 16> projectileIds{};
        std::string hostileProjectileId;
        for (const auto& entry : manifest.at("sprites")) {
            const auto semantics = entry.value("semantics", nlohmann::json::object());
            if (!semantics.contains("projectile_stage"))
                continue;
            const std::string stage = semantics.at("projectile_stage").get<std::string>();
            const std::string id = entry.at("id").get<std::string>();
            const auto semanticString = [&semantics](const char* key) {
                const auto field = semantics.find(key);
                return field != semantics.end() && field->is_string() ? field->get<std::string>() : std::string{};
            };
            if (stage == "hostile") {
                if (!semantics.value("weapon_id", nlohmann::json(nullptr)).is_null() || !hostileProjectileId.empty())
                    throw std::runtime_error(
                        "hostile projectile metadata must have a null weapon id and one unique record");
                std::string family = semanticString("projectile_family");
                if (family != "enemy_projectile" || semanticString("role") != "hostile_projectile")
                    throw std::runtime_error("hostile projectile role/family is invalid: " + id);
                hostileProjectileId = id;
                gHostileProjectilePath = pathFor(id, "hostile_projectile");
                loadTexture(id, gHostileProjectilePath);
                continue;
            }
            const int weaponId = semantics.at("weapon_id").get<int>();
            const bool ultimate = stage == "ultimate";
            if ((stage != "normal" && !ultimate) || weaponId < 0 ||
                (ultimate ? !IsUltimateWeaponId(weaponId) : (weaponId >= kWeaponFamilyCount)))
                throw std::runtime_error("invalid projectile weapon id/stage semantics: " + id);
            const int baseWeaponId = ultimate ? weaponId - kUltimateIdOffset : weaponId;
            const int slot = baseWeaponId + (ultimate ? kWeaponFamilyCount : 0);
            if (!projectileKeys[slot].empty())
                throw std::runtime_error("duplicate projectile semantics for weapon/stage: " + id);
            // The decoy (weapon 6) has no projectile art: its hardware is the deployed beacon.
            if (baseWeaponId == 6)
                throw std::runtime_error("the decoy gun has no projectile sprite: " + id);
            const std::string expectedRole = "friendly_projectile";
            if (semanticString("role") != expectedRole)
                throw std::runtime_error("projectile role does not match weapon/stage: " + id);
            const std::string key = semanticString("weapon_key");
            const std::string pair = semanticString("semantic_pair");
            std::string family = semanticString("projectile_family");
            if (key.empty() || pair.empty() || family.empty())
                throw std::runtime_error("projectile metadata requires weapon_key, semantic_pair and family: " + id);
            if (semanticString("variant_family") != family)
                throw std::runtime_error("projectile family metadata is inconsistent: " + id);
            const std::string path = pathFor(id, expectedRole);
            loadTexture(id, path);
            gWeaponProjectilePaths[slot] = path;
            projectileIds[slot] = id;
            projectileKeys[slot] = key;
            projectilePairs[slot] = pair;
        }
        if (hostileProjectileId.empty())
            throw std::runtime_error("authored projectile set is missing its hostile projectile");
        for (int weapon = 0; weapon < 8; ++weapon) {
            const int normal = weapon, ultimate = weapon + 8;
            constexpr const char* normalIds[] = {"short_gun_normal", "scatter_gun_normal",  "piercing_gun_normal",
                                                 "bomb_gun_normal",  "seed_gun_normal",     "ricochet_gun_normal",
                                                 "",                 "blackhole_gun_normal"};
            constexpr const char* ultimateIds[] = {
                "short_gun_ultimate", "scatter_gun_ultimate",  "piercing_gun_ultimate", "bomb_gun_ultimate",
                "seed_gun_ultimate",  "ricochet_gun_ultimate", "",                     "blackhole_gun_ultimate"};
            if (weapon == 6)
                continue;
            if (projectileKeys[normal].empty() || projectileKeys[ultimate].empty() ||
                projectileKeys[ultimate] != projectileKeys[normal] + "_ultimate" ||
                projectilePairs[normal] != projectileKeys[normal] + ":normal" ||
                projectilePairs[ultimate] != projectileKeys[ultimate] + ":ultimate" ||
                projectileIds[normal] != normalIds[weapon] || projectileIds[ultimate] != ultimateIds[weapon])
                throw std::runtime_error("projectile normal/ultimate pair is incomplete or inconsistent");
            if (gWeaponProjectilePaths[normal] == gWeaponProjectilePaths[ultimate])
                throw std::runtime_error("projectile normal and ultimate must use distinct assets");
        }
        if (hostileProjectileId != "enemy_projectile")
            throw std::runtime_error("hostile projectile id is not the declared enemy_projectile asset");
        const PresentationArt normalArt[6] = {PresentationArt::ShortBolt,          PresentationArt::ScatterPellet,
                                              PresentationArt::PiercingBolt,       PresentationArt::BombProjectile,
                                              PresentationArt::FragmentProjectile, PresentationArt::RicochetProjectile};
        for (int weapon = 0; weapon < 8; ++weapon) {
            if (weapon == 6)
                continue;
            gWeaponProjectileTextures[weapon] = gSpriteTextureCache.at(gWeaponProjectilePaths[weapon]);
            gWeaponProjectileTextures[weapon + 8] = gSpriteTextureCache.at(gWeaponProjectilePaths[weapon + 8]);
        }
        gHostileProjectileTexture = gSpriteTextureCache.at(gHostileProjectilePath);
        for (int weapon = 0; weapon < 6; ++weapon) {
            const int pIdx = static_cast<int>(normalArt[weapon]);
            gPresentationVariantPaths[pIdx] = {gWeaponProjectilePaths[weapon]};
            gPresentationTextures[static_cast<size_t>(pIdx)] = gWeaponProjectileTextures[weapon];
            gPresentationVariantCounts[static_cast<size_t>(pIdx)] = 1u;
        }
        {
            const int eIdx = static_cast<int>(PresentationArt::EnemyBullet);
            gPresentationVariantPaths[eIdx] = {gHostileProjectilePath};
            gPresentationTextures[static_cast<size_t>(eIdx)] = gHostileProjectileTexture;
            gPresentationVariantCounts[static_cast<size_t>(eIdx)] = 1u;
        }
        gAuthoredWeaponProjectileSet = true;
        setPresentation(PresentationArt::XPGem, "xp_shard", "experience_pickup");
        setPresentation(PresentationArt::EnginePlume, "engine_plume", "neutral_engine_effect");
        setPresentation(PresentationArt::PoisonSmoke, "poison_smoke", "toxic_hazard_texture");
        setPresentation(PresentationArt::ProximityMine, "proximity_mine", "proximity_mine_hazard");
        setPresentation(PresentationArt::DecoyBeacon, "decoy_beacon", "stationary_decoy_beacon");
        setPresentation(PresentationArt::BlackHole, "black_hole_core", "black_hole_hazard_core");
        setPresentation(PresentationArt::XPGemT2, "xp_shard_t2", "experience_pickup");
        setPresentation(PresentationArt::XPGemT3, "xp_shard_t3", "experience_pickup");
        setPresentation(PresentationArt::EnemyBulletMagenta, "enemy_projectile_magenta", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBulletViolet, "enemy_projectile_violet", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBomb, "enemy_bomb", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBulletSlow, "enemy_projectile_slow", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBulletSplit, "enemy_projectile_split", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBulletAccel, "enemy_projectile_accel", "hostile_projectile_color");
        setPresentation(PresentationArt::EnemyBulletChild, "enemy_projectile_child", "hostile_projectile_color");
        setPresentation(PresentationArt::BlackHoleFriendly, "black_hole_core_friendly", "black_hole_hazard_core");
        setPresentation(PresentationArt::BlackHoleUltimate, "black_hole_core_ultimate", "black_hole_hazard_core");
        setPresentation(PresentationArt::SonicFx, "sonic_fx", "black_hole_hazard_core");
        for (const auto& entry : manifest.at("sprites")) {
            const auto semantics = entry.value("semantics", nlohmann::json::object());
            if (semantics.value("role", std::string{}) != "pixel_vfx")
                continue;
            const std::string id = entry.at("id").get<std::string>();
            gPixelVfx[id] = loadTexture(id, pathFor(id, "pixel_vfx"));
        }
        {
            // Trail atlas rows, in kTrailRow* order, then one recoloured Vanguard plume per distinct trail_color.
            const std::array<std::string, 4> sourcePaths{pathFor("vfx_dash_plume_vanguard", "pixel_vfx"),
                                                         pathFor("vfx_dash_plume_lancer", "pixel_vfx"),
                                                         pathFor("vfx_dash_plume_demolisher", "pixel_vfx"),
                                                         pathFor("engine_plume", "neutral_engine_effect")};
            std::vector<std::string> colours;
            for (int type = 0; type < kSpriteTypeCount; ++type) {
                for (auto& slot : gSpriteVariantSlots[type]) {
                    if (slot.trailColor.empty()) {
                        const auto t = static_cast<SpriteType>(type);
                        slot.trailRow = t == SpriteType::PlayerVanguard || t == SpriteType::Player ? kTrailRowVanguard
                                        : t == SpriteType::PlayerLancer                            ? kTrailRowLancer
                                        : t == SpriteType::PlayerDemolisher                        ? kTrailRowDemolisher
                                                                                                   : kTrailRowNeutral;
                        continue;
                    }
                    auto found = std::find(colours.begin(), colours.end(), slot.trailColor);
                    if (found == colours.end())
                        found = colours.insert(colours.end(), slot.trailColor);
                    slot.trailRow = static_cast<uint8_t>(sourcePaths.size() + (found - colours.begin()));
                }
            }
            const int rows = static_cast<int>(sourcePaths.size() + colours.size());
            if (rows > kTrailAtlasMaxRows)
                throw std::runtime_error("too many distinct trail colours");
            std::array<std::vector<Color>, 4> sheets;
            int sheetWidth = 0;
            for (size_t i = 0; i < sheets.size(); ++i) {
                Image image = LoadImage(sourcePaths[i].c_str());
                if (!image.data)
                    throw std::runtime_error("cannot load plume sheet: " + sourcePaths[i]);
                if (i == 0) {
                    sheetWidth = image.width;
                    gTrailSheetHeight = image.height;
                }
                Color* colors = image.width == sheetWidth && image.height == gTrailSheetHeight ? LoadImageColors(image)
                                                                                               : nullptr;
                UnloadImage(image);
                if (!colors)
                    throw std::runtime_error("plume sheets must share one size: " + sourcePaths[i]);
                sheets[i].assign(colors, colors + sheetWidth * gTrailSheetHeight);
                UnloadImageColors(colors);
            }
            std::vector<Color> pixels;
            pixels.reserve(static_cast<size_t>(sheetWidth) * gTrailSheetHeight * rows);
            for (const auto& sheet : sheets)
                pixels.insert(pixels.end(), sheet.begin(), sheet.end());
            for (const auto& colour : colours) {
                const auto value = static_cast<uint32_t>(std::stoul(colour.substr(1), nullptr, 16));
                const Vector3 target = ColorToHSV({static_cast<unsigned char>(value >> 16),
                                                   static_cast<unsigned char>(value >> 8),
                                                   static_cast<unsigned char>(value), 255});
                // New hue, saturation scaled to the target, brightness kept so the white core stays white.
                for (const Color c : sheets[0]) {
                    const Vector3 hsv = ColorToHSV(c);
                    const Color out =
                        ColorFromHSV(target.x, std::min(1.f, hsv.y * target.y / kTrailSourceSaturation), hsv.z);
                    pixels.push_back({out.r, out.g, out.b, c.a});
                }
            }
            const Image atlas{pixels.data(), sheetWidth, gTrailSheetHeight * rows, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            const Texture2D texture = LoadTextureFromImage(atlas);
            if (!texture.id)
                throw std::runtime_error("GPU upload failed: trail atlas");
            SetTextureFilter(texture, TEXTURE_FILTER_POINT);
            if (const auto old = gSpriteTextureCache.find(kTrailAtlasKey); old != gSpriteTextureCache.end()) {
                UnloadTexture(old->second);
                gSpriteTextureCache.erase(old);
            }
            gSpriteTextureCache.emplace(kTrailAtlasKey, texture);
            const auto plumeAnim = gSpriteAnims.find(gSpriteTextureCache.at(sourcePaths[0]).id);
            if (plumeAnim == gSpriteAnims.end())
                throw std::runtime_error("the Vanguard dash plume is not an animated sheet");
            gSpriteAnims[texture.id] = plumeAnim->second;
            gTrailAtlas = texture;
        }
        std::cout << "[SpriteRenderer] Loaded art family: vanguard="
                  << GetSpriteVariantCount(SpriteType::PlayerVanguard)
                  << " lancer=" << GetSpriteVariantCount(SpriteType::PlayerLancer)
                  << " demolisher=" << GetSpriteVariantCount(SpriteType::PlayerDemolisher)
                  << " mimic=" << GetSpriteVariantCount(SpriteType::Mimic)
                  << " beta=" << GetSpriteVariantCount(SpriteType::Beta)
                  << " gamma=" << GetSpriteVariantCount(SpriteType::Gamma)
                  << " hollow=" << GetSpriteVariantCount(SpriteType::Hollow)
                  << " collector=" << GetSpriteVariantCount(SpriteType::Collector)
                  << " carrier=" << GetSpriteVariantCount(SpriteType::Carrier)
                  << " toxic=" << GetSpriteVariantCount(SpriteType::Toxic)
                  << " bomber=" << GetSpriteVariantCount(SpriteType::Bomber)
                  << " sonic=" << GetSpriteVariantCount(SpriteType::Sonic)
                  << " boss=" << GetSpriteVariantCount(SpriteType::Boss)
                  << " asteroid=" << GetSpriteVariantCount(SpriteType::Asteroid)
                  << " health=" << GetSpriteVariantCount(SpriteType::HealthPickup)
                  << " xp=" << GetPresentationVariantCount(PresentationArt::XPGem)
                  << " plume=" << GetPresentationVariantCount(PresentationArt::EnginePlume)
                  << " (point filter)\n";
    } catch (const std::exception& error) {
        std::cerr << "[SpriteRenderer] Invalid art asset catalog: " << error.what() << "\n";
        UnloadSpriteTextures();
        return false;
    }
    return true;
}
bool LoadPoisonSmokeTexture() {
    return GetPresentationTexture(PresentationArt::PoisonSmoke).id != 0;
}
} // namespace

Texture2D GetPresentationTexture(PresentationArt art) {
    const int index = static_cast<int>(art);
    if (index < 0 || index >= static_cast<int>(PresentationArt::COUNT))
        return {};
    return gPresentationTextures[static_cast<size_t>(index)];
}
uint32_t GetPresentationVariantCount(PresentationArt art) noexcept {
    const int index = static_cast<int>(art);
    if (index < 0 || index >= static_cast<int>(PresentationArt::COUNT))
        return 0;
    return gPresentationVariantCounts[static_cast<size_t>(index)];
}
Texture2D GetWeaponProjectilePresentation(int weaponId, bool ultimate) {
    if (weaponId < 0 || weaponId > 7)
        return {};
    const size_t slot = static_cast<size_t>(weaponId + (ultimate ? 8 : 0));
    return gWeaponProjectileTextures[slot];
}
Texture2D GetHostileProjectilePresentation() {
    return gHostileProjectileTexture;
}
uint32_t ResolveStableSpriteVariant(uint64_t entityIdentity, SpriteType type, uint32_t variantCount,
                                    uint64_t seed) noexcept {
    if (variantCount <= 1)
        return 0;
    uint64_t value =
        entityIdentity ^ seed ^ (static_cast<uint64_t>(static_cast<uint8_t>(type)) + 1u) * 0x9E3779B97F4A7C15ull;
    value += 0x9E3779B97F4A7C15ull;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    value ^= value >> 31;
    return static_cast<uint32_t>(value % variantCount);
}
Rectangle GetSpriteContentRectangle(Texture2D texture) {
    if (texture.id < gSpriteContentById.size()) {
        const Rectangle& cached = gSpriteContentById[texture.id];
        if (cached.width > 0.f && cached.height > 0.f)
            return cached;
    }
    const auto found = gSpriteContent.find(texture.id);
    return found != gSpriteContent.end() ? found->second : Rectangle{0, 0, (float)texture.width, (float)texture.height};
}
Texture2D GetPixelVfx(const char* id) {
    const auto found = gPixelVfx.find(id);
    return found != gPixelVfx.end() ? found->second : Texture2D{};
}
int GetSpriteClip(Texture2D texture, const char* name) {
    const SpriteAnim* anim = GetSpriteAnim(texture);
    return anim ? anim->findClip(name) : -1;
}
void DrawSpriteProgress(Texture2D texture, Vector2 center, float progress, int clip, float degrees, Color tint) {
    const SpriteAnim* anim = GetSpriteAnim(texture);
    if (!anim)
        return;
    int first = 0, last = anim->frames - 1;
    if (clip >= 0 && clip < static_cast<int>(anim->clips.size())) {
        first = anim->clips[static_cast<size_t>(clip)].from;
        last = anim->clips[static_cast<size_t>(clip)].to;
    }
    const int count = last - first + 1;
    const int frame = first + std::clamp(static_cast<int>(std::clamp(progress, 0.f, 1.f) * count), 0, count - 1);
    const AnimFrameRect f = AnimFrameSource(*anim, frame);
    const float units = SpriteUnitsPerTexel();
    DrawTexturePro(texture, {f.x, f.y, f.w, f.h}, {center.x, center.y, f.w * units, f.h * units},
                   {f.w * units * .5f, f.h * units * .5f}, degrees, tint);
}
void DrawPhysicalBlast(Vector2 center, float radius, float progress, uint8_t alpha) {
    static Texture2D small{}, medium{}, boss{};
    if (!small.id) {
        small = GetPixelVfx("vfx_blast_small");
        medium = GetPixelVfx("vfx_blast_medium");
        boss = GetPixelVfx("vfx_blast_boss");
    }
    const Texture2D texture = radius < 40.f ? small : radius < 120.f ? medium : boss;
    const SpriteAnim* anim = GetSpriteAnim(texture);
    if (!anim || radius <= 0 || progress >= 1.f)
        return;
    const int frame = std::clamp(static_cast<int>(std::clamp(progress, 0.f, 1.f) * anim->frames), 0, anim->frames - 1);
    const AnimFrameRect f = AnimFrameSource(*anim, frame);
    const float units = SpriteUnitsPerTexel();
    DrawTexturePro(texture, {f.x, f.y, f.w, f.h}, {center.x, center.y, f.w * units, f.h * units},
                   {f.w * units * .5f, f.h * units * .5f}, 0, {255, 255, 255, alpha});
}
Texture2D GetPoisonSmokeTexture() {
    return GetPresentationTexture(PresentationArt::PoisonSmoke);
}

uint32_t GetSpriteVariantCount(SpriteType type) noexcept {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= kSpriteTypeCount)
        return 0;
    return static_cast<uint32_t>(gSpriteVariantSlots[index].size());
}

Texture2D GetSpriteVariantTexture(SpriteType type, uint32_t variantIndex) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= kSpriteTypeCount)
        return {};
    const auto& slots = gSpriteVariantSlots[index];
    if (variantIndex >= slots.size())
        return {};
    return slots[variantIndex].texture;
}

ShipEngineLayout GetShipEngineLayout(SpriteType type, uint32_t variantIndex) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= kSpriteTypeCount)
        return {};
    const auto& slots = gSpriteVariantSlots[index];
    if (variantIndex >= slots.size())
        return {};
    return slots[variantIndex].engine;
}

Texture2D GetTrailAtlas() {
    return gTrailAtlas;
}

uint8_t GetTrailAtlasRow(SpriteType type, uint32_t variantIndex) {
    const int index = static_cast<int>(type);
    if (index < 0 || index >= kSpriteTypeCount)
        return kTrailRowNeutral;
    const auto& slots = gSpriteVariantSlots[index];
    return variantIndex < slots.size() ? slots[variantIndex].trailRow : kTrailRowNeutral;
}

Rectangle GetTrailAtlasSource(uint8_t row, uint64_t seed) {
    Rectangle src = ResolveSpriteQuad(gTrailAtlas, 1.f, seed).src;
    src.y += static_cast<float>(row) * static_cast<float>(gTrailSheetHeight);
    return src;
}

static bool SpriteTypeUsesAuthoredTexture(SpriteType type) {
    switch (type) {
    case SpriteType::GemT1:
    case SpriteType::GemT2:
    case SpriteType::GemT3:
    case SpriteType::Bullet:
    case SpriteType::Bullet0:
    case SpriteType::Bullet1:
    case SpriteType::Bullet2:
    case SpriteType::Bullet3:
    case SpriteType::Bullet4:
    case SpriteType::Bullet5:
    case SpriteType::Bullet6:
    case SpriteType::Bullet7:
    case SpriteType::BulletU0:
    case SpriteType::BulletU1:
    case SpriteType::BulletU2:
    case SpriteType::BulletU3:
    case SpriteType::BulletU4:
    case SpriteType::BulletU5:
    case SpriteType::BulletU6:
    case SpriteType::BulletU7:
    case SpriteType::BulletEnemy:
        return false;
    default:
        return true;
    }
}

static SpriteType PlayerShipSprite(PlayerShipId id) {
    switch (NormalizePlayerShipId(id)) {
    case PlayerShipId::Vanguard:
        return SpriteType::PlayerVanguard;
    case PlayerShipId::Lancer:
        return SpriteType::PlayerLancer;
    case PlayerShipId::Demolisher:
        return SpriteType::PlayerDemolisher;
    }
    return SpriteType::PlayerVanguard;
}

bool LoadSpriteTextureStep(int i) {
    if (i < 0 || i >= kSpriteTypeCount)
        return false;
    if (i == 0) {
        if (!LoadArt())
            return false;
        if (!LoadPresentationArt()) {
            UnloadSpriteTextures();
            return false;
        }
    }
    if (i == static_cast<int>(SpriteType::Toxic) && !LoadPoisonSmokeTexture()) {
        std::cerr << "[SpriteRenderer] ERROR: missing poison smoke VFX texture\n";
        return false;
    }
    if (!SpriteTypeUsesAuthoredTexture(static_cast<SpriteType>(i))) {
        if (!LoadPresentationArt())
            return false;
        gFamilyReady[i] = true;
        return true;
    }
    if (gSpriteTextures[i].id != 0)
        return true;
    if (gSpriteVariantPaths.find(i) == gSpriteVariantPaths.end()) {
        std::cerr << "[SpriteRenderer] ERROR: missing required art sprite slot: " << i << "\n";
        return false;
    }
    std::cerr << "[SpriteRenderer] ERROR: art sprite slot has no uploaded texture: " << i << "\n";
    return false;
}

bool IsSpriteLoaded(SpriteType type) {
    const int i = static_cast<int>(type);
    return i >= 0 && i < kSpriteTypeCount && (gFamilyReady[i] || gSpriteTextures[i].id != 0);
}

void UnloadSpriteTextures() {
    for (const auto& entry : gSpriteTextureCache)
        UnloadTexture(entry.second);
    gSpriteTextureCache.clear();
    gSpriteContent.clear();
    gSpriteContentById.clear();
    gSpriteAnims.clear();
    gPresentationTextures.fill({});
    gPresentationVariantCounts.fill(0u);
    gWeaponProjectileTextures.fill({});
    gHostileProjectileTexture = {};
    for (auto& slots : gSpriteVariantSlots)
        slots.clear();
    gPixelVfx.clear();
    gShipEngines.clear();
    gTrailAtlas = {};
    gTrailSheetHeight = 0;
    gSpriteVariantPaths.clear();
    gPresentationVariantPaths.clear();
    gWeaponProjectilePaths.fill({});
    gHostileProjectilePath.clear();
    gAuthoredWeaponProjectileSet = false;
    for (int i = 0; i < kSpriteTypeCount; ++i) {
        gSpriteTextures[i] = {};
        gFamilyReady[i] = false;
    }
}

Texture2D GetPlayerShipPreviewTexture(PlayerShipId id, uint32_t variantIndex) {
    return GetSpriteVariantTexture(PlayerShipSprite(id), variantIndex);
}

const SpriteAnim* GetSpriteAnim(Texture2D texture) {
    const auto found = gSpriteAnims.find(texture.id);
    return found != gSpriteAnims.end() ? &found->second : nullptr;
}

float SpriteUnitsPerTexel() {
    return 1.f / std::max(.01f, gCameraState.camera.zoom);
}

SpriteQuad ResolveSpriteQuad(Texture2D texture, float halfSize, uint64_t entityId, int clip, float clipStart) {
    if (const SpriteAnim* anim = GetSpriteAnim(texture)) {
        // Phase hash keeps same-type entities out of step; GetTime() is wall time, fine for looping cycles.
        const uint32_t phase = ResolveStableSpriteVariant(entityId, SpriteType::Player, 1u << 16);
        const AnimFrameRect f = AnimFrameSource(*anim, ResolveAnimFrame(*anim, static_cast<float>(GetTime()), phase, clip, clipStart));
        const float units = SpriteUnitsPerTexel();
        return {{f.x, f.y, f.w, f.h}, f.w * units, f.h * units};
    }
    const Rectangle src = GetSpriteContentRectangle(texture);
    const float scale = halfSize * 2.f / std::max(src.width, src.height);
    return {src, src.width * scale, src.height * scale};
}

void DrawHullSprite(Texture2D texture, Vector2 center, float halfSize, float degrees, Color tint, uint64_t entityId,
                    int clip, float clipStart) {
    if (!texture.id || halfSize <= 0)
        return;
    const SpriteQuad q = ResolveSpriteQuad(texture, halfSize, entityId, clip, clipStart);
    DrawTexturePro(texture, q.src, {center.x, center.y, q.width, q.height}, {q.width * .5f, q.height * .5f}, degrees, tint);
}
