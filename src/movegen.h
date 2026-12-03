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

struct LegalInfo {
    U64 checkers;
    U64 check_mask;
    U64 pinned;
    int num_checkers;
    bool computed = false;
};

FORCE_INLINE void init_legal_info(const Board& b, LegalInfo& li) {
    const Color us = b.stm;
    const int ksq = b.king_sq(us);
    li.checkers = b.attackers_to(ksq, ~us);
    li.num_checkers = popcount(li.checkers);
    li.check_mask = (li.num_checkers == 1)
        ? (li.checkers | Attacks::BetweenBB[ksq][lsb(li.checkers)])
        : ~0ULL;
    li.pinned = (li.num_checkers <= 1) ? b.compute_pinned(us) : 0ULL;
    li.computed = true;
}

template<bool CAPTURES_ONLY, bool QUIETS_ONLY = false>
inline void generate_legal_moves(const Board& b, MoveList& list, const LegalInfo* ext_li = nullptr) {
    list.count = 0;
    const Color us = b.stm;
    const Color them = ~us;
    const U64 us_bb = b.by_color[us];
    const U64 them_bb = b.by_color[them];
    const U64 occ = b.occ;
    const U64 empty = ~occ;
    const U64 target_mask = CAPTURES_ONLY ? them_bb : (QUIETS_ONLY ? empty : ~us_bb);
    const int ksq = b.king_sq(us);

    LegalInfo local_li;
    if (!ext_li) {
        init_legal_info(b, local_li);
        ext_li = &local_li;
    }
    const U64 checkers = ext_li->checkers;
    const int num_checkers = ext_li->num_checkers;

    // King moves (always legal-checked without own king in occ)
    const U64 occ_nk = occ ^ (1ULL << ksq);
    U64 katt = Attacks::KingAttacks[ksq] & target_mask;
    while (katt) {
        int to = pop_lsb(katt);
        if (!b.is_sq_attacked_occ(to, them, occ_nk)) {
            list.push((them_bb & (1ULL << to)) ? make_capture(ksq, to) : make_move(ksq, to));
        }
    }

    // Castling (only when not in check and quiets allowed)
    if constexpr (!CAPTURES_ONLY) {
        if (num_checkers == 0 && b.castling) {
            if (us == WHITE) {
                if ((b.castling & WK_CASTLE) && !(occ & ((1ULL << SQ_F1) | (1ULL << SQ_G1)))) {
                    if (!b.is_sq_attacked(SQ_F1, BLACK) && !b.is_sq_attacked(SQ_G1, BLACK))
                        list.push(make_special(SQ_E1, SQ_G1, MF_CASTLE));
                }
                if ((b.castling & WQ_CASTLE) && !(occ & ((1ULL << SQ_B1) | (1ULL << SQ_C1) | (1ULL << SQ_D1)))) {
                    if (!b.is_sq_attacked(SQ_D1, BLACK) && !b.is_sq_attacked(SQ_C1, BLACK))
                        list.push(make_special(SQ_E1, SQ_C1, MF_CASTLE));
                }
            } else {
                if ((b.castling & BK_CASTLE) && !(occ & ((1ULL << SQ_F8) | (1ULL << SQ_G8)))) {
                    if (!b.is_sq_attacked(SQ_F8, WHITE) && !b.is_sq_attacked(SQ_G8, WHITE))
                        list.push(make_special(SQ_E8, SQ_G8, MF_CASTLE));
                }
                if ((b.castling & BQ_CASTLE) && !(occ & ((1ULL << SQ_B8) | (1ULL << SQ_C8) | (1ULL << SQ_D8)))) {
                    if (!b.is_sq_attacked(SQ_D8, WHITE) && !b.is_sq_attacked(SQ_C8, WHITE))
                        list.push(make_special(SQ_E8, SQ_C8, MF_CASTLE));
                }
            }
        }
    }

    if (num_checkers >= 2) return; // Double check: only king moves are legal

    const U64 check_mask = ext_li->check_mask;
    const U64 pinned = ext_li->pinned;

    // Pawns
    U64 pawns = b.pieces(us, PAWN);
    U64 unpinned_pawns = pawns & ~pinned;
    if (us == WHITE) {
        U64 promo_p = unpinned_pawns & Attacks::RANK_7;
        U64 norm_p  = unpinned_pawns & ~Attacks::RANK_7;

        if constexpr (!CAPTURES_ONLY) {
            U64 push1 = (norm_p << 8) & empty;
            U64 push2 = ((push1 & Attacks::RANK_3) << 8) & empty & check_mask;
            push1 &= check_mask;
            while (push1) { int to = pop_lsb(push1); list.push(make_move(to - 8, to)); }
            while (push2) { int to = pop_lsb(push2); list.push(make_move(to - 16, to)); }
        }
        if (promo_p) {
            U64 pp = ((promo_p << 8) & empty) & check_mask;
            while (pp) {
                int to = pop_lsb(pp), from = to - 8;
                if constexpr (!QUIETS_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                }
                if constexpr (!CAPTURES_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, ROOK, false));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                }
            }
            if constexpr (!QUIETS_ONLY) {
                U64 pl = (((promo_p & ~Attacks::FILE_A) << 7) & them_bb) & check_mask;
                while (pl) {
                    int to = pop_lsb(pl), from = to - 7;
                    list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                    list.push(make_special(from, to, MF_PROMO, ROOK, true));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, true));
                }
                U64 pr = (((promo_p & ~Attacks::FILE_H) << 9) & them_bb) & check_mask;
                while (pr) {
                    int to = pop_lsb(pr), from = to - 9;
                    list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                    list.push(make_special(from, to, MF_PROMO, ROOK, true));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, true));
                }
            }
        }
        if constexpr (!QUIETS_ONLY) {
            U64 cap_l = (((norm_p & ~Attacks::FILE_A) << 7) & them_bb) & check_mask;
            U64 cap_r = (((norm_p & ~Attacks::FILE_H) << 9) & them_bb) & check_mask;
            while (cap_l) { int to = pop_lsb(cap_l); list.push(make_capture(to - 7, to)); }
            while (cap_r) { int to = pop_lsb(cap_r); list.push(make_capture(to - 9, to)); }
        }
        if (num_checkers == 0 && (pawns & pinned)) {
            U64 ppin = pawns & pinned;
            while (ppin) {
                int from = pop_lsb(ppin);
                U64 line = Attacks::LineBB[ksq][from];
                bool is_pr = (rank_of(from) == 6);
                int to = from + 8;
                if ((line & (1ULL << to)) && (empty & (1ULL << to))) {
                    if (is_pr) {
                        if constexpr (!QUIETS_ONLY) {
                            list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                            list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                        }
                        if constexpr (!CAPTURES_ONLY) {
                            list.push(make_special(from, to, MF_PROMO, ROOK, false));
                            list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                        }
                    } else if constexpr (!CAPTURES_ONLY) {
                        list.push(make_move(from, to));
                        if (rank_of(from) == 1 && (empty & (1ULL << (from + 16)))) {
                            list.push(make_move(from, from + 16));
                        }
                    }
                }
                if constexpr (!QUIETS_ONLY) {
                    U64 catt = Attacks::PawnAttacks[WHITE][from] & them_bb & line;
                    while (catt) {
                        int cto = pop_lsb(catt);
                        if (is_pr) {
                            list.push(make_special(from, cto, MF_PROMO, QUEEN, true));
                            list.push(make_special(from, cto, MF_PROMO, KNIGHT, true));
                            list.push(make_special(from, cto, MF_PROMO, ROOK, true));
                            list.push(make_special(from, cto, MF_PROMO, BISHOP, true));
                        } else {
                            list.push(make_capture(from, cto));
                        }
                    }
                }
            }
        }
        if constexpr (!QUIETS_ONLY) {
            if (b.ep_sq != SQ_NONE) {
                U64 ep_att = Attacks::PawnAttacks[BLACK][b.ep_sq] & (pawns & ~Attacks::RANK_7);
                int cap_sq = b.ep_sq - 8;
                if (num_checkers == 0 || (check_mask & ((1ULL << b.ep_sq) | (1ULL << cap_sq)))) {
                    while (ep_att) {
                        int from = pop_lsb(ep_att);
                        if ((pinned & (1ULL << from)) && !(Attacks::LineBB[ksq][from] & (1ULL << b.ep_sq))) continue;
                        U64 occ_ep = occ ^ (1ULL << from) ^ (1ULL << cap_sq) ^ (1ULL << b.ep_sq);
                        if (!b.is_sq_attacked_occ(ksq, BLACK, occ_ep)) {
                            list.push(make_special(from, b.ep_sq, MF_ENPASSANT, KNIGHT, true));
                        }
                    }
                }
            }
        }
    } else {
        U64 promo_p = unpinned_pawns & Attacks::RANK_2;
        U64 norm_p  = unpinned_pawns & ~Attacks::RANK_2;

        if constexpr (!CAPTURES_ONLY) {
            U64 push1 = (norm_p >> 8) & empty;
            U64 push2 = ((push1 & Attacks::RANK_6) >> 8) & empty & check_mask;
            push1 &= check_mask;
            while (push1) { int to = pop_lsb(push1); list.push(make_move(to + 8, to)); }
            while (push2) { int to = pop_lsb(push2); list.push(make_move(to + 16, to)); }
        }
        if (promo_p) {
            U64 pp = ((promo_p >> 8) & empty) & check_mask;
            while (pp) {
                int to = pop_lsb(pp), from = to + 8;
                if constexpr (!QUIETS_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                }
                if constexpr (!CAPTURES_ONLY) {
                    list.push(make_special(from, to, MF_PROMO, ROOK, false));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                }
            }
            if constexpr (!QUIETS_ONLY) {
                U64 pl = (((promo_p & ~Attacks::FILE_A) >> 9) & them_bb) & check_mask;
                while (pl) {
                    int to = pop_lsb(pl), from = to + 9;
                    list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                    list.push(make_special(from, to, MF_PROMO, ROOK, true));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, true));
                }
                U64 pr = (((promo_p & ~Attacks::FILE_H) >> 7) & them_bb) & check_mask;
                while (pr) {
                    int to = pop_lsb(pr), from = to + 7;
                    list.push(make_special(from, to, MF_PROMO, QUEEN, true));
                    list.push(make_special(from, to, MF_PROMO, KNIGHT, true));
                    list.push(make_special(from, to, MF_PROMO, ROOK, true));
                    list.push(make_special(from, to, MF_PROMO, BISHOP, true));
                }
            }
        }
        if constexpr (!QUIETS_ONLY) {
            U64 cap_l = (((norm_p & ~Attacks::FILE_A) >> 9) & them_bb) & check_mask;
            U64 cap_r = (((norm_p & ~Attacks::FILE_H) >> 7) & them_bb) & check_mask;
            while (cap_l) { int to = pop_lsb(cap_l); list.push(make_capture(to + 9, to)); }
            while (cap_r) { int to = pop_lsb(cap_r); list.push(make_capture(to + 7, to)); }
        }
        if (num_checkers == 0 && (pawns & pinned)) {
            U64 ppin = pawns & pinned;
            while (ppin) {
                int from = pop_lsb(ppin);
                U64 line = Attacks::LineBB[ksq][from];
                bool is_pr = (rank_of(from) == 1);
                int to = from - 8;
                if ((line & (1ULL << to)) && (empty & (1ULL << to))) {
                    if (is_pr) {
                        if constexpr (!QUIETS_ONLY) {
                            list.push(make_special(from, to, MF_PROMO, QUEEN, false));
                            list.push(make_special(from, to, MF_PROMO, KNIGHT, false));
                        }
                        if constexpr (!CAPTURES_ONLY) {
                            list.push(make_special(from, to, MF_PROMO, ROOK, false));
                            list.push(make_special(from, to, MF_PROMO, BISHOP, false));
                        }
                    } else if constexpr (!CAPTURES_ONLY) {
                        list.push(make_move(from, to));
                        if (rank_of(from) == 6 && (empty & (1ULL << (from - 16)))) {
                            list.push(make_move(from, from - 16));
                        }
                    }
                }
                if constexpr (!QUIETS_ONLY) {
                    U64 catt = Attacks::PawnAttacks[BLACK][from] & them_bb & line;
                    while (catt) {
                        int cto = pop_lsb(catt);
                        if (is_pr) {
                            list.push(make_special(from, cto, MF_PROMO, QUEEN, true));
                            list.push(make_special(from, cto, MF_PROMO, KNIGHT, true));
                            list.push(make_special(from, cto, MF_PROMO, ROOK, true));
                            list.push(make_special(from, cto, MF_PROMO, BISHOP, true));
                        } else {
                            list.push(make_capture(from, cto));
                        }
                    }
                }
            }
        }
        if constexpr (!QUIETS_ONLY) {
            if (b.ep_sq != SQ_NONE) {
                U64 ep_att = Attacks::PawnAttacks[WHITE][b.ep_sq] & (pawns & ~Attacks::RANK_2);
                int cap_sq = b.ep_sq + 8;
                if (num_checkers == 0 || (check_mask & ((1ULL << b.ep_sq) | (1ULL << cap_sq)))) {
                    while (ep_att) {
                        int from = pop_lsb(ep_att);
                        if ((pinned & (1ULL << from)) && !(Attacks::LineBB[ksq][from] & (1ULL << b.ep_sq))) continue;
                        U64 occ_ep = occ ^ (1ULL << from) ^ (1ULL << cap_sq) ^ (1ULL << b.ep_sq);
                        if (!b.is_sq_attacked_occ(ksq, WHITE, occ_ep)) {
                            list.push(make_special(from, b.ep_sq, MF_ENPASSANT, KNIGHT, true));
                        }
                    }
                }
            }
        }
    }

    const U64 dst_mask = target_mask & check_mask;

    // Knights (pinned knights can never move)
    U64 knights = b.pieces(us, KNIGHT) & ~pinned;
    while (knights) {
        int from = pop_lsb(knights);
        U64 att = Attacks::KnightAttacks[from] & dst_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }

    // Bishops
    U64 bishops = b.pieces(us, BISHOP);
    U64 ub = bishops & ~pinned;
    while (ub) {
        int from = pop_lsb(ub);
        U64 att = Attacks::bishop_attacks(from, occ) & dst_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }
    if (num_checkers == 0 && (bishops & pinned)) {
        U64 pb = bishops & pinned;
        while (pb) {
            int from = pop_lsb(pb);
            U64 att = Attacks::bishop_attacks(from, occ) & dst_mask & Attacks::LineBB[ksq][from];
            while (att) {
                int to = pop_lsb(att);
                list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
            }
        }
    }

    // Rooks
    U64 rooks = b.pieces(us, ROOK);
    U64 ur = rooks & ~pinned;
    while (ur) {
        int from = pop_lsb(ur);
        U64 att = Attacks::rook_attacks(from, occ) & dst_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }
    if (num_checkers == 0 && (rooks & pinned)) {
        U64 pr = rooks & pinned;
        while (pr) {
            int from = pop_lsb(pr);
            U64 att = Attacks::rook_attacks(from, occ) & dst_mask & Attacks::LineBB[ksq][from];
            while (att) {
                int to = pop_lsb(att);
                list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
            }
        }
    }

    // Queens
    U64 queens = b.pieces(us, QUEEN);
    U64 uq = queens & ~pinned;
    while (uq) {
        int from = pop_lsb(uq);
        U64 att = Attacks::queen_attacks(from, occ) & dst_mask;
        while (att) {
            int to = pop_lsb(att);
            list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
        }
    }
    if (num_checkers == 0 && (queens & pinned)) {
        U64 pq = queens & pinned;
        while (pq) {
            int from = pop_lsb(pq);
            U64 att = Attacks::queen_attacks(from, occ) & dst_mask & Attacks::LineBB[ksq][from];
            while (att) {
                int to = pop_lsb(att);
                list.push((them_bb & (1ULL << to)) ? make_capture(from, to) : make_move(from, to));
            }
        }
    }
}

} // namespace Destroyer
