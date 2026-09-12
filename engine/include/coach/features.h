#pragma once
// Position features for similarity search over a player's stored mistakes.
//
// Features are normalised to the point of view of one side ("us", normally
// the player who erred): if that side is Black the board is mirrored, so a
// weakness learnt as White also matches the same structure as Black.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "coach/position.h"

namespace coach {

struct Features {
    // [0] = us, [1] = them, all from us-as-White orientation.
    Bitboard pawns[2] = {0, 0};
    Bitboard minors[2] = {0, 0};
    Bitboard majors[2] = {0, 0};
    Bitboard king_zone[2] = {0, 0};
    uint8_t material[2][5] = {};  // P N B R Q counts
    uint32_t motifs = 0;          // bitmask over motif_tags()
    uint8_t phase = 0;            // 0..24

    static constexpr size_t BYTES = 8 * 8 + 10 + 4 + 1;
    std::string serialize() const;                         // fixed-size little-endian blob
    static Features deserialize(const std::string& blob);  // throws on wrong size
};

Features extract_features(const Position& pos, Color us, const std::vector<std::string>& motif_tags = {});

struct SimilarityWeights {
    double pawns = 0.35, pieces = 0.20, kings = 0.10, material = 0.15, motifs = 0.20;
};

// 0..1. Weighted Jaccard overlap of pawn/piece/king-zone bitboards, material
// closeness, and motif tag overlap.
double similarity(const Features& a, const Features& b, const SimilarityWeights& w = {});

// Brute-force nearest neighbours: a player has hundreds of mistakes, not
// millions, so a linear scan takes microseconds.
class MistakeIndex {
public:
    void add(int64_t id, const Features& f, double weight = 1.0);
    void remove(int64_t id);
    void clear() { items_.clear(); }
    size_t size() const { return items_.size(); }
    // Top-k by similarity * weight (weight lets the caller favour overdue cards).
    std::vector<std::pair<int64_t, double>> query(const Features& f, size_t k) const;
    double best_score(const Features& f) const;  // max similarity * weight, 0 if empty

private:
    struct Item {
        int64_t id;
        Features f;
        double weight;
    };
    std::vector<Item> items_;
};

}  // namespace coach
