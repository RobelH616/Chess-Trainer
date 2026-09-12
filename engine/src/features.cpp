#include "coach/features.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "coach/motifs.h"

namespace coach {

namespace {

Bitboard flip(Bitboard b) { return __builtin_bswap64(b); }  // mirror ranks

double jaccard(Bitboard a, Bitboard b) {
    Bitboard u = a | b;
    return u ? double(popcount(a & b)) / popcount(u) : 1.0;
}

void put_u64(std::string& s, uint64_t v) {
    for (int i = 0; i < 8; ++i) s += char((v >> (8 * i)) & 0xFF);
}
uint64_t get_u64(const std::string& s, size_t& at) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= uint64_t(uint8_t(s[at + i])) << (8 * i);
    at += 8;
    return v;
}

}  // namespace

Features extract_features(const Position& pos, Color us, const std::vector<std::string>& tags) {
    Features f;
    const bool mirror = us == BLACK;
    auto norm = [&](Bitboard b) { return mirror ? flip(b) : b; };
    for (int side = 0; side < 2; ++side) {
        Color c = side == 0 ? us : ~us;
        f.pawns[side] = norm(pos.pieces(c, PAWN));
        f.minors[side] = norm(pos.pieces(c, KNIGHT) | pos.pieces(c, BISHOP));
        f.majors[side] = norm(pos.pieces(c, ROOK) | pos.pieces(c, QUEEN));
        int k = pos.king_square(c);
        f.king_zone[side] = norm(attacks::king(k) | square_bb(k));
        for (int pt = PAWN; pt <= QUEEN; ++pt) f.material[side][pt] = uint8_t(popcount(pos.pieces(c, PieceType(pt))));
    }
    for (const auto& t : tags) {
        int bit = motif_bit(t);
        if (bit >= 0) f.motifs |= 1u << bit;
    }
    int phase = 0;
    for (int side = 0; side < 2; ++side)
        phase += f.material[side][KNIGHT] + f.material[side][BISHOP] + 2 * f.material[side][ROOK] + 4 * f.material[side][QUEEN];
    f.phase = uint8_t(std::min(phase, 24));
    return f;
}

std::string Features::serialize() const {
    std::string s;
    s.reserve(BYTES);
    for (int i = 0; i < 2; ++i) put_u64(s, pawns[i]);
    for (int i = 0; i < 2; ++i) put_u64(s, minors[i]);
    for (int i = 0; i < 2; ++i) put_u64(s, majors[i]);
    for (int i = 0; i < 2; ++i) put_u64(s, king_zone[i]);
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 5; ++j) s += char(material[i][j]);
    for (int i = 0; i < 4; ++i) s += char((motifs >> (8 * i)) & 0xFF);
    s += char(phase);
    return s;
}

Features Features::deserialize(const std::string& s) {
    if (s.size() != BYTES) throw std::invalid_argument("feature blob has wrong size");
    Features f;
    size_t at = 0;
    for (int i = 0; i < 2; ++i) f.pawns[i] = get_u64(s, at);
    for (int i = 0; i < 2; ++i) f.minors[i] = get_u64(s, at);
    for (int i = 0; i < 2; ++i) f.majors[i] = get_u64(s, at);
    for (int i = 0; i < 2; ++i) f.king_zone[i] = get_u64(s, at);
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 5; ++j) f.material[i][j] = uint8_t(s[at++]);
    f.motifs = 0;
    for (int i = 0; i < 4; ++i) f.motifs |= uint32_t(uint8_t(s[at++])) << (8 * i);
    f.phase = uint8_t(s[at]);
    return f;
}

double similarity(const Features& a, const Features& b, const SimilarityWeights& w) {
    const double pawns = (jaccard(a.pawns[0], b.pawns[0]) + jaccard(a.pawns[1], b.pawns[1])) / 2;
    const double pieces = (jaccard(a.minors[0], b.minors[0]) + jaccard(a.minors[1], b.minors[1]) +
                           jaccard(a.majors[0], b.majors[0]) + jaccard(a.majors[1], b.majors[1])) / 4;
    const double kings = (jaccard(a.king_zone[0], b.king_zone[0]) + jaccard(a.king_zone[1], b.king_zone[1])) / 2;
    // Material closeness: weighted count difference in pawn units, 0 at >= 10 pawns apart.
    constexpr int VAL[5] = {1, 3, 3, 5, 9};
    int diff = 0;
    for (int s = 0; s < 2; ++s)
        for (int p = 0; p < 5; ++p) diff += VAL[p] * std::abs(int(a.material[s][p]) - int(b.material[s][p]));
    const double material = std::max(0.0, 1.0 - diff / 10.0);
    const uint32_t mu = a.motifs | b.motifs;
    const double motifs = mu ? double(std::popcount(a.motifs & b.motifs)) / std::popcount(mu) : 1.0;
    const double total = w.pawns + w.pieces + w.kings + w.material + w.motifs;
    return (w.pawns * pawns + w.pieces * pieces + w.kings * kings + w.material * material + w.motifs * motifs) / total;
}

void MistakeIndex::add(int64_t id, const Features& f, double weight) {
    remove(id);
    items_.push_back({id, f, weight});
}

void MistakeIndex::remove(int64_t id) {
    items_.erase(std::remove_if(items_.begin(), items_.end(), [id](const Item& i) { return i.id == id; }),
                 items_.end());
}

std::vector<std::pair<int64_t, double>> MistakeIndex::query(const Features& f, size_t k) const {
    std::vector<std::pair<int64_t, double>> scored;
    scored.reserve(items_.size());
    for (const auto& it : items_) scored.emplace_back(it.id, similarity(f, it.f) * it.weight);
    size_t n = std::min(k, scored.size());
    std::partial_sort(scored.begin(), scored.begin() + n, scored.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });
    scored.resize(n);
    return scored;
}

double MistakeIndex::best_score(const Features& f) const {
    double best = 0;
    for (const auto& it : items_) best = std::max(best, similarity(f, it.f) * it.weight);
    return best;
}

}  // namespace coach
