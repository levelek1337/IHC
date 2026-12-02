#pragma once

#include "board.h"

namespace Destroyer {

struct MoveList {
    Move moves[MAX_MOVES];
    int scores[MAX_MOVES];
    int count = 0;

    FORCE_INLINE void push(Move m) { moves[count++] = m; }
};

template<bool CAPTURES_ONLY>
inline void generate_moves(const Board& b, MoveList& list) {
    list.count = 0;
    const Color us = b.stm;
    const Color them = ~us;
    const U64 us_bb = b.by_color[us];
    const U64 them_bb = b.by_color[them];
    const U64 occ = b.occ;
    const U64 empty = ~occ;
    const U64 target_mask = CAPTURES_ONLY ? them_bb : ~us_bb;

    // Pawns
    U64 pawns = b.pieces(us, PAWN);
    if (us == WHITE) {
        U64 promo_pawns = pawns & Attacks::RANK_7;
        U64 norm_pawns  = pawns & ~Attacks::RANK_7;

        if constexpr (!CAPTURES_ONLY) {
            U64 push1 = (norm_pawns << 8) & empty;
            U64 push2 = ((push1 & Attacks::RANK_3) << 8) & empty;
            while (push1) { int to = pop_lsb(push1); list.push(make_move(to - 8, to)); }
            while (push2) { int to = pop_lsb(push2); list.push(make_move(to - 16, to)); }
        }

        // Promotions (quiet & capture)
        if (promo_pawns) {
            U64 pp = (promo_pawns << 8) & empty;
            while (pp) {
                int to = pop_lsb(pp);
                int from = to - 8;
                list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                if constexpr (!CAPTURES_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, ROOK, false));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                }
            }
            U64 pl = ((promo_pawns & ~Attacks::FILE_A) << 7) & them_bb;
            while (pl) {
                int to = pop_lsb(pl);
                int from = to - 7;
                list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                list.push(make_special(from, to, MF_PROMO, ROOK, true));
                list.push(make_special(from, to, MF_PROMO, BISHOP, true));
            }
            U64 pr = ((promo_pawns & ~Attacks::FILE_H) << 9) & them_bb;
            while (pr) {
                int to = pop_lsb(pr);
                int from = to - 9;
                list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                list.push(make_special(from, to, MF_PROMO, ROOK, true));
                list.push(make_special(from, to, MF_PROMO, BISHOP, true));
            }
        }

        // Normal pawn captures
        U64 cap_l = ((norm_pawns & ~Attacks::FILE_A) << 7) & them_bb;
        U64 cap_r = ((norm_pawns & ~Attacks::FILE_H) << 9) & them_bb;
        while (cap_l) { int to = pop_lsb(cap_l); list.push(make_capture(to - 7, to)); }
        while (cap_r) { int to = pop_lsb(cap_r); list.push(make_capture(to - 9, to)); }

        if (b.ep_sq != SQ_NONE) {
            U64 ep_att = Attacks::PawnAttacks[BLACK][b.ep_sq] & norm_pawns;
            while (ep_att) {
                int from = pop_lsb(ep_att);
                list.push(make_special(from, b.ep_sq, MF_ENPASSANT, KNIGHT, true));
            }
        }
    } else {
        U64 promo_pawns = pawns & Attacks::RANK_2;
        U64 norm_pawns  = pawns & ~Attacks::RANK_2;

        if constexpr (!CAPTURES_ONLY) {
            U64 push1 = (norm_pawns >> 8) & empty;
            U64 push2 = ((push1 & Attacks::RANK_6) >> 8) & empty;
            while (push1) { int to = pop_lsb(push1); list.push(make_move(to + 8, to)); }
            while (push2) { int to = pop_lsb(push2); list.push(make_move(to + 16, to)); }
        }

        if (promo_pawns) {
            U64 pp = (promo_pawns >> 8) & empty;
            while (pp) {
                int to = pop_lsb(pp);
                int from = to + 8;
                list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                if constexpr (!CAPTURES_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, ROOK, false));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                }
            }
            U64 pl = ((promo_pawns & ~Attacks::FILE_A) >> 9) & them_bb;
            while (pl) {
                int to = pop_lsb(pl);
                int from = to + 9;
                list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                list.push(make_special(from, to, MF_PROMO, ROOK, true));
                list.push(make_special(from, to, MF_PROMO, BISHOP, true));
            }
            U64 pr = ((promo_pawns & ~Attacks::FILE_H) >> 7) & them_bb;
            while (pr) {
                int to = pop_lsb(pr);
                int from = to + 7;
                list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                list.push(make_special(from, to, MF_PROMO, ROOK, true));
                list.push(make_special(from, to, MF_PROMO, BISHOP, true));
            }
        }

        U64 cap_l = ((norm_pawns & ~Attacks::FILE_A) >> 9) & them_bb;
        U64 cap_r = ((norm_pawns & ~Attacks::FILE_H) >> 7) & them_bb;
        while (cap_l) { int to = pop_lsb(cap_l); list.push(make_capture(to + 9, to)); }
        while (cap_r) { int to = pop_lsb(cap_r); list.push(make_capture(to + 7, to)); }

        if (b.ep_sq != SQ_NONE) {
            U64 ep_att = Attacks::PawnAttacks[WHITE][b.ep_sq] & norm_pawns;
            while (ep_att) {
                int from = pop_lsb(ep_att);
                list.push(make_special(from, b.ep_sq, MF_ENPASSANT, KNIGHT, true));
            }
        }
    }

    // Knights
    U64 knights = b.pieces(us, KNIGHT);
    while (knights) {
        int from = pop_lsb(knights);
        U64 att = Attacks::KnightAttacks[from] & target_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }

    // Bishops
    U64 bishops = b.pieces(us, BISHOP);
    while (bishops) {
        int from = pop_lsb(bishops);
        U64 att = Attacks::bishop_attacks(from, occ) & target_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }

    // Rooks
    U64 rooks = b.pieces(us, ROOK);
    while (rooks) {
        int from = pop_lsb(rooks);
        U64 att = Attacks::rook_attacks(from, occ) & target_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }

    // Queens
    U64 queens = b.pieces(us, QUEEN);
    while (queens) {
        int from = pop_lsb(queens);
        U64 att = Attacks::queen_attacks(from, occ) & target_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }

    // King
    int ksq = b.king_sq(us);
    U64 katt = Attacks::KingAttacks[ksq] & target_mask;
    while (katt) {
        int to = pop_lsb(katt);
        list.push((them_bb & (1ULL << to)) ? make_capture(ksq, to) : make_move(ksq, to));
    }

    // Castling
    if constexpr (!CAPTURES_ONLY) {
        if (b.castling) {
            if (us == WHITE) {
                if ((b.castling & WK_CASTLE) && !(occ & ((1ULL << SQ_F1) | (1ULL << SQ_G1)))) {
                    if (!b.is_sq_attacked(SQ_E1, BLACK) && !b.is_sq_attacked(SQ_F1, BLACK))
                        list.push(make_special(SQ_E1, SQ_G1, MF_CASTLE));
                }
                if ((b.castling & WQ_CASTLE) && !(occ & ((1ULL << SQ_B1) | (1ULL << SQ_C1) | (1ULL << SQ_D1)))) {
                    if (!b.is_sq_attacked(SQ_E1, BLACK) && !b.is_sq_attacked(SQ_D1, BLACK))
                        list.push(make_special(SQ_E1, SQ_C1, MF_CASTLE));
                }
            } else {
                if ((b.castling & BK_CASTLE) && !(occ & ((1ULL << SQ_F8) | (1ULL << SQ_G8)))) {
                    if (!b.is_sq_attacked(SQ_E8, WHITE) && !b.is_sq_attacked(SQ_F8, WHITE))
                        list.push(make_special(SQ_E8, SQ_G8, MF_CASTLE));
                }
                if ((b.castling & BQ_CASTLE) && !(occ & ((1ULL << SQ_B8) | (1ULL << SQ_C8) | (1ULL << SQ_D8)))) {
                    if (!b.is_sq_attacked(SQ_E8, WHITE) && !b.is_sq_attacked(SQ_D8, WHITE))
                        list.push(make_special(SQ_E8, SQ_C8, MF_CASTLE));
                }
            }
        }
    }
}

inline void generate_quiets(const Board& b, MoveList& list) {
    list.count = 0;
    const Color us = b.stm;
    const U64 occ = b.occ;
    const U64 empty = ~occ;

    // Quiet pawn pushes (exclude promotion rank)
    U64 pawns = b.pieces(us, PAWN);
    if (us == WHITE) {
        U64 norm_pawns = pawns & ~Attacks::RANK_7;
        U64 push1 = (norm_pawns << 8) & empty;
        U64 push2 = ((push1 & Attacks::RANK_3) << 8) & empty;
        while (push1) { int to = pop_lsb(push1); list.push(make_move(to - 8, to)); }
        while (push2) { int to = pop_lsb(push2); list.push(make_move(to - 16, to)); }
    } else {
        U64 norm_pawns = pawns & ~Attacks::RANK_2;
        U64 push1 = (norm_pawns >> 8) & empty;
        U64 push2 = ((push1 & Attacks::RANK_6) >> 8) & empty;
        while (push1) { int to = pop_lsb(push1); list.push(make_move(to + 8, to)); }
        while (push2) { int to = pop_lsb(push2); list.push(make_move(to + 16, to)); }
    }

    // Knights
    U64 knights = b.pieces(us, KNIGHT);
    while (knights) {
        int from = pop_lsb(knights);
        U64 att = Attacks::KnightAttacks[from] & empty;
        while (att) list.push(make_move(from, pop_lsb(att)));
    }

    // Bishops
    U64 bishops = b.pieces(us, BISHOP);
    while (bishops) {
        int from = pop_lsb(bishops);
        U64 att = Attacks::bishop_attacks(from, occ) & empty;
        while (att) list.push(make_move(from, pop_lsb(att)));
    }

    // Rooks
    U64 rooks = b.pieces(us, ROOK);
    while (rooks) {
        int from = pop_lsb(rooks);
        U64 att = Attacks::rook_attacks(from, occ) & empty;
        while (att) list.push(make_move(from, pop_lsb(att)));
    }

    // Queens
    U64 queens = b.pieces(us, QUEEN);
    while (queens) {
        int from = pop_lsb(queens);
        U64 att = Attacks::queen_attacks(from, occ) & empty;
        while (att) list.push(make_move(from, pop_lsb(att)));
    }

    // King
    int ksq = b.king_sq(us);
    U64 katt = Attacks::KingAttacks[ksq] & empty;
    while (katt) list.push(make_move(ksq, pop_lsb(katt)));

    // Castling
    if (b.castling) {
        if (us == WHITE) {
            if ((b.castling & WK_CASTLE) && !(occ & ((1ULL << SQ_F1) | (1ULL << SQ_G1)))) {
                if (!b.is_sq_attacked(SQ_E1, BLACK) && !b.is_sq_attacked(SQ_F1, BLACK))
                    list.push(make_special(SQ_E1, SQ_G1, MF_CASTLE));
            }
            if ((b.castling & WQ_CASTLE) && !(occ & ((1ULL << SQ_B1) | (1ULL << SQ_C1) | (1ULL << SQ_D1)))) {
                if (!b.is_sq_attacked(SQ_E1, BLACK) && !b.is_sq_attacked(SQ_D1, BLACK))
                    list.push(make_special(SQ_E1, SQ_C1, MF_CASTLE));
            }
        } else {
            if ((b.castling & BK_CASTLE) && !(occ & ((1ULL << SQ_F8) | (1ULL << SQ_G8)))) {
                if (!b.is_sq_attacked(SQ_E8, WHITE) && !b.is_sq_attacked(SQ_F8, WHITE))
                    list.push(make_special(SQ_E8, SQ_G8, MF_CASTLE));
            }
            if ((b.castling & BQ_CASTLE) && !(occ & ((1ULL << SQ_B8) | (1ULL << SQ_C8) | (1ULL << SQ_D8)))) {
                if (!b.is_sq_attacked(SQ_E8, WHITE) && !b.is_sq_attacked(SQ_D8, WHITE))
                    list.push(make_special(SQ_E8, SQ_C8, MF_CASTLE));
            }
        }
    }
}

} // namespace Destroyer
