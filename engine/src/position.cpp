#include "coach/position.h"

#include <algorithm>
#include <cassert>
#include <mutex>
#include <sstream>

namespace coach {

namespace zobrist {
Key PIECE_SQUARE[12][64];
Key SIDE;
Key CASTLING[16];
Key EP_FILE[8];

void init() {
    static std::once_flag flag;
    std::call_once(flag, [] {
        uint64_t s = 0x2545F4914F6CDD1DULL;  // fixed seed: hashes are reproducible
        auto next = [&] {
            s ^= s >> 12;
            s ^= s << 25;
            s ^= s >> 27;
            return s * 2685821657736338717ULL;
        };
        for (auto& row : PIECE_SQUARE)
            for (auto& k : row) k = next();
        SIDE = next();
        for (auto& k : CASTLING) k = next();
        for (auto& k : EP_FILE) k = next();
    });
}
}  // namespace zobrist

namespace {
// Rights that survive a move touching each square (king/rook home squares clear rights).
int castle_mask(int s) {
    switch (s) {
        case A1: return ALL_CASTLING & ~WHITE_OOO;
        case H1: return ALL_CASTLING & ~WHITE_OO;
        case E1: return ALL_CASTLING & ~(WHITE_OO | WHITE_OOO);
        case A8: return ALL_CASTLING & ~BLACK_OOO;
        case H8: return ALL_CASTLING & ~BLACK_OO;
        case E8: return ALL_CASTLING & ~(BLACK_OO | BLACK_OOO);
        default: return ALL_CASTLING;
    }
}
constexpr const char* PIECE_CHARS = "PNBRQKpnbrqk";
}  // namespace

Position::Position() : Position(START_FEN) {}

Position::Position(const std::string& fen) {
    attacks::init();
    zobrist::init();
    clear();
    if (!set_fen(fen)) set_fen(START_FEN);
}

void Position::clear() {
    for (auto& b : pieces_) b = 0;
    occ_[0] = occ_[1] = 0;
    for (auto& p : board_) p = NO_PIECE;
    stm_ = WHITE;
    castling_ = 0;
    ep_ = NO_SQUARE;
    halfmove_ = 0;
    fullmove_ = 1;
    hash_ = 0;
    history_.clear();
}

void Position::put_piece(Piece p, int s) {
    pieces_[p] |= square_bb(s);
    occ_[color_of(p)] |= square_bb(s);
    board_[s] = p;
    hash_ ^= zobrist::PIECE_SQUARE[p][s];
}

void Position::remove_piece(int s) {
    Piece p = board_[s];
    pieces_[p] &= ~square_bb(s);
    occ_[color_of(p)] &= ~square_bb(s);
    board_[s] = NO_PIECE;
    hash_ ^= zobrist::PIECE_SQUARE[p][s];
}

void Position::move_piece(int from, int to) {
    Piece p = board_[from];
    Bitboard ft = square_bb(from) | square_bb(to);
    pieces_[p] ^= ft;
    occ_[color_of(p)] ^= ft;
    board_[from] = NO_PIECE;
    board_[to] = p;
    hash_ ^= zobrist::PIECE_SQUARE[p][from] ^ zobrist::PIECE_SQUARE[p][to];
}

bool Position::set_fen(const std::string& fen) {
    attacks::init();
    zobrist::init();
    Position saved = *this;
    clear();
    std::istringstream in(fen);
    std::string placement, side, castling = "-", ep = "-";
    int half = 0, full = 1;
    if (!(in >> placement >> side)) return *this = saved, false;
    in >> castling >> ep;
    if (!(in >> half)) half = 0;
    if (!(in >> full)) full = 1;

    int rank = 7, file = 0;
    for (char c : placement) {
        if (c == '/') {
            if (file != 8) return *this = saved, false;
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
        } else {
            const char* p = std::char_traits<char>::find(PIECE_CHARS, 12, c);
            if (!p || file > 7 || rank < 0) return *this = saved, false;
            put_piece(Piece(p - PIECE_CHARS), make_square(file, rank));
            ++file;
        }
        if (file > 8) return *this = saved, false;
    }
    if (rank != 0 || file != 8) return *this = saved, false;
    if (popcount(pieces_[W_KING]) != 1 || popcount(pieces_[B_KING]) != 1) return *this = saved, false;

    if (side == "w") stm_ = WHITE;
    else if (side == "b") stm_ = BLACK;
    else return *this = saved, false;

    for (char c : castling) {
        switch (c) {
            case 'K': castling_ |= WHITE_OO; break;
            case 'Q': castling_ |= WHITE_OOO; break;
            case 'k': castling_ |= BLACK_OO; break;
            case 'q': castling_ |= BLACK_OOO; break;
            case '-': break;
            default: return *this = saved, false;
        }
    }
    // Drop rights the placement contradicts, so hashes of equal positions match.
    if (board_[E1] != W_KING) castling_ &= ~(WHITE_OO | WHITE_OOO);
    if (board_[H1] != W_ROOK) castling_ &= ~WHITE_OO;
    if (board_[A1] != W_ROOK) castling_ &= ~WHITE_OOO;
    if (board_[E8] != B_KING) castling_ &= ~(BLACK_OO | BLACK_OOO);
    if (board_[H8] != B_ROOK) castling_ &= ~BLACK_OO;
    if (board_[A8] != B_ROOK) castling_ &= ~BLACK_OOO;

    ep_ = ep == "-" ? NO_SQUARE : parse_square(ep);
    if (ep != "-" && ep_ == NO_SQUARE) return *this = saved, false;
    halfmove_ = half;
    fullmove_ = full < 1 ? 1 : full;

    hash_ = compute_hash();
    return true;
}

std::string Position::fen() const {
    std::string out;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = board_[make_square(f, r)];
            if (p == NO_PIECE) {
                ++empty;
                continue;
            }
            if (empty) out += char('0' + empty), empty = 0;
            out += PIECE_CHARS[p];
        }
        if (empty) out += char('0' + empty);
        if (r) out += '/';
    }
    out += stm_ == WHITE ? " w " : " b ";
    std::string c;
    if (castling_ & WHITE_OO) c += 'K';
    if (castling_ & WHITE_OOO) c += 'Q';
    if (castling_ & BLACK_OO) c += 'k';
    if (castling_ & BLACK_OOO) c += 'q';
    out += c.empty() ? "-" : c;
    out += ' ' + (ep_ == NO_SQUARE ? std::string("-") : square_name(ep_));
    out += ' ' + std::to_string(halfmove_) + ' ' + std::to_string(fullmove_);
    return out;
}

Key Position::compute_hash() const {
    Key h = 0;
    for (int s = 0; s < 64; ++s)
        if (board_[s] != NO_PIECE) h ^= zobrist::PIECE_SQUARE[board_[s]][s];
    if (stm_ == BLACK) h ^= zobrist::SIDE;
    h ^= zobrist::CASTLING[castling_];
    if (ep_ != NO_SQUARE) h ^= zobrist::EP_FILE[file_of(ep_)];
    return h;
}

Bitboard Position::attackers_to(int s, Bitboard occ) const {
    return (attacks::pawn(BLACK, s) & pieces_[W_PAWN]) |
           (attacks::pawn(WHITE, s) & pieces_[B_PAWN]) |
           (attacks::knight(s) & pieces(KNIGHT)) |
           (attacks::bishop(s, occ) & (pieces(BISHOP) | pieces(QUEEN))) |
           (attacks::rook(s, occ) & (pieces(ROOK) | pieces(QUEEN))) |
           (attacks::king(s) & pieces(KING));
}

bool Position::is_attacked(int s, Color by) const {
    Bitboard occ = occupancy();
    return (attacks::pawn(~by, s) & pieces(by, PAWN)) ||
           (attacks::knight(s) & pieces(by, KNIGHT)) ||
           (attacks::king(s) & pieces(by, KING)) ||
           (attacks::bishop(s, occ) & (pieces(by, BISHOP) | pieces(by, QUEEN))) ||
           (attacks::rook(s, occ) & (pieces(by, ROOK) | pieces(by, QUEEN)));
}

Bitboard Position::checkers() const {
    return attackers_to(king_square(stm_), occupancy()) & occ_[~stm_];
}

void Position::make_move(Move m) {
    const int from = m.from(), to = m.to(), flags = m.flags();
    const Color us = stm_;
    history_.push_back({m, NO_PIECE, castling_, ep_, halfmove_, hash_});
    Undo& u = history_.back();

    if (ep_ != NO_SQUARE) hash_ ^= zobrist::EP_FILE[file_of(ep_)];
    ep_ = NO_SQUARE;
    ++halfmove_;

    if (m.is_capture()) {
        int cap_sq = flags == EP_CAPTURE ? to + (us == WHITE ? -8 : 8) : to;
        u.captured = board_[cap_sq];
        assert(u.captured != NO_PIECE);
        remove_piece(cap_sq);
        halfmove_ = 0;
    }

    move_piece(from, to);

    if (type_of(board_[to]) == PAWN) {
        halfmove_ = 0;
        if (flags == DOUBLE_PUSH) {
            ep_ = from + (us == WHITE ? 8 : -8);
            hash_ ^= zobrist::EP_FILE[file_of(ep_)];
        } else if (m.is_promotion()) {
            remove_piece(to);
            put_piece(make_piece(us, m.promotion_type()), to);
        }
    } else if (flags == KING_CASTLE) {
        move_piece(to + 1, to - 1);
    } else if (flags == QUEEN_CASTLE) {
        move_piece(to - 2, to + 1);
    }

    int new_castling = castling_ & castle_mask(from) & castle_mask(to);
    if (new_castling != castling_) {
        hash_ ^= zobrist::CASTLING[castling_] ^ zobrist::CASTLING[new_castling];
        castling_ = new_castling;
    }

    if (us == BLACK) ++fullmove_;
    stm_ = ~us;
    hash_ ^= zobrist::SIDE;
}

void Position::unmake_move() {
    assert(!history_.empty());
    const Undo u = history_.back();
    history_.pop_back();
    const Move m = u.move;
    const int from = m.from(), to = m.to(), flags = m.flags();

    stm_ = ~stm_;
    const Color us = stm_;
    if (us == BLACK) --fullmove_;

    if (m.is_promotion()) {
        remove_piece(to);
        put_piece(make_piece(us, PAWN), to);
    }
    if (flags == KING_CASTLE) move_piece(to - 1, to + 1);
    else if (flags == QUEEN_CASTLE) move_piece(to + 1, to - 2);

    move_piece(to, from);

    if (m.is_capture()) {
        int cap_sq = flags == EP_CAPTURE ? to + (us == WHITE ? -8 : 8) : to;
        put_piece(u.captured, cap_sq);
    }

    castling_ = u.castling;
    ep_ = u.ep;
    halfmove_ = u.halfmove;
    hash_ = u.hash;
}

void Position::make_null() {
    history_.push_back({Move::none(), NO_PIECE, castling_, ep_, halfmove_, hash_});
    if (ep_ != NO_SQUARE) hash_ ^= zobrist::EP_FILE[file_of(ep_)];
    ep_ = NO_SQUARE;
    halfmove_ = 0;  // repetition scans must not cross a null move
    stm_ = ~stm_;
    hash_ ^= zobrist::SIDE;
}

void Position::unmake_null() {
    const Undo u = history_.back();
    history_.pop_back();
    stm_ = ~stm_;
    ep_ = u.ep;
    halfmove_ = u.halfmove;
    hash_ = u.hash;
}

bool Position::is_repetition() const {
    const int n = int(history_.size());
    const int limit = std::max(0, n - halfmove_);
    for (int k = n - 4; k >= limit; k -= 2)
        if (history_[k].hash == hash_) return true;
    return false;
}

int Position::repetition_count() const {
    const int n = int(history_.size());
    const int limit = std::max(0, n - halfmove_);
    int count = 1;
    for (int k = n - 2; k >= limit; k -= 2)
        if (history_[k].hash == hash_) ++count;
    return count;
}

bool Position::insufficient_material() const {
    if (pieces(PAWN) | pieces(ROOK) | pieces(QUEEN)) return false;
    return popcount(pieces(KNIGHT) | pieces(BISHOP)) <= 1;
}

std::string Position::pretty() const {
    std::string out;
    for (int r = 7; r >= 0; --r) {
        out += char('1' + r);
        out += ' ';
        for (int f = 0; f < 8; ++f) {
            Piece p = board_[make_square(f, r)];
            out += p == NO_PIECE ? '.' : PIECE_CHARS[p];
            out += ' ';
        }
        out += '\n';
    }
    out += "  a b c d e f g h\n" + fen() + '\n';
    return out;
}

}  // namespace coach
