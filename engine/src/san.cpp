#include "coach/san.h"

#include <cctype>

#include "coach/movegen.h"

namespace coach {

namespace {
constexpr const char* PIECE_LETTERS = "PNBRQK";

std::string strip_decorations(std::string s) {
    // Drop check/mate marks, annotations (!?), and "e.p.".
    auto pos = s.find("e.p.");
    if (pos != std::string::npos) s.erase(pos);
    while (!s.empty() && (s.back() == '+' || s.back() == '#' || s.back() == '!' || s.back() == '?' || s.back() == ' '))
        s.pop_back();
    for (auto& c : s)
        if (c == '0') c = 'O';  // 0-0 → O-O
    return s;
}
}  // namespace

std::string to_san(Position& pos, Move m) {
    std::string out;
    const Piece p = pos.piece_on(m.from());
    const PieceType pt = type_of(p);
    if (m.flags() == KING_CASTLE) out = "O-O";
    else if (m.flags() == QUEEN_CASTLE) out = "O-O-O";
    else {
        if (pt == PAWN) {
            if (m.is_capture()) out += char('a' + file_of(m.from()));
        } else {
            out += PIECE_LETTERS[pt];
            // Disambiguate against other same-type pieces that can reach `to`.
            MoveList list;
            generate_legal(pos, list);
            bool clash = false, same_file = false, same_rank = false;
            for (Move o : list) {
                if (o == m || o.to() != m.to() || o.from() == m.from()) continue;
                if (pos.piece_on(o.from()) != p) continue;
                clash = true;
                if (file_of(o.from()) == file_of(m.from())) same_file = true;
                if (rank_of(o.from()) == rank_of(m.from())) same_rank = true;
            }
            if (clash) {
                if (!same_file) out += char('a' + file_of(m.from()));
                else if (!same_rank) out += char('1' + rank_of(m.from()));
                else out += square_name(m.from());
            }
        }
        if (m.is_capture()) out += 'x';
        out += square_name(m.to());
        if (m.is_promotion()) {
            out += '=';
            out += PIECE_LETTERS[m.promotion_type()];
        }
    }
    pos.make_move(m);
    if (pos.in_check()) {
        MoveList replies;
        generate_legal(pos, replies);
        out += replies.size == 0 ? '#' : '+';
    }
    pos.unmake_move();
    return out;
}

Move parse_san(Position& pos, const std::string& raw) {
    const std::string san = strip_decorations(raw);
    MoveList list;
    generate_legal(pos, list);
    // Exact match against our own SAN first, then a tolerant match without
    // check marks / with over-disambiguation (e.g. "Ngf3" when "Nf3" suffices).
    for (Move m : list)
        if (strip_decorations(to_san(pos, m)) == san) return m;
    if (san.size() < 2) return Move::none();
    // Tolerant path: parse piece, optional from-file/rank, target, promotion.
    std::string s = san;
    PieceType promo = NO_PIECE_TYPE;
    auto eq = s.find('=');
    if (eq != std::string::npos && eq + 1 < s.size()) {
        const char* f = std::char_traits<char>::find(PIECE_LETTERS, 6, s[eq + 1]);
        if (f) promo = PieceType(f - PIECE_LETTERS);
        s.erase(eq);
    } else if (s.size() >= 3 && std::string("NBRQ").find(s.back()) != std::string::npos &&
               s[s.size() - 2] >= '1' && s[s.size() - 2] <= '8') {
        promo = PieceType(std::char_traits<char>::find(PIECE_LETTERS, 6, s.back()) - PIECE_LETTERS);
        s.pop_back();
    }
    PieceType pt = PAWN;
    if (!s.empty() && std::isupper((unsigned char)s[0])) {
        const char* f = std::char_traits<char>::find(PIECE_LETTERS, 6, s[0]);
        if (!f) return Move::none();
        pt = PieceType(f - PIECE_LETTERS);
        s.erase(0, 1);
    }
    std::string clean;
    for (char c : s)
        if (c != 'x' && c != '-') clean += c;
    if (clean.size() < 2) return Move::none();
    int to = parse_square(clean.substr(clean.size() - 2));
    if (to == NO_SQUARE) return Move::none();
    std::string disamb = clean.substr(0, clean.size() - 2);
    Move found;
    int matches = 0;
    for (Move m : list) {
        if (m.to() != to || type_of(pos.piece_on(m.from())) != pt) continue;
        if (m.is_promotion() != (promo != NO_PIECE_TYPE)) continue;
        if (m.is_promotion() && m.promotion_type() != promo) continue;
        bool ok = true;
        for (char c : disamb) {
            if (c >= 'a' && c <= 'h' && file_of(m.from()) != c - 'a') ok = false;
            if (c >= '1' && c <= '8' && rank_of(m.from()) != c - '1') ok = false;
        }
        if (ok) found = m, ++matches;
    }
    return matches == 1 ? found : Move::none();
}

GameStatus game_status(Position& pos) {
    MoveList list;
    generate_legal(pos, list);
    if (list.size == 0) return pos.in_check() ? GameStatus::Checkmate : GameStatus::Stalemate;
    if (pos.is_fifty_move_draw()) return GameStatus::FiftyMove;
    if (pos.repetition_count() >= 3) return GameStatus::Threefold;
    if (pos.insufficient_material()) return GameStatus::Insufficient;
    return GameStatus::Ongoing;
}

const char* status_name(GameStatus s) {
    switch (s) {
        case GameStatus::Ongoing: return "ongoing";
        case GameStatus::Checkmate: return "checkmate";
        case GameStatus::Stalemate: return "stalemate";
        case GameStatus::FiftyMove: return "fifty_move";
        case GameStatus::Threefold: return "threefold";
        case GameStatus::Insufficient: return "insufficient";
    }
    return "?";
}

}  // namespace coach
