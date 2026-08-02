#include "coach/motifs.h"

#include <algorithm>

#include "coach/eval.h"
#include "coach/see.h"

namespace coach {

const std::vector<std::string>& motif_tags() {
    static const std::vector<std::string> tags = {
        "fork", "pin", "skewer", "discovered_attack", "win_material", "mate",
        "hanging_piece", "back_rank", "allowed_mate", "allowed_fork", "allowed_pin",
        "missed_fork", "missed_pin", "missed_skewer", "missed_discovered_attack",
        "missed_win_material", "missed_mate", "opening_error", "positional",
    };
    return tags;
}

int motif_bit(const std::string& tag) {
    const auto& t = motif_tags();
    auto it = std::find(t.begin(), t.end(), tag);
    return it == t.end() ? -1 : int(it - t.begin());
}

namespace {

int value_of(Piece p) { return p == NO_PIECE ? 0 : PIECE_VALUE[type_of(p)]; }

bool defended(const Position& pos, int sq, Color by) {
    return pos.attackers_to(sq, pos.occupancy()) & pos.occupancy(by);
}

Bitboard attacks_from(const Position& pos, int sq) {
    Piece p = pos.piece_on(sq);
    if (p == NO_PIECE) return 0;
    if (type_of(p) == PAWN) return attacks::pawn(color_of(p), sq);
    return attacks::piece(type_of(p), sq, pos.occupancy());
}

}  // namespace

std::optional<Motif> fork_after(Position& pos, Move m) {
    const Color us = pos.side_to_move(), them = ~us;
    pos.make_move(m);
    std::optional<Motif> out;
    const int to = m.to();
    const Piece forker = pos.piece_on(to);
    const int fval = value_of(forker);
    // A forker the opponent can win outright is not a fork, just a lost piece
    // (unless it gives check: then the opponent must deal with the check first,
    // and capturing the forker is the only answer we discount).
    if (see_square_threat(pos, to) == 0) {
        Motif f{"fork", {to}};
        for (Bitboard t = attacks_from(pos, to) & pos.occupancy(them); t;) {
            int sq = pop_lsb(t);
            Piece v = pos.piece_on(sq);
            if (type_of(v) == KING || value_of(v) > fval || (type_of(v) != PAWN && !defended(pos, sq, them)))
                f.squares.push_back(sq);
        }
        if (f.squares.size() >= 3) out = f;
    }
    pos.unmake_move();
    (void)us;
    return out;
}

std::optional<Motif> wins_material(Position& pos, Move m, int threshold) {
    if (!m.is_capture()) return std::nullopt;
    if (see(pos, m) >= threshold) return Motif{"win_material", {m.from(), m.to()}};
    return std::nullopt;
}

std::optional<Motif> discovered_attack(Position& pos, Move m) {
    const Color us = pos.side_to_move(), them = ~us;
    const int from = m.from();
    // Friendly sliders whose line passes through `from`.
    Bitboard sliders = (pos.pieces(us, BISHOP) | pos.pieces(us, ROOK) | pos.pieces(us, QUEEN)) & ~square_bb(from);
    std::vector<std::pair<int, Bitboard>> before;
    for (Bitboard b = sliders; b;) {
        int s = pop_lsb(b);
        before.emplace_back(s, attacks_from(pos, s));
    }
    pos.make_move(m);
    std::optional<Motif> out;
    for (auto [s, att_before] : before) {
        if (pos.piece_on(s) == NO_PIECE) continue;
        Bitboard gained = attacks_from(pos, s) & ~att_before & pos.occupancy(them);
        for (Bitboard g = gained; g;) {
            int t = pop_lsb(g);
            if (!(attacks::BETWEEN[s][t] & square_bb(from))) continue;
            Piece v = pos.piece_on(t);
            bool valuable = type_of(v) == KING || value_of(v) >= PIECE_VALUE[ROOK] ||
                            value_of(v) > value_of(pos.piece_on(s)) ||
                            (type_of(v) != PAWN && !defended(pos, t, them));
            if (valuable) {
                out = Motif{"discovered_attack", {s, t, from}};
                break;
            }
        }
        if (out) break;
    }
    pos.unmake_move();
    return out;
}

std::vector<Motif> pins_and_skewers(const Position& pos, Color by) {
    std::vector<Motif> out;
    const Color them = ~by;
    const Bitboard occ = pos.occupancy();
    for (PieceType pt : {BISHOP, ROOK, QUEEN}) {
        for (Bitboard b = pos.pieces(by, pt); b;) {
            int s = pop_lsb(b);
            Bitboard att = attacks::piece(pt, s, occ);
            for (Bitboard fronts = att & pos.occupancy(them); fronts;) {
                int x = pop_lsb(fronts);
                // What becomes visible along the same line once x is removed.
                Bitboard behind = attacks::piece(pt, s, occ ^ square_bb(x)) & ~att & attacks::LINE[s][x] &
                                  pos.occupancy(them);
                if (!behind) continue;
                int y = lsb(behind);
                Piece fx = pos.piece_on(x), fy = pos.piece_on(y);
                const int vs = value_of(pos.piece_on(s));
                if (type_of(fx) != KING && (type_of(fy) == KING || value_of(fy) > value_of(fx)) &&
                    (type_of(fy) == KING || value_of(fy) > vs || !defended(pos, y, them)))
                    out.push_back({"pin", {s, x, y}});
                else if ((type_of(fx) == KING || value_of(fx) > value_of(fy)) && type_of(fy) != PAWN &&
                         (value_of(fy) >= vs || !defended(pos, y, them)))
                    out.push_back({"skewer", {s, x, y}});
            }
        }
    }
    return out;
}

std::optional<Motif> new_pin_or_skewer(Position& pos, Move m) {
    const Color us = pos.side_to_move();
    auto before = pins_and_skewers(pos, us);
    pos.make_move(m);
    auto after = pins_and_skewers(pos, us);
    std::optional<Motif> out;
    for (const auto& a : after) {
        // A pin is "new" if the same front/back pair was not already pinned.
        bool existed = std::any_of(before.begin(), before.end(), [&](const Motif& b) {
            return b.squares[1] == a.squares[1] && b.squares[2] == a.squares[2];
        });
        // Ignore pins the opponent can immediately break by taking the slider for free.
        if (!existed && see_square_threat(pos, a.squares[0]) == 0) {
            out = a;
            break;
        }
    }
    pos.unmake_move();
    return out;
}

std::vector<Motif> hanging_pieces(const Position& pos, Color c, int threshold) {
    std::vector<std::pair<int, int>> found;  // (loss, square)
    for (Bitboard b = pos.occupancy(c) & ~pos.pieces(c, KING); b;) {
        int sq = pop_lsb(b);
        int loss = see_square_threat(pos, sq);
        if (loss >= threshold) found.emplace_back(loss, sq);
    }
    std::sort(found.rbegin(), found.rend());
    std::vector<Motif> out;
    for (auto [loss, sq] : found) out.push_back({"hanging_piece", {sq}});
    return out;
}

std::optional<Motif> back_rank_weakness(const Position& pos, Color c) {
    const int k = pos.king_square(c);
    if (rank_of(relative_square(c, k)) != 0) return std::nullopt;
    if (!(pos.pieces(~c, ROOK) | pos.pieces(~c, QUEEN))) return std::nullopt;
    const Bitboard second = c == WHITE ? RANK_2 : RANK_7;
    for (Bitboard f = attacks::king(k) & second; f;) {
        int sq = pop_lsb(f);
        bool blocked = pos.occupancy(c) & square_bb(sq);
        if (!blocked && !pos.is_attacked(sq, ~c)) return std::nullopt;  // a flight square exists
    }
    return Motif{"back_rank", {k}};
}

}  // namespace coach
