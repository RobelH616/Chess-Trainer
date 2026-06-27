#include "coach/movegen.h"

namespace coach {

bool MoveList::contains(Move m) const {
    for (Move x : *this)
        if (x == m) return true;
    return false;
}

namespace {

void add_promotions(MoveList& list, int from, int to, bool capture) {
    int base = capture ? PROMO_CAPTURE_N : PROMO_N;
    for (int k = 3; k >= 0; --k) list.push(Move(from, to, base + k));  // queen first
}

void gen_pawns(const Position& pos, MoveList& list, GenType type) {
    const Color us = pos.side_to_move(), them = ~us;
    const Bitboard empty = ~pos.occupancy();
    const Bitboard enemies = pos.occupancy(them);
    const Bitboard pawns = pos.pieces(us, PAWN);
    const Bitboard promo_rank_from = us == WHITE ? RANK_7 : RANK_2;
    const Bitboard double_rank_mid = us == WHITE ? RANK_3 : RANK_6;
    const int up = us == WHITE ? 8 : -8;
    auto shift_up = [us](Bitboard b) { return us == WHITE ? b << 8 : b >> 8; };

    const Bitboard normal = pawns & ~promo_rank_from;
    const Bitboard promoting = pawns & promo_rank_from;
    const bool noisy = type != GEN_QUIET, quiet = type != GEN_NOISY;

    if (quiet) {
        Bitboard single = shift_up(normal) & empty;
        Bitboard dbl = shift_up(single & double_rank_mid) & empty;
        while (single) {
            int to = pop_lsb(single);
            list.push(Move(to - up, to, QUIET));
        }
        while (dbl) {
            int to = pop_lsb(dbl);
            list.push(Move(to - 2 * up, to, DOUBLE_PUSH));
        }
    }
    if (noisy) {
        for (Bitboard b = normal; b;) {
            int from = pop_lsb(b);
            for (Bitboard t = attacks::pawn(us, from) & enemies; t;)
                list.push(Move(from, pop_lsb(t), CAPTURE));
        }
        for (Bitboard b = promoting; b;) {
            int from = pop_lsb(b);
            if (empty & square_bb(from + up)) add_promotions(list, from, from + up, false);
            for (Bitboard t = attacks::pawn(us, from) & enemies; t;)
                add_promotions(list, from, pop_lsb(t), true);
        }
        if (pos.ep_square() != NO_SQUARE) {
            for (Bitboard b = attacks::pawn(them, pos.ep_square()) & pawns; b;)
                list.push(Move(pop_lsb(b), pos.ep_square(), EP_CAPTURE));
        }
    }
}

void gen_castling(const Position& pos, MoveList& list) {
    const Color us = pos.side_to_move(), them = ~us;
    const int rights = pos.castling_rights();
    const Bitboard occ = pos.occupancy();
    const int k = relative_square(us, E1);
    const int oo = us == WHITE ? WHITE_OO : BLACK_OO;
    const int ooo = us == WHITE ? WHITE_OOO : BLACK_OOO;
    if (!(rights & (oo | ooo)) || pos.is_attacked(k, them)) return;
    // The king may not pass through an attacked square; the destination is
    // checked by the general legality filter.
    if ((rights & oo) && !(occ & (square_bb(k + 1) | square_bb(k + 2))) && !pos.is_attacked(k + 1, them))
        list.push(Move(k, k + 2, KING_CASTLE));
    if ((rights & ooo) && !(occ & (square_bb(k - 1) | square_bb(k - 2) | square_bb(k - 3))) &&
        !pos.is_attacked(k - 1, them))
        list.push(Move(k, k - 2, QUEEN_CASTLE));
}

}  // namespace

void generate_pseudo(const Position& pos, MoveList& list, GenType type) {
    const Color us = pos.side_to_move();
    const Bitboard occ = pos.occupancy();
    const Bitboard own = pos.occupancy(us), enemies = pos.occupancy(~us);
    Bitboard targets = 0;
    if (type != GEN_QUIET) targets |= enemies;
    if (type != GEN_NOISY) targets |= ~occ;

    gen_pawns(pos, list, type);
    for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN, KING}) {
        for (Bitboard b = pos.pieces(us, pt); b;) {
            int from = pop_lsb(b);
            for (Bitboard t = attacks::piece(pt, from, occ) & targets & ~own; t;) {
                int to = pop_lsb(t);
                list.push(Move(from, to, (enemies & square_bb(to)) ? CAPTURE : QUIET));
            }
        }
    }
    if (type != GEN_NOISY) gen_castling(pos, list);
}

bool is_legal(Position& pos, Move m) {
    const Color us = pos.side_to_move();
    pos.make_move(m);
    bool ok = !pos.is_attacked(pos.king_square(us), ~us);
    pos.unmake_move();
    return ok;
}

void generate_legal(Position& pos, MoveList& list, GenType type) {
    MoveList pseudo;
    generate_pseudo(pos, pseudo, type);
    list.size = 0;
    for (Move m : pseudo)
        if (is_legal(pos, m)) list.push(m);
}

bool is_pseudo_legal(const Position& pos, Move m) {
    if (m.is_null()) return false;
    Piece p = pos.piece_on(m.from());
    if (p == NO_PIECE || color_of(p) != pos.side_to_move()) return false;
    // Cheap and obviously correct: regenerate this piece's moves. Only called
    // for hash/killer moves, a handful of times per node.
    MoveList list;
    generate_pseudo(pos, list, GEN_ALL);
    return list.contains(m);
}

Move parse_uci_move(Position& pos, const std::string& s) {
    MoveList list;
    generate_legal(pos, list);
    for (Move m : list)
        if (move_to_uci(m) == s) return m;
    return Move::none();
}

}  // namespace coach
