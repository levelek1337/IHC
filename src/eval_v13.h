#pragma once

#include "board.h"
#include "eval_weights.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Destroyer::EvalV13 {

struct TraceEntry {
    int16_t idx;
    int16_t val;
};

struct EvalTrace {
    std::vector<TraceEntry> entries;
    int phase = 0; // 0..24
    int scale_num = 64; // endgame scaling numerator / 64 (for OCB / 0-pawn endgames)
    Color stm = WHITE;

    void clear() {
        entries.clear();
        phase = 0;
        scale_num = 64;
        stm = WHITE;
    }
    void add(int idx, int v) {
        if (v != 0) entries.push_back({static_cast<int16_t>(idx), static_cast<int16_t>(v)});
    }
};

inline constexpr int make_s(int mg, int eg) {
    return static_cast<int>(static_cast<uint32_t>(eg) << 16) + mg;
}
inline constexpr int mg_val(int s) { return static_cast<int16_t>(s); }
inline constexpr int eg_val(int s) { return static_cast<int16_t>((static_cast<uint32_t>(s) + 0x8000u) >> 16); }

inline int W_S[NUM_FEATURES];
inline bool W_S_INIT = []() {
    for (int i = 0; i < NUM_FEATURES; ++i) W_S[i] = make_s(W_MG[i], W_EG[i]);
    return true;
}();

template<bool TRACE>
inline int evaluate_v13(const Board& b, PawnTable& pt_cache, int alpha = -INF_SCORE, int beta = INF_SCORE, bool* was_lazy = nullptr, EvalTrace* tr = nullptr) {
    if constexpr (!TRACE) {
        if (b.is_insufficient_material()) return 0;
    }

    int score_s = 0;

    auto ADD = [&](int idx, int v) {
        if constexpr (TRACE) {
            if (v) tr->add(idx, v);
        } else {
            score_s += W_S[idx] * v;
        }
    };

    const U64 wp = b.pieces(WHITE, PAWN);
    const U64 bp = b.pieces(BLACK, PAWN);
    const U64 wn = b.pieces(WHITE, KNIGHT);
    const U64 bn = b.pieces(BLACK, KNIGHT);
    const U64 wb = b.pieces(WHITE, BISHOP);
    const U64 bb_p = b.pieces(BLACK, BISHOP);
    const U64 wr = b.pieces(WHITE, ROOK);
    const U64 br = b.pieces(BLACK, ROOK);
    const U64 wq = b.pieces(WHITE, QUEEN);
    const U64 bq = b.pieces(BLACK, QUEEN);
    const U64 occ = b.occ;
    const int wksq = b.king_sq(WHITE);
    const int bksq = b.king_sq(BLACK);

    if constexpr (TRACE) {
        tr->clear();
        tr->stm = b.stm;
        for (int pt = PAWN; pt <= KING; ++pt) {
            U64 wb_pt = b.pieces(WHITE, PieceType(pt));
            while (wb_pt) { int sq = pop_lsb(wb_pt); tr->add((pt - 1) * 64 + sq, +1); }
            U64 bb_pt = b.pieces(BLACK, PieceType(pt));
            while (bb_pt) { int sq = pop_lsb(bb_pt); tr->add((pt - 1) * 64 + flip_sq(sq), -1); }
        }
    } else {
        score_s = b.psqt_score;
    }

    const int p = std::min(b.phase, 24);

    // Safe high-margin Lazy Evaluation in qsearch BEFORE popcount loops (never stored in TT!)
    if constexpr (!TRACE) {
        if (p > 4 && alpha > -MATE_IN_MAX && beta < MATE_IN_MAX) {
            int lazy = (mg_val(score_s) * p + eg_val(score_s) * (24 - p)) / 24;
            lazy = (b.stm == WHITE) ? lazy : -lazy;
            if (lazy - 460 >= beta || lazy + 460 <= alpha) {
                if (was_lazy) *was_lazy = true;
                return lazy + 16;
            }
        }
    }

    // Material imbalances
    const int w_bpair = (wb & (wb - 1)) ? 1 : 0;
    const int b_bpair = (bb_p & (bb_p - 1)) ? 1 : 0;
    ADD(F_BISHOP_PAIR, w_bpair - b_bpair);

    const int w_knights_cnt = popcount(wn);
    const int b_knights_cnt = popcount(bn);
    const int w_bishops_cnt = popcount(wb);
    const int b_bishops_cnt = popcount(bb_p);
    const int w_minors = w_knights_cnt + w_bishops_cnt;
    const int b_minors = b_knights_cnt + b_bishops_cnt;
    const int w_rooks_cnt = popcount(wr);
    const int b_rooks_cnt = popcount(br);
    const int w_pawns_cnt = popcount(wp);
    const int b_pawns_cnt = popcount(bp);

    int two_m_vs_r = 0;
    if (w_minors - b_minors >= 2 && b_rooks_cnt - w_rooks_cnt >= 1) two_m_vs_r = 1;
    else if (b_minors - w_minors >= 2 && w_rooks_cnt - b_rooks_cnt >= 1) two_m_vs_r = -1;
    ADD(F_TWO_MINORS_VS_ROOK, two_m_vs_r);

    ADD(F_KNIGHT_PAWN_ADJ, w_knights_cnt * (w_pawns_cnt - 5) - b_knights_cnt * (b_pawns_cnt - 5));
    ADD(F_ROOK_PAWN_ADJ,   w_rooks_cnt   * (w_pawns_cnt - 5) - b_rooks_cnt   * (b_pawns_cnt - 5));

    // Pawn attacks
    const U64 wp_att = ((wp & ~Attacks::FILE_A) << 7) | ((wp & ~Attacks::FILE_H) << 9);
    const U64 bp_att = ((bp & ~Attacks::FILE_A) >> 9) | ((bp & ~Attacks::FILE_H) >> 7);

    // 1. Pawn Structure (cached in PawnTable when !TRACE)
    U64 passed_w_bb = 0, passed_b_bb = 0;
    U8 passed_w_files = 0, passed_b_files = 0;

    PawnEntry& pe = pt_cache.entries[b.pawn_key & (PawnTable::SIZE - 1)];
    if constexpr (!TRACE) {
        if (pe.key == b.pawn_key) {
            score_s += pe.score_s;
            passed_w_bb = pe.passed_w_bb;
            passed_b_bb = pe.passed_b_bb;
            passed_w_files = pe.passed_w;
            passed_b_files = pe.passed_b;
            goto pawn_done;
        }
    }

    {
        int ps = 0;
        auto PADD = [&](int idx, int v) {
            if constexpr (TRACE) {
                if (v) tr->add(idx, v);
            } else {
                ps += W_S[idx] * v;
            }
        };

        U64 bb = wp;
        while (bb) {
            int sq = pop_lsb(bb);
            int f = file_of(sq);
            int r = rank_of(sq); // 1..6
            U64 fmask = Attacks::FileBB[f];
            U64 fp = wp & fmask;
            if (fp & (fp - 1)) PADD(F_DOUBLED_PAWN, +1);
            if (!(wp & Attacks::AdjacentFilesBB[f])) {
                PADD(F_ISOLATED_PAWN, +1);
            } else if (!(wp & Attacks::BackwardPawnMask[WHITE][sq]) &&
                       ((bp_att & (1ULL << (sq + 8))) || (bp & (1ULL << (sq + 8))))) {
                if (!(bp & fmask)) PADD(F_BACKWARD_OPEN, +1);
                else               PADD(F_BACKWARD_CLOSED, +1);
            }
            if (wp & (Attacks::AdjacentFilesBB[f] & (Attacks::RANK_1 << (r * 8)))) {
                PADD(F_PHALANX_BASE + (r - 1), +1);
            }
            if (wp & Attacks::PawnAttacks[BLACK][sq]) {
                PADD(F_SUPPORTED_BASE + (r - 1), +1);
            }
            if (!(Attacks::PassedPawnMask[WHITE][sq] & bp)) {
                passed_w_files |= (1u << f);
                passed_w_bb |= (1ULL << sq);
            }
        }
        bb = bp;
        while (bb) {
            int sq = pop_lsb(bb);
            int f = file_of(sq);
            int r = 7 - rank_of(sq); // 1..6
            U64 fmask = Attacks::FileBB[f];
            U64 fp = bp & fmask;
            if (fp & (fp - 1)) PADD(F_DOUBLED_PAWN, -1);
            if (!(bp & Attacks::AdjacentFilesBB[f])) {
                PADD(F_ISOLATED_PAWN, -1);
            } else if (!(bp & Attacks::BackwardPawnMask[BLACK][sq]) &&
                       ((wp_att & (1ULL << (sq - 8))) || (wp & (1ULL << (sq - 8))))) {
                if (!(wp & fmask)) PADD(F_BACKWARD_OPEN, -1);
                else               PADD(F_BACKWARD_CLOSED, -1);
            }
            if (bp & (Attacks::AdjacentFilesBB[f] & (Attacks::RANK_1 << (rank_of(sq) * 8)))) {
                PADD(F_PHALANX_BASE + (r - 1), -1);
            }
            if (bp & Attacks::PawnAttacks[WHITE][sq]) {
                PADD(F_SUPPORTED_BASE + (r - 1), -1);
            }
            if (!(Attacks::PassedPawnMask[BLACK][sq] & wp)) {
                passed_b_files |= (1u << f);
                passed_b_bb |= (1ULL << sq);
            }
        }

        if constexpr (!TRACE) {
            pe.key = b.pawn_key;
            pe.passed_w_bb = passed_w_bb;
            pe.passed_b_bb = passed_b_bb;
            pe.score_s = ps;
            pe.passed_w = passed_w_files;
            pe.passed_b = passed_b_files;
            score_s += ps;
        }
    }

pawn_done:
    // 2. Pawn Threats & Push Threats
    const U64 w_minors_bb = wn | wb;
    const U64 b_minors_bb = bn | bb_p;
    const U64 w_minor_major = b.by_color[WHITE] & ~(wp | b.by_type[KING]);
    const U64 b_minor_major = b.by_color[BLACK] & ~(bp | b.by_type[KING]);

    const int w_pm = popcount(wp_att & b_minors_bb), w_pr = popcount(wp_att & br), w_pq = popcount(wp_att & bq);
    const int b_pm = popcount(bp_att & w_minors_bb), b_pr = popcount(bp_att & wr), b_pq = popcount(bp_att & wq);
    ADD(F_PTHREAT_MINOR, w_pm - b_pm);
    ADD(F_PTHREAT_ROOK,  w_pr - b_pr);
    ADD(F_PTHREAT_QUEEN, w_pq - b_pq);
    const int w_pt = w_pm + w_pr + w_pq;
    const int b_pt = b_pm + b_pr + b_pq;
    ADD(F_PTHREAT_FORK, (w_pt >= 2 ? 1 : 0) - (b_pt >= 2 ? 1 : 0));

    const U64 w_push_safe = ((wp << 8) & ~occ) & ~bp_att;
    const U64 b_push_safe = ((bp >> 8) & ~occ) & ~wp_att;
    const U64 w_push_att = ((w_push_safe & ~Attacks::FILE_A) << 7) | ((w_push_safe & ~Attacks::FILE_H) << 9);
    const U64 b_push_att = ((b_push_safe & ~Attacks::FILE_A) >> 9) | ((b_push_safe & ~Attacks::FILE_H) >> 7);
    ADD(F_PUSH_THREAT, popcount(w_push_att & b_minor_major) - popcount(b_push_att & w_minor_major));

    // 3. Piece Mobility, Outposts, Threats & King Attack Setup
    const U64 w_safe = ~(b.by_color[WHITE] | bp_att);
    const U64 b_safe = ~(b.by_color[BLACK] | wp_att);
    const U64 w_kzone = Attacks::KingAttacks[wksq] | (1ULL << wksq);
    const U64 b_kzone = Attacks::KingAttacks[bksq] | (1ULL << bksq);
    U64 w_all_att = wp_att | Attacks::KingAttacks[wksq];
    U64 b_all_att = bp_att | Attacks::KingAttacks[bksq];
    U64 w_n_att = 0, b_n_att = 0, w_b_att = 0, b_b_att = 0, w_r_att = 0, b_r_att = 0, w_q_att = 0, b_q_att = 0;
    int w_att_units = 0, b_att_units = 0;

    // Knights
    U64 bb = wn;
    while (bb) {
        int sq = pop_lsb(bb);
        U64 att = Attacks::KnightAttacks[sq];
        w_n_att |= att;
        w_all_att |= att;
        int mob = popcount(att & w_safe);
        ADD(F_KNIGHT_MOB_BASE + mob, +1);
        if (att & b_kzone) { ADD(F_KATT_N, +1); w_att_units += 2; }
        if (att & br) ADD(F_MINOR_THREAT_ROOK, +1);
        if (att & bq) ADD(F_MINOR_THREAT_QUEEN, +1);
        int r = rank_of(sq);
        if (r >= 3 && r <= 5 && (wp_att & (1ULL << sq)) && !(Attacks::PassedPawnMask[WHITE][sq] & Attacks::AdjacentFilesBB[file_of(sq)] & bp)) {
            ADD(r >= 4 ? F_KNIGHT_OUTPOST_56 : F_KNIGHT_OUTPOST_4, +1);
        }
        if (r <= 4 && (wp & (1ULL << (sq + 8)))) ADD(F_MINOR_BEHIND_PAWN, +1);
    }
    bb = bn;
    while (bb) {
        int sq = pop_lsb(bb);
        U64 att = Attacks::KnightAttacks[sq];
        b_n_att |= att;
        b_all_att |= att;
        int mob = popcount(att & b_safe);
        ADD(F_KNIGHT_MOB_BASE + mob, -1);
        if (att & w_kzone) { ADD(F_KATT_N, -1); b_att_units += 2; }
        if (att & wr) ADD(F_MINOR_THREAT_ROOK, -1);
        if (att & wq) ADD(F_MINOR_THREAT_QUEEN, -1);
        int r = 7 - rank_of(sq);
        if (r >= 3 && r <= 5 && (bp_att & (1ULL << sq)) && !(Attacks::PassedPawnMask[BLACK][sq] & Attacks::AdjacentFilesBB[file_of(sq)] & wp)) {
            ADD(r >= 4 ? F_KNIGHT_OUTPOST_56 : F_KNIGHT_OUTPOST_4, -1);
        }
        if (r <= 4 && (bp & (1ULL << (sq - 8)))) ADD(F_MINOR_BEHIND_PAWN, -1);
    }

    // Bishops
    constexpr U64 LIGHT_SQ_BB = 0x55AA55AA55AA55AAULL;
    constexpr U64 CENTER_4 = (1ULL << SQ_D4) | (1ULL << SQ_E4) | (1ULL << SQ_D5) | (1ULL << SQ_E5);
    if (wb) {
        const U64 w_blocked_p = wp & (occ >> 8);
        bb = wb;
        while (bb) {
            int sq = pop_lsb(bb);
            U64 att = Attacks::bishop_attacks(sq, occ);
            w_b_att |= att;
            w_all_att |= att;
            int mob = popcount(att & w_safe);
            ADD(F_BISHOP_MOB_BASE + mob, +1);
            U64 same_col = ((1ULL << sq) & LIGHT_SQ_BB) ? LIGHT_SQ_BB : ~LIGHT_SQ_BB;
            ADD(F_BAD_BISHOP_PAWN,    popcount(wp & same_col));
            ADD(F_BAD_BISHOP_BLOCKED, popcount(w_blocked_p & same_col));
            U64 c4 = att & CENTER_4;
            if (c4 & (c4 - 1)) ADD(F_BISHOP_LONG_DIAG, +1);
            int r = rank_of(sq);
            if (r >= 3 && r <= 5 && (wp_att & (1ULL << sq)) && !(Attacks::PassedPawnMask[WHITE][sq] & Attacks::AdjacentFilesBB[file_of(sq)] & bp)) {
                ADD(F_BISHOP_OUTPOST, +1);
            }
            if (r <= 4 && (wp & (1ULL << (sq + 8)))) ADD(F_MINOR_BEHIND_PAWN, +1);
            if (att & b_kzone) { ADD(F_KATT_B, +1); w_att_units += 2; }
            if (att & br) ADD(F_MINOR_THREAT_ROOK, +1);
            if (att & bq) ADD(F_MINOR_THREAT_QUEEN, +1);
        }
    }
    if (bb_p) {
        const U64 b_blocked_p = bp & (occ << 8);
        bb = bb_p;
        while (bb) {
            int sq = pop_lsb(bb);
            U64 att = Attacks::bishop_attacks(sq, occ);
            b_b_att |= att;
            b_all_att |= att;
            int mob = popcount(att & b_safe);
            ADD(F_BISHOP_MOB_BASE + mob, -1);
            U64 same_col = ((1ULL << sq) & LIGHT_SQ_BB) ? LIGHT_SQ_BB : ~LIGHT_SQ_BB;
            ADD(F_BAD_BISHOP_PAWN,    -popcount(bp & same_col));
            ADD(F_BAD_BISHOP_BLOCKED, -popcount(b_blocked_p & same_col));
            U64 c4 = att & CENTER_4;
            if (c4 & (c4 - 1)) ADD(F_BISHOP_LONG_DIAG, -1);
            int r = 7 - rank_of(sq);
            if (r >= 3 && r <= 5 && (bp_att & (1ULL << sq)) && !(Attacks::PassedPawnMask[BLACK][sq] & Attacks::AdjacentFilesBB[file_of(sq)] & wp)) {
                ADD(F_BISHOP_OUTPOST, -1);
            }
            if (r <= 4 && (bp & (1ULL << (sq - 8)))) ADD(F_MINOR_BEHIND_PAWN, -1);
            if (att & w_kzone) { ADD(F_KATT_B, -1); b_att_units += 2; }
            if (att & wr) ADD(F_MINOR_THREAT_ROOK, -1);
            if (att & wq) ADD(F_MINOR_THREAT_QUEEN, -1);
        }
    }

    // Rooks
    int trapped_r = 0;
    bb = wr;
    while (bb) {
        int sq = pop_lsb(bb);
        int f = file_of(sq);
        U64 fmask = Attacks::FileBB[f];
        if (!(wp & fmask)) {
            if (!(bp & fmask)) ADD(F_ROOK_OPEN, +1);
            else               ADD(F_ROOK_SEMIOPEN, +1);
        }
        if (rank_of(sq) == 6 && (rank_of(bksq) == 7 || (bp & Attacks::RANK_7))) ADD(F_ROOK_7TH, +1);
        U64 att = Attacks::rook_attacks(sq, occ);
        w_r_att |= att;
        w_all_att |= att;
        int mob = popcount(att & w_safe);
        ADD(F_ROOK_MOB_BASE + mob, +1);
        if (mob <= 2 && rank_of(sq) == 0 && (f == 0 || f == 7)) ++trapped_r;
        if (att & b_kzone) { ADD(F_KATT_R, +1); w_att_units += 3; }
        if (att & wr) ADD(F_ROOK_CONN, +1);
        if (att & bq) ADD(F_ROOK_THREAT_QUEEN, +1);
    }
    bb = br;
    while (bb) {
        int sq = pop_lsb(bb);
        int f = file_of(sq);
        U64 fmask = Attacks::FileBB[f];
        if (!(bp & fmask)) {
            if (!(wp & fmask)) ADD(F_ROOK_OPEN, -1);
            else               ADD(F_ROOK_SEMIOPEN, -1);
        }
        if (rank_of(sq) == 1 && (rank_of(wksq) == 0 || (wp & Attacks::RANK_2))) ADD(F_ROOK_7TH, -1);
        U64 att = Attacks::rook_attacks(sq, occ);
        b_r_att |= att;
        b_all_att |= att;
        int mob = popcount(att & b_safe);
        ADD(F_ROOK_MOB_BASE + mob, -1);
        if (mob <= 2 && rank_of(sq) == 7 && (f == 0 || f == 7)) --trapped_r;
        if (att & w_kzone) { ADD(F_KATT_R, -1); b_att_units += 3; }
        if (att & br) ADD(F_ROOK_CONN, -1);
        if (att & wq) ADD(F_ROOK_THREAT_QUEEN, -1);
    }

    // Trapped rook by own uncastled king
    if ((wksq == SQ_F1 || wksq == SQ_G1) && !(b.castling & WK_CASTLE) &&
        (wr & ((1ULL << SQ_G1) | (1ULL << SQ_H1) | (1ULL << SQ_H2)))) ++trapped_r;
    if ((wksq == SQ_B1 || wksq == SQ_C1) && !(b.castling & WQ_CASTLE) &&
        (wr & ((1ULL << SQ_A1) | (1ULL << SQ_B1) | (1ULL << SQ_A2)))) ++trapped_r;
    if ((bksq == SQ_F8 || bksq == SQ_G8) && !(b.castling & BK_CASTLE) &&
        (br & ((1ULL << SQ_G8) | (1ULL << SQ_H8) | (1ULL << SQ_H7)))) --trapped_r;
    if ((bksq == SQ_B8 || bksq == SQ_C8) && !(b.castling & BQ_CASTLE) &&
        (br & ((1ULL << SQ_A8) | (1ULL << SQ_B8) | (1ULL << SQ_A7)))) --trapped_r;
    ADD(F_TRAPPED_ROOK, trapped_r * 2);

    // Queens
    bb = wq;
    while (bb) {
        int sq = pop_lsb(bb);
        U64 att = Attacks::queen_attacks(sq, occ);
        w_q_att |= att;
        w_all_att |= att;
        int mob = popcount(att & w_safe);
        ADD(F_QUEEN_MOB_BASE + mob, +1);
        if (att & b_kzone) { ADD(F_KATT_Q, +1); w_att_units += 4; }
    }
    bb = bq;
    while (bb) {
        int sq = pop_lsb(bb);
        U64 att = Attacks::queen_attacks(sq, occ);
        b_q_att |= att;
        b_all_att |= att;
        int mob = popcount(att & b_safe);
        ADD(F_QUEEN_MOB_BASE + mob, -1);
        if (att & w_kzone) { ADD(F_KATT_Q, -1); b_att_units += 4; }
    }

    // Hanging pieces, weak pawns, king threats
    ADD(F_HANGING,     popcount(b_minor_major & w_all_att & ~b_all_att) - popcount(w_minor_major & b_all_att & ~w_all_att));
    ADD(F_WEAK_PAWN,   popcount(bp & w_all_att & ~bp_att)               - popcount(wp & b_all_att & ~wp_att));
    ADD(F_KING_THREAT, popcount(Attacks::KingAttacks[wksq] & b_minor_major & ~b_all_att)
                     - popcount(Attacks::KingAttacks[bksq] & w_minor_major & ~w_all_att));

    // 4. Dynamic Passed Pawns (with stop-square safety & Tarrasch rook behind passer!)
    int unstoppable_eg = 0;
    if (passed_w_bb) {
        const bool no_b_nonpawn = !b.has_non_pawn_material(BLACK);
        U64 pb = passed_w_bb;
        while (pb) {
            int sq = pop_lsb(pb);
            int r = rank_of(sq); // 1..6
            int f = file_of(sq);
            int stop = sq + 8;
            U64 stop_bb = 1ULL << stop;
            ADD(F_PASSED_BASE + (r - 1), +1);
            if (b.by_color[BLACK] & stop_bb) ADD(F_PASSED_BLK_BASE + (r - 1), +1);
            else if (!(occ & stop_bb) && !(b_all_att & stop_bb)) ADD(F_PASSED_SAFE_BASE + (r - 1), +1);
            if (passed_w_files & (((f > 0) ? (1u << (f - 1)) : 0u) | ((f < 7) ? (1u << (f + 1)) : 0u))) {
                ADD(F_PASSED_CONN_BASE + (r - 1), +1);
            }
            if (r >= 3) {
                int w_mult = r - 2;
                ADD(F_PASSED_OWN_KDIST,   Attacks::ChebyshevDist[stop][wksq] * w_mult);
                ADD(F_PASSED_ENEMY_KDIST, Attacks::ChebyshevDist[stop][bksq] * w_mult);
            }
            U64 behind = Attacks::FileBB[f] & ((1ULL << sq) - 1);
            if (wr & behind) ADD(F_PASSED_ROOK_OWN, +1);
            if (br & behind) ADD(F_PASSED_ROOK_ENEMY, +1);
            if ((1u << f) & 0xC3u) ADD(F_PASSED_OUTSIDE, +1);
            if (no_b_nonpawn) {
                int dist_promo = 7 - r - (r == 1);
                int k_dist = Attacks::ChebyshevDist[make_sq(f, 7)][bksq] - (b.stm == BLACK ? 1 : 0);
                if (k_dist > dist_promo) unstoppable_eg += 450 + r * 30;
            }
        }
    }
    if (passed_b_bb) {
        const bool no_w_nonpawn = !b.has_non_pawn_material(WHITE);
        U64 pb = passed_b_bb;
        while (pb) {
            int sq = pop_lsb(pb);
            int r = 7 - rank_of(sq); // 1..6
            int f = file_of(sq);
            int stop = sq - 8;
            U64 stop_bb = 1ULL << stop;
            ADD(F_PASSED_BASE + (r - 1), -1);
            if (b.by_color[WHITE] & stop_bb) ADD(F_PASSED_BLK_BASE + (r - 1), -1);
            else if (!(occ & stop_bb) && !(w_all_att & stop_bb)) ADD(F_PASSED_SAFE_BASE + (r - 1), -1);
            if (passed_b_files & (((f > 0) ? (1u << (f - 1)) : 0u) | ((f < 7) ? (1u << (f + 1)) : 0u))) {
                ADD(F_PASSED_CONN_BASE + (r - 1), -1);
            }
            if (r >= 3) {
                int w_mult = r - 2;
                ADD(F_PASSED_OWN_KDIST,   -Attacks::ChebyshevDist[stop][bksq] * w_mult);
                ADD(F_PASSED_ENEMY_KDIST, -Attacks::ChebyshevDist[stop][wksq] * w_mult);
            }
            U64 behind = Attacks::FileBB[f] & ~((1ULL << (sq + 1)) - 1);
            if (br & behind) ADD(F_PASSED_ROOK_OWN, -1);
            if (wr & behind) ADD(F_PASSED_ROOK_ENEMY, -1);
            if ((1u << f) & 0xC3u) ADD(F_PASSED_OUTSIDE, -1);
            if (no_w_nonpawn) {
                int dist_promo = 7 - r - (r == 1);
                int k_dist = Attacks::ChebyshevDist[make_sq(f, 0)][wksq] - (b.stm == WHITE ? 1 : 0);
                if (k_dist > dist_promo) unstoppable_eg -= 450 + r * 30;
            }
        }
    }

    // 5. King Safety (White & Black)
    if (br | bq) {
        int kf = file_of(wksq);
        U64 kfiles = Attacks::FileBB[kf] | Attacks::AdjacentFilesBB[kf];
        ADD(F_KSHIELD_R2, popcount(wp & kfiles & Attacks::RANK_2));
        ADD(F_KSHIELD_R3, popcount(wp & kfiles & Attacks::RANK_3));
        if (!(wp & Attacks::FileBB[kf] & (Attacks::RANK_2 | Attacks::RANK_3))) ADD(F_KSHIELD_MISSING, +1);
        for (int f = std::max(0, kf - 1); f <= std::min(7, kf + 1); ++f) {
            U64 fm = Attacks::FileBB[f];
            if (!(wp & fm)) {
                if (!(bp & fm)) ADD(F_KOPEN_FILE, +1);
                else            ADD(F_KSEMIOPEN_FILE, +1);
            }
        }
        ADD(F_KSTORM_R3, popcount(bp & kfiles & Attacks::RANK_3));
        ADD(F_KSTORM_R4, popcount(bp & kfiles & Attacks::RANK_4));
        ADD(F_KSTORM_R5, popcount(bp & kfiles & Attacks::RANK_5));

        U64 w_weak = b_all_att & ~(wp_att | w_n_att | w_b_att | w_r_att);
        ADD(F_KWEAK_RING, -popcount(w_weak & w_kzone));

        if (bq || b_att_units >= 2) {
            U64 b_chk_safe = ~(b.by_color[BLACK] | wp_att);
            if (b_n_att & Attacks::KnightAttacks[wksq] & b_chk_safe) { ADD(F_KCHK_N, -1); b_att_units += 1; }
            U64 w_k_diag = ((b_b_att | b_q_att) & Attacks::BishopEmpty[wksq] & b_chk_safe) ? Attacks::bishop_attacks(wksq, occ) : 0ULL;
            U64 w_k_orth = ((b_r_att | b_q_att) & Attacks::RookEmpty[wksq]   & b_chk_safe) ? Attacks::rook_attacks(wksq, occ)   : 0ULL;
            if (b_b_att & w_k_diag & b_chk_safe) { ADD(F_KCHK_B, -1); b_att_units += 1; }
            if (b_r_att & w_k_orth & b_chk_safe) { ADD(F_KCHK_R, -1); b_att_units += 2; }
            if (b_q_att & (w_k_diag | w_k_orth) & b_chk_safe) { ADD(F_KCHK_Q, -1); b_att_units += 2; }
        }
        if (!bq) b_att_units = (b_att_units * 2) / 3;
        if (b_att_units >= 3) ADD(F_KATT_QUAD, -std::min(b_att_units * b_att_units, 200) / 8);
        if constexpr (!TRACE) {
            if (bq && rank_of(wksq) == 0 && (kf <= 2 || kf >= 5) &&
                !(wp & Attacks::FileBB[kf] & (Attacks::RANK_2 | Attacks::RANK_3)) &&
                popcount(wp & kfiles & Attacks::RANK_2) <= 1) {
                score_s += make_s(-48, 0);
            }
        }
    }
    if (wr | wq) {
        int kf = file_of(bksq);
        U64 kfiles = Attacks::FileBB[kf] | Attacks::AdjacentFilesBB[kf];
        ADD(F_KSHIELD_R2, -popcount(bp & kfiles & Attacks::RANK_7));
        ADD(F_KSHIELD_R3, -popcount(bp & kfiles & Attacks::RANK_6));
        if (!(bp & Attacks::FileBB[kf] & (Attacks::RANK_7 | Attacks::RANK_6))) ADD(F_KSHIELD_MISSING, -1);
        for (int f = std::max(0, kf - 1); f <= std::min(7, kf + 1); ++f) {
            U64 fm = Attacks::FileBB[f];
            if (!(bp & fm)) {
                if (!(wp & fm)) ADD(F_KOPEN_FILE, -1);
                else            ADD(F_KSEMIOPEN_FILE, -1);
            }
        }
        ADD(F_KSTORM_R3, -popcount(wp & kfiles & Attacks::RANK_6));
        ADD(F_KSTORM_R4, -popcount(wp & kfiles & Attacks::RANK_5));
        ADD(F_KSTORM_R5, -popcount(wp & kfiles & Attacks::RANK_4));

        U64 b_weak = w_all_att & ~(bp_att | b_n_att | b_b_att | b_r_att);
        ADD(F_KWEAK_RING, +popcount(b_weak & b_kzone));

        if (wq || w_att_units >= 2) {
            U64 w_chk_safe = ~(b.by_color[WHITE] | bp_att);
            if (w_n_att & Attacks::KnightAttacks[bksq] & w_chk_safe) { ADD(F_KCHK_N, +1); w_att_units += 1; }
            U64 b_k_diag = ((w_b_att | w_q_att) & Attacks::BishopEmpty[bksq] & w_chk_safe) ? Attacks::bishop_attacks(bksq, occ) : 0ULL;
            U64 b_k_orth = ((w_r_att | w_q_att) & Attacks::RookEmpty[bksq]   & w_chk_safe) ? Attacks::rook_attacks(bksq, occ)   : 0ULL;
            if (w_b_att & b_k_diag & w_chk_safe) { ADD(F_KCHK_B, +1); w_att_units += 1; }
            if (w_r_att & b_k_orth & w_chk_safe) { ADD(F_KCHK_R, +1); w_att_units += 2; }
            if (w_q_att & (b_k_diag | b_k_orth) & w_chk_safe) { ADD(F_KCHK_Q, +1); w_att_units += 2; }
        }
        if (!wq) w_att_units = (w_att_units * 2) / 3;
        if (w_att_units >= 3) ADD(F_KATT_QUAD, +std::min(w_att_units * w_att_units, 200) / 8);
        if constexpr (!TRACE) {
            if (wq && rank_of(bksq) == 7 && (kf <= 2 || kf >= 5) &&
                !(bp & Attacks::FileBB[kf] & (Attacks::RANK_7 | Attacks::RANK_6)) &&
                popcount(bp & kfiles & Attacks::RANK_7) <= 1) {
                score_s -= make_s(-48, 0);
            }
        }
    }

    // 6. Space & Development Discipline
    constexpr U64 W_SPACE_AREA = 0x000000003C3C3C00ULL; // c2-f4
    constexpr U64 B_SPACE_AREA = 0x003C3C3C00000000ULL; // c5-f7
    U64 w_behind = (wp >> 8) | (wp >> 16) | (wp >> 24);
    U64 b_behind = (bp << 8) | (bp << 16) | (bp << 24);
    ADD(F_SPACE, popcount(W_SPACE_AREA & ~wp & ~bp_att & w_behind)
               - popcount(B_SPACE_AREA & ~bp & ~wp_att & b_behind));

    constexpr U64 W_START_N = (1ULL << SQ_B1) | (1ULL << SQ_G1);
    constexpr U64 W_START_B = (1ULL << SQ_C1) | (1ULL << SQ_F1);
    constexpr U64 B_START_N = (1ULL << SQ_B8) | (1ULL << SQ_G8);
    constexpr U64 B_START_B = (1ULL << SQ_C8) | (1ULL << SQ_F8);
    const int w_undev = popcount((wn & W_START_N) | (wb & W_START_B));
    const int b_undev = popcount((bn & B_START_N) | (bb_p & B_START_B));
    ADD(F_UNDEV_MINOR, w_undev - b_undev);

    int early_q = 0;
    if (w_undev >= 1 && (wq & (Attacks::RANK_4 | Attacks::RANK_5 | Attacks::RANK_6 | Attacks::RANK_7 | Attacks::RANK_8))) ++early_q;
    if (b_undev >= 1 && (bq & (Attacks::RANK_5 | Attacks::RANK_4 | Attacks::RANK_3 | Attacks::RANK_2 | Attacks::RANK_1))) --early_q;
    ADD(F_EARLY_QUEEN, early_q);

    // Tempo
    ADD(F_TEMPO, (b.stm == WHITE) ? +1 : -1);

    if constexpr (TRACE) {
        tr->phase = p;
        return 0;
    }

    int mg = mg_val(score_s);
    int eg = eg_val(score_s) + unstoppable_eg;

    // Pure endgame (p <= 2): exact KPK bitbase + connected/multiple passed pawns vs distant enemy king
    if (p <= 2) [[unlikely]] {
        if constexpr (!TRACE) {
            if (p == 0 && (w_pawns_cnt + b_pawns_cnt) == 1) {
                if (w_pawns_cnt == 1) {
                    int psq = lsb(wp);
                    if (!Eval::is_kpk_win(b.stm == WHITE, wksq, bksq, psq)) return 0;
                    int s = 500 + rank_of(psq) * 25 + (7 - Attacks::ChebyshevDist[psq][wksq]) * 4;
                    return (b.stm == WHITE) ? s : -s;
                } else {
                    int psq = flip_sq(lsb(bp));
                    if (!Eval::is_kpk_win(b.stm == BLACK, flip_sq(bksq), flip_sq(wksq), psq)) return 0;
                    int s = 500 + rank_of(psq) * 25 + (7 - Attacks::ChebyshevDist[psq][flip_sq(bksq)]) * 4;
                    return (b.stm == BLACK) ? s : -s;
                }
            }
        }
        if (passed_w_bb & (passed_w_bb - 1)) {
            U64 pb = passed_w_bb;
            while (pb) {
                int sq = pop_lsb(pb);
                int f = file_of(sq);
                if (passed_w_files & (((f > 0) ? (1u << (f - 1)) : 0u) | ((f < 7) ? (1u << (f + 1)) : 0u))) {
                    int kd = Attacks::ChebyshevDist[sq + 8][bksq];
                    if (kd >= 3) eg += (kd - 2) * 28;
                }
            }
        }
        if (passed_b_bb & (passed_b_bb - 1)) {
            U64 pb = passed_b_bb;
            while (pb) {
                int sq = pop_lsb(pb);
                int f = file_of(sq);
                if (passed_b_files & (((f > 0) ? (1u << (f - 1)) : 0u) | ((f < 7) ? (1u << (f + 1)) : 0u))) {
                    int kd = Attacks::ChebyshevDist[sq - 8][wksq];
                    if (kd >= 3) eg -= (kd - 2) * 28;
                }
            }
        }
    }

    int score = (mg * p + eg * (24 - p)) / 24;

    // Endgame drawishness scaling (0 pawns for stronger side)
    if (score > 0 && !wp) {
        int w_mat = w_minors * 3 + w_rooks_cnt * 5 + popcount(wq) * 9;
        int b_mat = b_minors * 3 + b_rooks_cnt * 5 + popcount(bq) * 9;
        if (w_mat - b_mat <= 3) score /= 4;
    } else if (score < 0 && !bp) {
        int w_mat = w_minors * 3 + w_rooks_cnt * 5 + popcount(wq) * 9;
        int b_mat = b_minors * 3 + b_rooks_cnt * 5 + popcount(bq) * 9;
        if (b_mat - w_mat <= 3) score /= 4;
    }

    // Opposite-colored bishops endgame drawishness scaling
    if (p <= 4 && w_bishops_cnt == 1 && b_bishops_cnt == 1 && !wn && !bn && !wr && !br && !wq && !bq) {
        bool w_light = (wb & LIGHT_SQ_BB) != 0;
        bool b_light = (bb_p & LIGHT_SQ_BB) != 0;
        if (w_light != b_light) {
            int p_diff = std::abs(w_pawns_cnt - b_pawns_cnt);
            int total_passed = popcount(passed_w_bb | passed_b_bb);
            score = (p_diff <= 2 && total_passed <= 1) ? (score * 6 / 10) : (score * 85 / 100);
        }
    }

    // Wrong-colored bishop + rook pawn fortress & KBNK corner guidance
    if (p == 1 && !wn && !bn && !wr && !br && !wq && !bq) [[unlikely]] {
        if (score > 0 && w_bishops_cnt == 1 && !b_bishops_cnt && !bp && wp) {
            bool dark_b = !(wb & LIGHT_SQ_BB);
            if ((!(wp & ~Attacks::FileBB[0]) && dark_b &&
                 (bksq == SQ_A8 || bksq == SQ_B8 || bksq == SQ_A7 || bksq == SQ_B7)) ||
                (!(wp & ~Attacks::FileBB[7]) && !dark_b &&
                 (bksq == SQ_H8 || bksq == SQ_G8 || bksq == SQ_H7 || bksq == SQ_G7))) {
                score /= 8;
            }
        } else if (score < 0 && b_bishops_cnt == 1 && !w_bishops_cnt && !wp && bp) {
            bool dark_b = !(bb_p & LIGHT_SQ_BB);
            if ((!(bp & ~Attacks::FileBB[0]) && !dark_b &&
                 (wksq == SQ_A1 || wksq == SQ_B1 || wksq == SQ_A2 || wksq == SQ_B2)) ||
                (!(bp & ~Attacks::FileBB[7]) && dark_b &&
                 (wksq == SQ_H1 || wksq == SQ_G1 || wksq == SQ_H2 || wksq == SQ_G2))) {
                score /= 8;
            }
        }
    } else if (p == 2 && !(wp | bp) && !(wr | br | wq | bq)) [[unlikely]] {
        if (w_bishops_cnt == 1 && popcount(wn) == 1 && !bn && !b_bishops_cnt) {
            bool light_b = (wb & LIGHT_SQ_BB) != 0;
            int cd = light_b ? std::min(Attacks::ChebyshevDist[bksq][SQ_A8], Attacks::ChebyshevDist[bksq][SQ_H1])
                             : std::min(Attacks::ChebyshevDist[bksq][SQ_A1], Attacks::ChebyshevDist[bksq][SQ_H8]);
            score += (7 - cd) * 18;
        } else if (b_bishops_cnt == 1 && popcount(bn) == 1 && !wn && !w_bishops_cnt) {
            bool light_b = (bb_p & LIGHT_SQ_BB) != 0;
            int cd = light_b ? std::min(Attacks::ChebyshevDist[wksq][SQ_A8], Attacks::ChebyshevDist[wksq][SQ_H1])
                             : std::min(Attacks::ChebyshevDist[wksq][SQ_A1], Attacks::ChebyshevDist[wksq][SQ_H8]);
            score -= (7 - cd) * 18;
        }
    }

    // Trade discipline: smooth simplification when ahead >= +0.50 outside the opening
    if (p < 20 && std::abs(score) >= 50) {
        int simp = std::min((std::abs(score) - 50) / 4, (20 - p) * 2);
        score += (score > 0) ? simp : -simp;
    }

    // Endgame Mop-Up
    if (p <= 6 && std::abs(score) >= 300) [[unlikely]] {
        int win_k  = (score > 0) ? wksq : bksq;
        int lose_k = (score > 0) ? bksq : wksq;
        int center_dist = std::abs(file_of(lose_k) * 2 - 7) + std::abs(rank_of(lose_k) * 2 - 7);
        int k_dist = 14 - (std::abs(file_of(win_k) - file_of(lose_k)) + std::abs(rank_of(win_k) - rank_of(lose_k)));
        int mopup = center_dist * 10 + k_dist * 6;
        score += (score > 0) ? mopup : -mopup;
    }

    // 50-move damping
    if (b.halfmove > 10) [[unlikely]] {
        score = score * std::max(0, 115 - int(b.halfmove)) / 115;
    }

    return (b.stm == WHITE) ? score : -score;
}

} // namespace Destroyer::EvalV13
