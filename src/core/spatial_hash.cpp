#include "core/spatial_hash.hpp"
#include <algorithm>
#include <cmath>

SpatialHash gSpatialHash;

static constexpr float kMinCellSize = 1.f;

// insert() and query() cast cell coordinates to int, which is undefined for a float that
// int cannot hold ([conv.fpint]). Geometry outside these bounds, NaN included, is refused
// in both modes. No position or radius in the game comes near them.
static constexpr float kMaxCellCoord = 1048576.f; // |x| + |y| + radius, in cells
static constexpr float kMaxCellRadius = 1024.f;   // bounds the cells one box is walked over

static bool InCellDomain(float x, float y, float radius, float invCellSize) {
    return (std::fabs(x) + std::fabs(y) + std::fabs(radius)) * invCellSize <= kMaxCellCoord &&
           std::fabs(radius) * invCellSize <= kMaxCellRadius;
}

SpatialHash::SpatialHash(float cellSize)
    : cellSize_(cellSize > 0.f ? cellSize : kMinCellSize), invCellSize_(1.f / cellSize_) {
    bucketHead_.fill(-1);
    usedBuckets_.reserve(256);
    nodes_.reserve(2048);
}

void SpatialHash::reset(float cellSize) {
    cellSize_ = (cellSize > 0.f ? cellSize : kMinCellSize);
    invCellSize_ = 1.f / cellSize_;
    bucketHead_.fill(-1);
    usedBuckets_.clear();
    nodes_.clear();
    seenEpoch_.clear();
    queryEpoch_ = 0;
#ifdef SPACEVIVOR_DEVTOOL
    flat_.clear();
    candidates_ = 0;
#endif
}

void SpatialHash::clear() {
#ifdef SPACEVIVOR_DEVTOOL
    brute_ = pendingBrute_;
    flat_.clear();
    totalCandidates_ += candidates_;
    candidates_ = 0;
#endif
    for (uint32_t b : usedBuckets_)
        bucketHead_[b] = -1;
    usedBuckets_.clear();
    nodes_.clear();
}

#ifdef SPACEVIVOR_DEVTOOL
void SpatialHash::cellCounts(std::vector<CellCount>& out) const {
    out.clear();
    std::vector<uint64_t> keys;
    keys.reserve(nodes_.size());
    for (const Node& node : nodes_)
        keys.push_back(node.key);
    std::sort(keys.begin(), keys.end());

    for (size_t start = 0; start < keys.size();) {
        size_t end = start;
        while (end < keys.size() && keys[end] == keys[start])
            ++end;
        // Inverse of cellKey(): the low and high 32 bits hold the signed cell coordinates.
        out.push_back({static_cast<int32_t>(static_cast<uint32_t>(keys[start])),
                       static_cast<int32_t>(static_cast<uint32_t>(keys[start] >> 32)), static_cast<int>(end - start)});
        start = end;
    }
}

SpatialHash::CellStats SpatialHash::cellStats() const {
    std::vector<CellCount> cells;
    cellCounts(cells);
    CellStats stats;
    stats.activeCells = static_cast<int>(cells.size());
    for (const CellCount& cell : cells)
        stats.maxEntities = std::max(stats.maxEntities, cell.count);
    return stats;
}
#endif

void SpatialHash::insert(flecs::entity_t id, float x, float y, float radius) {
    if (!InCellDomain(x, y, radius, invCellSize_))
        return;
#ifdef SPACEVIVOR_DEVTOOL
    if (brute_) {
        flat_.push_back(id);
        return;
    }
#endif
    const int xMin = toCell(x - radius);
    const int xMax = toCell(x + radius);
    const int yMin = toCell(y - radius);
    const int yMax = toCell(y + radius);

    for (int cx = xMin; cx <= xMax; ++cx) {
        for (int cy = yMin; cy <= yMax; ++cy) {
            const uint64_t k = cellKey(cx, cy);
            const uint32_t b = bucketIndex(cx, cy);
            const int32_t head = bucketHead_[b];
            if (head < 0)
                usedBuckets_.push_back(b);
            const int32_t nodeIdx = static_cast<int32_t>(nodes_.size());
            nodes_.push_back({k, id, head});
            bucketHead_[b] = nodeIdx;
        }
    }
}

void SpatialHash::query(float x, float y, float radius, std::vector<flecs::entity_t>& out) const {
    if (!InCellDomain(x, y, radius, invCellSize_))
        return;
#ifdef SPACEVIVOR_DEVTOOL
    if (brute_) {
        out.insert(out.end(), flat_.begin(), flat_.end());
        candidates_ += flat_.size();
        return;
    }
    const size_t countBefore = out.size();
#endif
    if (nodes_.empty())
        return;

    const int xMin = toCell(x - radius);
    const int xMax = toCell(x + radius);
    const int yMin = toCell(y - radius);
    const int yMax = toCell(y + radius);

    // Bump epoch: any seenEpoch_[idx] != queryEpoch_ means unseen this query.
    // Epoch wraps at UINT32_MAX; clear the table so stale entries are not read as "seen".
    if (++queryEpoch_ == 0) {
        std::fill(seenEpoch_.begin(), seenEpoch_.end(), 0u);
        queryEpoch_ = 1;
    }

    for (int cx = xMin; cx <= xMax; ++cx) {
        for (int cy = yMin; cy <= yMax; ++cy) {
            const uint32_t b = bucketIndex(cx, cy);
            int32_t nodeIdx = bucketHead_[b];
            if (nodeIdx < 0)
                continue;
            const uint64_t k = cellKey(cx, cy);
            while (nodeIdx >= 0) {
                const Node& node = nodes_[static_cast<size_t>(nodeIdx)];
                nodeIdx = node.next;
                if (node.key != k)
                    continue;
                const uint32_t idx = static_cast<uint32_t>(node.id);
                if (idx >= seenEpoch_.size())
                    seenEpoch_.resize(idx + 1, 0u);
                if (seenEpoch_[idx] == queryEpoch_)
                    continue;
                seenEpoch_[idx] = queryEpoch_;
                out.push_back(node.id);
            }
        }
    }
#ifdef SPACEVIVOR_DEVTOOL
    candidates_ += out.size() - countBefore;
#endif
}
