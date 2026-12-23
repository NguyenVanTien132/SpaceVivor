#pragma once

#include "flecs.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

// Flat open-bucket spatial hash grid: divides the world into fixed-size cells.
// clear() + insert() each frame, then query() for broad-phase collision candidates.
// A frame allocates nothing as long as the load stays within what earlier frames reached:
// the node and used-bucket lists grow with the entries inserted, the dedup table with the
// highest entity index seen by a query, and the caller's result vector with the largest
// query. The intrusive flat node list keeps cell traversal cache-friendly.
class SpatialHash {
public:
    explicit SpatialHash(float cellSize = 128.f);

    void reset(float cellSize);

    // Remove all entries. O(used buckets) — preserves node vector capacity.
    void clear();

    void insert(flecs::entity_t id, float x, float y, float radius);

    // Returns candidates that may overlap (x,y,radius). Caller must do exact check.
    // Output is appended to `out`.
    void query(float x, float y, float radius, std::vector<flecs::entity_t>& out) const;

    float cellSize() const { return cellSize_; }
    int activeCells() const { return static_cast<int>(usedBuckets_.size()); }

#ifdef SPACEVIVOR_DEVTOOL
    // Applied by the next clear(), so one frame never mixes two structures.
    void setBruteForce(bool on) { pendingBrute_ = on; }
    bool bruteForce() const { return pendingBrute_; }

    struct CellStats {
        int activeCells = 0; // distinct cells, while activeCells() counts hash buckets
        int maxEntities = 0;
    };
    // Sorts a copy of the keys, so call it a few times per second at most.
    CellStats cellStats() const;

    struct CellCount {
        int cx = 0;
        int cy = 0;
        int count = 0;
    };
    // Occupied cells of the last build, for the grid overlay. Empty in brute-force mode.
    void cellCounts(std::vector<CellCount>& out) const;
    // query() left out of the candidate counter, so drawing the overlay does not change the metrics.
    void queryUncounted(float x, float y, float radius, std::vector<flecs::entity_t>& out) const {
        const uint64_t before = candidates_;
        query(x, y, radius, out);
        candidates_ = before;
    }
    // Candidates of all finished steps. Callers divide a difference by the steps between.
    uint64_t candidatesTotal() const { return totalCandidates_; }
#endif

private:
    static constexpr uint32_t kBucketCount = 2048u;
    static constexpr uint32_t kBucketMask = kBucketCount - 1u;

    struct Node {
        uint64_t key;
        flecs::entity_t id;
        int32_t next;
    };

    static inline uint64_t cellKey(int cx, int cy) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(cx))) |
               (static_cast<uint64_t>(static_cast<uint32_t>(cy)) << 32);
    }

    static inline uint32_t bucketIndex(int cx, int cy) {
        const uint32_t h = (static_cast<uint32_t>(cx) * 73856093u) ^ (static_cast<uint32_t>(cy) * 19349663u);
        return (h ^ (h >> 11)) & kBucketMask;
    }

    int toCell(float v) const { return static_cast<int>(std::floor(v * invCellSize_)); }

    float cellSize_;
    float invCellSize_;
    std::array<int32_t, kBucketCount> bucketHead_;
    std::vector<uint32_t> usedBuckets_;
    std::vector<Node> nodes_;

    // Generation-counter dedup: avoids sort+unique on every query().
    // seenEpoch_ is indexed by the lower-32-bit entity index (Flecs pool slot).
    mutable std::vector<uint32_t> seenEpoch_;
    mutable uint32_t queryEpoch_ = 0;

#ifdef SPACEVIVOR_DEVTOOL
    bool brute_ = false;
    bool pendingBrute_ = false;
    std::vector<flecs::entity_t> flat_;
    mutable uint64_t candidates_ = 0;
    uint64_t totalCandidates_ = 0;
#endif
};

extern SpatialHash gSpatialHash;
