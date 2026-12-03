#include "board.h"
#include "eval_v13.h"
#include <sstream>
#include <algorithm>

namespace Destroyer {

void Board::clear() {
    std::memset(by_type, 0, sizeof(by_type));
    std::memset(by_color, 0, sizeof(by_color));
    occ = 0;
    std::memset(mailbox, 0, sizeof(mailbox));
    stm = WHITE;
    castling = 0;
    ep_sq = SQ_NONE;
    halfmove = 0;
    fullmove = 1;
    key = 0;
    pawn_key = 0;
    minor_key = 0;
    non_pawn_key[0] = 0;
    non_pawn_key[1] = 0;
    psqt_score = 0;
    phase = 0;
    game_ply = 0;
}

void Board::set_fen(const std::string& fen) {
    clear();
    std::istringstream iss(fen);
    std::string board_str, stm_str, cast_str, ep_str;
    iss >> board_str >> stm_str >> cast_str >> ep_str;
    int hm = 0, fm = 1;
    if (iss >> hm) halfmove = static_cast<U8>(hm);
    if (iss >> fm) fullmove = static_cast<U16>(fm);

    int r = 7, f = 0;
    for (char ch : board_str) {
        if (ch == '/') {
            --r;
            f = 0;
        } else if (ch >= '1' && ch <= '8') {
            f += ch - '0';
        } else {
            Piece p = NO_PIECE;
            switch (ch) {
                case 'P': p = W_PAWN; break;
                case 'N': p = W_KNIGHT; break;
                case 'B': p = W_BISHOP; break;
                case 'R': p = W_ROOK; break;
                case 'Q': p = W_QUEEN; break;
                case 'K': p = W_KING; break;
                case 'p': p = B_PAWN; break;
                case 'n': p = B_KNIGHT; break;
                case 'b': p = B_BISHOP; break;
                case 'r': p = B_ROOK; break;
                case 'q': p = B_QUEEN; break;
                case 'k': p = B_KING; break;
                default: break;
            }
            if (p != NO_PIECE) {
                put_piece(p, make_sq(f, r));
                ++f;
            }
        }
    }

    stm = (stm_str == "b") ? BLACK : WHITE;
    if (stm == BLACK) key ^= Zobrist::Side;

    for (char ch : cast_str) {
        if (ch == 'K') castling |= WK_CASTLE;
        else if (ch == 'Q') castling |= WQ_CASTLE;
        else if (ch == 'k') castling |= BK_CASTLE;
        else if (ch == 'q') castling |= BQ_CASTLE;
    }
    key ^= Zobrist::Castling[castling];

    if (ep_str != "-" && ep_str.size() >= 2) {
        int ef = ep_str[0] - 'a';
        int er = ep_str[1] - '1';
        ep_sq = static_cast<U8>(make_sq(ef, er));
        key ^= Zobrist::EnPassant[ef];
    } else {
        ep_sq = SQ_NONE;
    }
}

std::string Board::to_fen() const {
    static constexpr char PCHAR[16] = {
        '.','P','N','B','R','Q','K','.','.','p','n','b','r','q','k','.'
    };
    std::string s;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = mailbox[make_sq(f, r)];
            if (p == NO_PIECE) {
                ++empty;
            } else {
                if (empty) { s += char('0' + empty); empty = 0; }
                s += PCHAR[p];
            }
        }
        if (empty) s += char('0' + empty);
        if (r > 0) s += '/';
    }
    s += (stm == WHITE) ? " w " : " b ";
    if (!castling) s += '-';
    else {
        if (castling & WK_CASTLE) s += 'K';
        if (castling & WQ_CASTLE) s += 'Q';
        if (castling & BK_CASTLE) s += 'k';
        if (castling & BQ_CASTLE) s += 'q';
    }
    s += ' ';
    if (ep_sq == SQ_NONE) s += '-';
    else {
        s += char('a' + file_of(ep_sq));
        s += char('1' + rank_of(ep_sq));
    }
    s += ' ' + std::to_string(halfmove) + ' ' + std::to_string(fullmove);
    return s;
}

static constexpr U8 CASTLING_MASK[64] = {
    13, 15, 15, 15, 12, 15, 15, 14,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
     7, 15, 15, 15,  3, 15, 15, 11
};

bool Board::make_move_fast(Move m, bool in_chk, U64 pinned) {
    UndoInfo& u = undo_stack[game_ply];
    u.key             = key;
    u.pawn_key        = pawn_key;
    u.minor_key       = minor_key;
    u.non_pawn_key[0] = non_pawn_key[0];
    u.non_pawn_key[1] = non_pawn_key[1];
    u.psqt_score      = psqt_score;
    u.phase           = phase;
    u.castling        = castling;
    u.ep_sq           = ep_sq;
    u.halfmove        = halfmove;
    key_history[game_ply] = key;
    ++game_ply;

    const int from = move_from(m);
    const int to   = move_to(m);
    const MoveFlag flag = move_flag(m);
    const Color us = stm;
    const Color them = ~us;

    Piece moved = mailbox[from];
    Piece captured = mailbox[to];
    u.captured = captured;

    if (ep_sq != SQ_NONE) {
        key ^= Zobrist::EnPassant[file_of(ep_sq)];
        ep_sq = SQ_NONE;
    }

    halfmove = (type_of(moved) == PAWN || captured != NO_PIECE) ? 0 : (halfmove + 1);

    if (LIKELY(flag == MF_NORMAL)) {
        if (captured != NO_PIECE) remove_piece(captured, to);
        move_piece(moved, from, to);
        if (type_of(moved) == PAWN && ((from ^ to) == 16)) {
            int ep = (from + to) >> 1;
            if (Attacks::PawnAttacks[us][ep] & pieces(them, PAWN)) {
                ep_sq = static_cast<U8>(ep);
                key ^= Zobrist::EnPassant[file_of(ep_sq)];
            }
        }
    } else if (flag == MF_PROMO) {
        if (captured != NO_PIECE) remove_piece(captured, to);
        remove_piece(moved, from);
        put_piece(make_piece(us, move_promo(m)), to);
    } else if (flag == MF_ENPASSANT) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        u.captured = mailbox[cap_sq];
        remove_piece(u.captured, cap_sq);
        move_piece(moved, from, to);
    } else { // MF_CASTLE
        move_piece(moved, from, to);
        if (to == SQ_G1)      move_piece(W_ROOK, SQ_H1, SQ_F1);
        else if (to == SQ_C1) move_piece(W_ROOK, SQ_A1, SQ_D1);
        else if (to == SQ_G8) move_piece(B_ROOK, SQ_H8, SQ_F8);
        else if (to == SQ_C8) move_piece(B_ROOK, SQ_A8, SQ_D8);
    }

    if (castling) {
        U8 new_castling = castling & CASTLING_MASK[from] & CASTLING_MASK[to];
        if (new_castling != castling) {
            key ^= Zobrist::Castling[castling] ^ Zobrist::Castling[new_castling];
            castling = new_castling;
        }
    }

    stm = them;
    key ^= Zobrist::Side;

    if (in_chk || type_of(moved) == KING || flag == MF_ENPASSANT || (pinned & (1ULL << from))) {
        if (is_sq_attacked(king_sq(us), them)) {
            unmake_move(m);
            return false;
        }
    }
    return true;
}

void Board::make_move_legal(Move m) {
    UndoInfo& u = undo_stack[game_ply];
    u.key             = key;
    u.pawn_key        = pawn_key;
    u.minor_key       = minor_key;
    u.non_pawn_key[0] = non_pawn_key[0];
    u.non_pawn_key[1] = non_pawn_key[1];
    u.psqt_score      = psqt_score;
    u.phase           = phase;
    u.castling        = castling;
    u.ep_sq           = ep_sq;
    u.halfmove        = halfmove;
    key_history[game_ply] = key;
    ++game_ply;

    const int from = move_from(m);
    const int to   = move_to(m);
    const MoveFlag flag = move_flag(m);
    const Color us = stm;
    const Color them = ~us;

    Piece moved = mailbox[from];
    Piece captured = mailbox[to];
    u.captured = captured;

    if (ep_sq != SQ_NONE) {
        key ^= Zobrist::EnPassant[file_of(ep_sq)];
        ep_sq = SQ_NONE;
    }

    halfmove = (type_of(moved) == PAWN || captured != NO_PIECE) ? 0 : (halfmove + 1);

    if (LIKELY(flag == MF_NORMAL)) {
        if (captured != NO_PIECE) remove_piece(captured, to);
        move_piece(moved, from, to);
        if (type_of(moved) == PAWN && ((from ^ to) == 16)) {
            int ep = (from + to) >> 1;
            if (Attacks::PawnAttacks[us][ep] & pieces(them, PAWN)) {
                ep_sq = static_cast<U8>(ep);
                key ^= Zobrist::EnPassant[file_of(ep_sq)];
            }
        }
    } else if (flag == MF_PROMO) {
        if (captured != NO_PIECE) remove_piece(captured, to);
        remove_piece(moved, from);
        put_piece(make_piece(us, move_promo(m)), to);
    } else if (flag == MF_ENPASSANT) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        u.captured = mailbox[cap_sq];
        remove_piece(u.captured, cap_sq);
        move_piece(moved, from, to);
    } else {
        move_piece(moved, from, to);
        if (to == SQ_G1)      move_piece(W_ROOK, SQ_H1, SQ_F1);
        else if (to == SQ_C1) move_piece(W_ROOK, SQ_A1, SQ_D1);
        else if (to == SQ_G8) move_piece(B_ROOK, SQ_H8, SQ_F8);
        else if (to == SQ_C8) move_piece(B_ROOK, SQ_A8, SQ_D8);
    }

    if (castling) {
        U8 new_castling = castling & CASTLING_MASK[from] & CASTLING_MASK[to];
        if (new_castling != castling) {
            key ^= Zobrist::Castling[castling] ^ Zobrist::Castling[new_castling];
            castling = new_castling;
        }
    }

    stm = them;
    key ^= Zobrist::Side;
}

bool Board::make_move(Move m) {
    return make_move_fast(m, true, ~0ULL);
}

void Board::unmake_move(Move m) {
    --game_ply;
    const UndoInfo& u = undo_stack[game_ply];

    const int from = move_from(m);
    const int to   = move_to(m);
    const MoveFlag flag = move_flag(m);

    stm = ~stm;
    const Color us = stm;

    if (LIKELY(flag == MF_NORMAL)) {
        unmake_move_piece(mailbox[to], to, from);
        if (u.captured != NO_PIECE) unmake_put_piece(u.captured, to);
    } else if (flag == MF_PROMO) {
        unmake_remove_piece(mailbox[to], to);
        unmake_put_piece(make_piece(us, PAWN), from);
        if (u.captured != NO_PIECE) unmake_put_piece(u.captured, to);
    } else if (flag == MF_ENPASSANT) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        unmake_move_piece(mailbox[to], to, from);
        unmake_put_piece(u.captured, cap_sq);
    } else { // MF_CASTLE
        unmake_move_piece(mailbox[to], to, from);
        if (to == SQ_G1)      unmake_move_piece(W_ROOK, SQ_F1, SQ_H1);
        else if (to == SQ_C1) unmake_move_piece(W_ROOK, SQ_D1, SQ_A1);
        else if (to == SQ_G8) unmake_move_piece(B_ROOK, SQ_F8, SQ_H8);
        else if (to == SQ_C8) unmake_move_piece(B_ROOK, SQ_D8, SQ_A8);
    }

    key             = u.key;
    pawn_key        = u.pawn_key;
    minor_key       = u.minor_key;
    non_pawn_key[0] = u.non_pawn_key[0];
    non_pawn_key[1] = u.non_pawn_key[1];
    psqt_score      = u.psqt_score;
    phase           = u.phase;
    castling        = u.castling;
    ep_sq           = u.ep_sq;
    halfmove        = u.halfmove;
}

void Board::make_null_move() {
    UndoInfo& u = undo_stack[game_ply];
    u.key      = key;
    u.ep_sq    = ep_sq;
    u.halfmove = halfmove;
    key_history[game_ply] = key;
    ++game_ply;

    if (ep_sq != SQ_NONE) {
        key ^= Zobrist::EnPassant[file_of(ep_sq)];
        ep_sq = SQ_NONE;
    }
    ++halfmove;
    stm = ~stm;
    key ^= Zobrist::Side;
}

void Board::unmake_null_move() {
    --game_ply;
    const UndoInfo& u = undo_stack[game_ply];
    stm      = ~stm;
    key      = u.key;
    ep_sq    = u.ep_sq;
    halfmove = u.halfmove;
}

// is_repetition() is now FORCE_INLINE in board.h with halfmove < 4 fast-path

bool Board::see_ge_slow(Move m, int threshold) const {
    int from = move_from(m);
    int to   = move_to(m);

    int swap = Eval::SEE_VALUE[type_of(mailbox[to])] - threshold;
    swap = Eval::SEE_VALUE[type_of(mailbox[from])] - swap;

    U64 occupied = occ ^ (1ULL << from) ^ (1ULL << to);
    Color side = ~stm;

    U64 bishops = by_type[BISHOP] | by_type[QUEEN];
    U64 rooks   = by_type[ROOK]   | by_type[QUEEN];

    U64 attackers =
        (Attacks::PawnAttacks[BLACK][to] & pieces(WHITE, PAWN)) |
        (Attacks::PawnAttacks[WHITE][to] & pieces(BLACK, PAWN)) |
        (Attacks::KnightAttacks[to] & by_type[KNIGHT]) |
        (Attacks::KingAttacks[to] & by_type[KING]) |
        (Attacks::bishop_attacks(to, occupied) & bishops) |
        (Attacks::rook_attacks(to, occupied) & rooks);
    attackers &= occupied;

    int res = 1;
    while (true) {
        U64 my_att = attackers & by_color[side];
        if (!my_att) break;

        res ^= 1;
        int pt = PAWN;
        U64 bb = 0;
        for (; pt <= KING; ++pt) {
            bb = my_att & by_type[pt];
            if (bb) break;
        }
        if (pt > KING) break;

        occupied ^= (bb & (0ULL - bb));
        if ((pt == PAWN || pt == BISHOP || pt == QUEEN) && (Attacks::BishopEmpty[to] & bishops & occupied))
            attackers |= Attacks::bishop_attacks(to, occupied) & bishops;
        if ((pt == ROOK || pt == QUEEN) && (Attacks::RookEmpty[to] & rooks & occupied))
            attackers |= Attacks::rook_attacks(to, occupied) & rooks;
        attackers &= occupied;

        swap = Eval::SEE_VALUE[pt] - swap;
        if (swap < res) break;
        side = ~side;
    }
    return res != 0;
}

bool Board::is_pseudo_legal(Move m) const {
    if (m == MOVE_NONE) return false;
    const int from = move_from(m);
    const int to   = move_to(m);
    const Piece p  = mailbox[from];
    if (p == NO_PIECE || color_of(p) != stm) return false;

    const Piece cap = mailbox[to];
    if (cap != NO_PIECE && color_of(cap) == stm) return false;
    if (is_capture(m) && move_flag(m) != MF_ENPASSANT && cap == NO_PIECE) return false;
    if (!is_capture(m) && cap != NO_PIECE) return false;

    const PieceType pt = type_of(p);
    const MoveFlag flag = move_flag(m);

    if (flag == MF_CASTLE) {
        if (pt != KING) return false;
        if (stm == WHITE) {
            if (to == SQ_G1) return (castling & WK_CASTLE) && !(occ & ((1ULL << SQ_F1) | (1ULL << SQ_G1))) && !is_sq_attacked(SQ_E1, BLACK) && !is_sq_attacked(SQ_F1, BLACK);
            if (to == SQ_C1) return (castling & WQ_CASTLE) && !(occ & ((1ULL << SQ_B1) | (1ULL << SQ_C1) | (1ULL << SQ_D1))) && !is_sq_attacked(SQ_E1, BLACK) && !is_sq_attacked(SQ_D1, BLACK);
        } else {
            if (to == SQ_G8) return (castling & BK_CASTLE) && !(occ & ((1ULL << SQ_F8) | (1ULL << SQ_G8))) && !is_sq_attacked(SQ_E8, WHITE) && !is_sq_attacked(SQ_F8, WHITE);
            if (to == SQ_C8) return (castling & BQ_CASTLE) && !(occ & ((1ULL << SQ_B8) | (1ULL << SQ_C8) | (1ULL << SQ_D8))) && !is_sq_attacked(SQ_E8, WHITE) && !is_sq_attacked(SQ_D8, WHITE);
        }
        return false;
    }

    if (flag == MF_ENPASSANT) {
        return pt == PAWN && to == ep_sq && (Attacks::PawnAttacks[stm][from] & (1ULL << to));
    }

    if (pt == PAWN) {
        if (flag == MF_PROMO) {
            if (relative_rank(stm, from) != 6) return false;
        } else {
            if (relative_rank(stm, from) == 6) return false;
        }
        int push = (stm == WHITE) ? 8 : -8;
        if (cap != NO_PIECE) {
            return (Attacks::PawnAttacks[stm][from] & (1ULL << to)) != 0;
        }
        if (to == from + push) return true;
        if (to == from + 2 * push && relative_rank(stm, from) == 1 && mailbox[from + push] == NO_PIECE) return true;
        return false;
    }

    if (flag == MF_PROMO) return false;

    switch (pt) {
        case KNIGHT: return (Attacks::KnightAttacks[from] & (1ULL << to)) != 0;
        case BISHOP: return (Attacks::BishopEmpty[from] & (1ULL << to)) && !(Attacks::BetweenBB[from][to] & occ);
        case ROOK:   return (Attacks::RookEmpty[from]   & (1ULL << to)) && !(Attacks::BetweenBB[from][to] & occ);
        case QUEEN:  return ((Attacks::BishopEmpty[from] | Attacks::RookEmpty[from]) & (1ULL << to)) && !(Attacks::BetweenBB[from][to] & occ);
        case KING:   return (Attacks::KingAttacks[from] & (1ULL << to)) != 0;
        default:     return false;
    }
}

void Board::init_check_info(CheckInfo& ci) const {
    const Color us = stm;
    const Color them = ~us;
    const int eksq = king_sq(them);
    ci.eksq = eksq;
    ci.check_sq[PAWN]   = Attacks::PawnAttacks[them][eksq];
    ci.check_sq[KNIGHT] = Attacks::KnightAttacks[eksq];
    ci.check_sq[BISHOP] = Attacks::bishop_attacks(eksq, occ);
    ci.check_sq[ROOK]   = Attacks::rook_attacks(eksq, occ);
    ci.check_sq[QUEEN]  = ci.check_sq[BISHOP] | ci.check_sq[ROOK];
    ci.check_sq[KING]   = 0ULL;

    U64 dc = 0;
    U64 snipers = ((Attacks::RookEmpty[eksq]   & (pieces(us, ROOK)   | pieces(us, QUEEN))) |
                   (Attacks::BishopEmpty[eksq] & (pieces(us, BISHOP) | pieces(us, QUEEN))));
    while (snipers) {
        int ssq = pop_lsb(snipers);
        U64 between = Attacks::BetweenBB[eksq][ssq] & occ;
        if (between && !(between & (between - 1))) {
            dc |= (between & by_color[us]);
        }
    }
    ci.dc_candidates = dc;
}

bool Board::gives_check(Move m, const CheckInfo& ci) const {
    const int from = move_from(m);
    const int to   = move_to(m);
    PieceType pt = type_of(mailbox[from]);
    if (is_promo(m)) pt = move_promo(m);

    // 1. Direct check (single bitwise AND!)
    if (ci.check_sq[pt] & (1ULL << to)) return true;

    // 2. Discovered check (only if 'from' is a dc_candidate and doesn't stay on the same line!)
    if ((ci.dc_candidates & (1ULL << from)) && !(Attacks::LineBB[from][ci.eksq] & (1ULL << to))) {
        return true;
    }

    // 3. Special moves (promotion, en-passant, castling) where 'from' may have blocked a ray
    const MoveFlag flag = move_flag(m);
    if (UNLIKELY(flag != MF_NORMAL)) {
        if (flag == MF_PROMO) {
            U64 new_occ = (occ ^ (1ULL << from)) | (1ULL << to);
            if ((pt == BISHOP || pt == QUEEN) && (Attacks::bishop_attacks(to, new_occ) & (1ULL << ci.eksq))) return true;
            if ((pt == ROOK   || pt == QUEEN) && (Attacks::rook_attacks(to, new_occ)   & (1ULL << ci.eksq))) return true;
        } else if (flag == MF_ENPASSANT) {
            int cap_sq = (stm == WHITE) ? (to - 8) : (to + 8);
            U64 new_occ = (occ ^ (1ULL << from) ^ (1ULL << cap_sq)) | (1ULL << to);
            if ((Attacks::bishop_attacks(ci.eksq, new_occ) & (pieces(stm, BISHOP) | pieces(stm, QUEEN))) ||
                (Attacks::rook_attacks(ci.eksq, new_occ)   & (pieces(stm, ROOK)   | pieces(stm, QUEEN)))) {
                return true;
            }
        } else if (flag == MF_CASTLE) {
            int rfrom = (to == SQ_G1) ? SQ_H1 : (to == SQ_C1) ? SQ_A1 : (to == SQ_G8) ? SQ_H8 : SQ_A8;
            int rto   = (to == SQ_G1) ? SQ_F1 : (to == SQ_C1) ? SQ_D1 : (to == SQ_G8) ? SQ_F8 : SQ_D8;
            U64 new_occ = (occ ^ (1ULL << from) ^ (1ULL << rfrom)) | (1ULL << to) | (1ULL << rto);
            if (Attacks::rook_attacks(rto, new_occ) & (1ULL << ci.eksq)) return true;
        }
    }
    return false;
}

bool Board::gives_check(Move m) const {
    CheckInfo ci;
    init_check_info(ci);
    return gives_check(m, ci);
}

static FORCE_INLINE int chebyshev_dist(int s1, int s2) {
    return Attacks::ChebyshevDist[s1][s2];
}

int Board::evaluate(PawnTable& pt_cache, int alpha, int beta, bool* was_lazy) const {
    return EvalV13::evaluate_v13<false>(*this, pt_cache, alpha, beta, was_lazy);
}

int Board::evaluate_fast(PawnTable& pt_cache) const {
    return EvalV13::evaluate_v13<false>(*this, pt_cache);
}

int Board::evaluate() const {
    PawnTable dummy;
    return evaluate(dummy);
}

} // namespace Destroyer
