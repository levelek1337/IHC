#pragma once

#include "types.h"
#include "attacks.h"
#include "eval_weights.h"
#include <cstring>
#include <vector>

namespace Destroyer::Eval {

// Tuned piece values (MG, EG) - keeps Minor Pieces ~3.6-4.0x Pawns so Knights/Bishops are never traded for 2 pawns
inline constexpr int MG_VALUE[PIECE_TYPE_NB] = { 0,  85, 345, 370, 500, 1035, 0 };
inline constexpr int EG_VALUE[PIECE_TYPE_NB] = { 0, 105, 385, 410, 585, 1090, 0 };
inline constexpr int PHASE_WEIGHT[PIECE_TYPE_NB] = { 0, 0, 1, 1, 2, 4, 0 };

// SEE piece values
inline constexpr int SEE_VALUE[PIECE_TYPE_NB] = { 0, 100, 320, 330, 500, 950, 20000 };

// PeSTO Piece-Square Tables (from White's perspective, A8..H8 down to A1..H1)
inline constexpr int MG_PST[7][64] = {
    {},
    // PAWN
    {
         0,   0,   0,   0,   0,   0,   0,   0,
        98, 134,  61,  95,  68, 126,  34,  45,
        20,  22,  26,  31,  65,  56,  25,  16,
       -14,  13,   6,  21,  23,  12,  17, -23,
       -27,  -2,  -5,  12,  17,   6,  10, -25,
       -26,  -4,  -4, -10,   3,   3,  33, -12,
       -26,  -1, -20, -23, -15,  24,  38, -12,
         0,   0,   0,   0,   0,   0,   0,   0
    },
    // KNIGHT
    {
      -167, -89, -34, -49,  61, -97, -15, -107,
       -73, -41,  72,  36,  23,  62,   7,  -17,
       -47,  60,  37,  65,  84, 129,  73,   44,
        -9,  17,  19,  53,  37,  69,  18,   22,
       -13,   4,  16,  13,  28,  19,  21,   -8,
       -23,  -9,  12,  10,  19,  17,  25,  -16,
       -29, -53, -12,  -3,  -1,  18, -14,  -19,
      -105, -21, -58, -33, -17, -28, -19,  -23
    },
    // BISHOP
    {
       -29,   4, -82, -37, -25, -42,   7,  -8,
       -26,  16, -18, -13,  30,  59,  18, -47,
       -16,  37,  43,  40,  35,  50,  37,  -2,
        -4,   5,  19,  50,  37,  37,   7,  -2,
        -6,  13,  13,  26,  34,  12,  10,   4,
         0,  22,  15,  15,  14,  27,  18,  10,
         4,  15,  16,   0,   7,  21,  33,   1,
       -33,  -3, -14, -21, -13, -12, -39, -21
    },
    // ROOK
    {
        32,  42,  32,  51,  63,   9,  31,  43,
        27,  32,  58,  62,  80,  67,  26,  44,
        -5,  19,  26,  36,  17,  45,  61,  16,
       -24, -11,   7,  26,  24,  35,  -8, -20,
       -36, -26, -12,  -1,   9,  -7,   6, -23,
       -45, -25, -16, -17,   3,   0,  -5, -33,
       -44, -16, -20,  -9,  -1,  11,  -6, -71,
       -19, -13,   1,  17,  16,   7, -37, -26
    },
    // QUEEN
    {
       -28,   0,  29,  12,  59,  44,  43,  45,
       -24, -39,  -5,   1, -16,  57,  28,  54,
       -13, -17,   7,   8,  29,  56,  47,  57,
       -27, -27, -16, -16,  -1,  17,  -2,   1,
        -9, -26,  -9, -10,  -2,  -4,   3,  -3,
       -14,   2, -11,  -2,  -5,   2,  14,   5,
       -35,  -8,  11,   2,   8,  15,  -3,   1,
        -1, -18,  -9,  10, -15, -25, -31, -50
    },
    // KING
    {
       -65,  23,  16, -15, -56, -34,   2,  13,
        29,  -1, -20,  -7,  -8,  -4, -38, -29,
        -9,  24,   2, -16, -20,   6,  22, -22,
       -17, -20, -12, -27, -30, -25, -14, -36,
       -49,  -1, -27, -39, -46, -44, -33, -51,
       -14, -14, -22, -46, -44, -30, -15, -27,
         1,   7,  -8, -64, -43, -16,   9,   8,
       -15,  36,  12, -54,   8, -28,  24,  14
    }
};

inline constexpr int EG_PST[7][64] = {
    {},
    // PAWN
    {
         0,   0,   0,   0,   0,   0,   0,   0,
       178, 173, 158, 134, 147, 132, 165, 187,
        94, 100,  85,  67,  56,  53,  82,  84,
        32,  24,  13,   5,  -2,   4,  17,  17,
        13,   9,  -3,  -7,  -7,  -8,   3,  -1,
         4,   7,  -6,   1,   0,  -5,  -1,  -8,
        13,   8,   8,  10,  13,   0,   2,  -7,
         0,   0,   0,   0,   0,   0,   0,   0
    },
    // KNIGHT
    {
       -58, -38, -13, -28, -31, -27, -63, -99,
       -25,  -8, -25,  -2,  -9, -25, -24, -52,
       -24, -20,  10,   9,  -1,  -9, -19, -41,
       -17,   3,  22,  22,  22,  11,   8, -18,
       -18,  -6,  16,  25,  16,  17,   4, -18,
       -23,  -3,  -1,  15,  10,  -3, -20, -22,
       -42, -20, -10,  -5,  -2, -20, -23, -44,
       -29, -51, -23, -15, -22, -18, -50, -64
    },
    // BISHOP
    {
       -14, -21, -11,  -8,  -7,  -9, -17, -24,
        -8,  -4,   7, -12,  -3, -13,  -4, -14,
         2,  -8,   0,  -1,  -2,   6,   0,   4,
        -3,   9,  12,   9,  14,  10,   3,   2,
        -6,   3,  13,  19,   7,  10,  -3,  -9,
       -12,  -3,   8,  10,  13,   3,  -7, -15,
       -14, -18,  -7,  -1,   4,  -9, -15, -27,
       -23,  -9, -23,  -5,  -9, -16,  -5, -17
    },
    // ROOK
    {
        13,  10,  18,  15,  12,  12,   8,   5,
        11,  13,  13,  11, -3,   3,   8,   3,
         7,   7,   7,   5,   4,  -3,  -5,  -3,
         4,   3,  13,   1,   2,   1,  -1,   2,
         3,   5,   8,   4,  -5,  -6,  -8, -11,
        -4,   0,  -5,  -1,  -7, -12,  -8, -16,
        -6,  -6,   0,   2,  -9,  -9, -11,  -3,
        -9,   2,   3,  -1,  -5, -13,   4, -20
    },
    // QUEEN
    {
        -9,  22,  22,  27,  27,  19,  10,  20,
       -17,  20,  32,  41,  58,  25,  30,   0,
       -20,   6,   9,  49,  47,  35,  19,   9,
         3,  22,  24,  45,  57,  40,  57,  36,
       -18,  28,  19,  47,  31,  34,  39,  23,
       -16, -27,  15,   6,   9,  17,  10,   5,
       -22, -23, -30, -16, -16, -23, -36, -32,
       -33, -28, -22, -43,  -5, -32, -20, -41
    },
    // KING
    {
       -74, -35, -18, -18, -11,  15,   4, -17,
       -12,  17,  14,  17,  17,  38,  23,  11,
        10,  17,  23,  15,  20,  45,  44,  13,
        -8,  22,  24,  27,  26,  33,  26,   3,
       -18,  -4,  21,  24,  27,  23,   9, -11,
       -19,  -3,  11,  21,  23,  16,   7,  -9,
       -27, -11,   4,  13,  14,   4,  -5, -17,
       -53, -33, -21, -11, -28, -14, -24, -43
    }
};

// Precomputed [PIECE_NB][64] tables (signed from White's perspective)
inline int PSQT_MG[PIECE_NB][64];
inline int PSQT_EG[PIECE_NB][64];
inline int PSQT_S[PIECE_NB][64];

// L1-resident 24 KB exact KPK bitbase: [atk_stm (0=atk,1=def)][pidx 0..23][def_k 0..63] bitmask of atk_k
alignas(64) inline U64 KPK_WIN[2][24][64];

FORCE_INLINE bool is_kpk_win(bool atk_stm, int ak, int dk, int p) {
    if (file_of(p) >= 4) { p ^= 7; ak ^= 7; dk ^= 7; }
    int pidx = (rank_of(p) - 1) * 4 + file_of(p);
    return (KPK_WIN[atk_stm ? 0 : 1][pidx][dk] & (1ULL << ak)) != 0;
}

inline void init_kpk_table() {
    std::memset(KPK_WIN, 0, sizeof(KPK_WIN));
    constexpr int SZ = 2 * 24 * 64 * 64;
    std::vector<uint8_t> st(SZ, 0);
    auto idx = [](int s, int p, int dk, int ak) -> int {
        return (((s * 24 + p) * 64 + dk) * 64 + ak);
    };
    auto pidx_to_sq = [](int pidx) -> int {
        return make_sq(pidx & 3, (pidx >> 2) + 1);
    };

    for (int p = 0; p < 24; ++p) {
        int wp = pidx_to_sq(p);
        U64 patt = Attacks::PawnAttacks[WHITE][wp];
        for (int dk = 0; dk < 64; ++dk) {
            for (int ak = 0; ak < 64; ++ak) {
                if (ak == dk || ak == wp || dk == wp || Attacks::ChebyshevDist[ak][dk] <= 1) {
                    st[idx(0, p, dk, ak)] = 3;
                    st[idx(1, p, dk, ak)] = 3;
                    continue;
                }
                if (patt & (1ULL << dk)) {
                    st[idx(0, p, dk, ak)] = 3;
                }
            }
        }
    }

    for (int p = 0; p < 24; ++p) {
        int wp = pidx_to_sq(p);
        int r = rank_of(wp);
        U64 patt = Attacks::PawnAttacks[WHITE][wp];
        for (int dk = 0; dk < 64; ++dk) {
            for (int ak = 0; ak < 64; ++ak) {
                if (st[idx(0, p, dk, ak)] == 0 && r == 6) {
                    int promo = wp + 8;
                    if (promo != ak && promo != dk &&
                        (Attacks::ChebyshevDist[promo][dk] > 1 || Attacks::ChebyshevDist[promo][ak] == 1)) {
                        st[idx(0, p, dk, ak)] = 2;
                    }
                }
                if (st[idx(1, p, dk, ak)] == 0) {
                    U64 legal_dk = Attacks::KingAttacks[dk] & ~Attacks::KingAttacks[ak] & ~patt;
                    if (Attacks::ChebyshevDist[dk][wp] == 1 && Attacks::ChebyshevDist[ak][wp] == 1) {
                        legal_dk &= ~(1ULL << wp);
                    }
                    if (!legal_dk) {
                        st[idx(1, p, dk, ak)] = 1;
                    } else if ((legal_dk & (1ULL << wp)) != 0) {
                        st[idx(1, p, dk, ak)] = 1;
                    }
                }
            }
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (int p = 0; p < 24; ++p) {
            int wp = pidx_to_sq(p);
            int r = rank_of(wp);
            U64 patt = Attacks::PawnAttacks[WHITE][wp];
            for (int dk = 0; dk < 64; ++dk) {
                for (int ak = 0; ak < 64; ++ak) {
                    if (st[idx(0, p, dk, ak)] == 0) {
                        bool any_win = false;
                        bool all_draw = true;
                        U64 ak_moves = Attacks::KingAttacks[ak] & ~Attacks::KingAttacks[dk] & ~(1ULL << wp);
                        while (ak_moves) {
                            int to = pop_lsb(ak_moves);
                            uint8_t child = st[idx(1, p, dk, to)];
                            if (child == 2) { any_win = true; break; }
                            if (child != 1) all_draw = false;
                        }
                        if (!any_win && r < 6 && wp + 8 != ak && wp + 8 != dk) {
                            uint8_t child = st[idx(1, p + 4, dk, ak)];
                            if (child == 2) any_win = true;
                            else if (child != 1) all_draw = false;
                            if (!any_win && r == 1 && wp + 16 != ak && wp + 16 != dk) {
                                uint8_t child2 = st[idx(1, p + 8, dk, ak)];
                                if (child2 == 2) any_win = true;
                                else if (child2 != 1) all_draw = false;
                            }
                        }
                        if (any_win) { st[idx(0, p, dk, ak)] = 2; changed = true; }
                        else if (all_draw) { st[idx(0, p, dk, ak)] = 1; changed = true; }
                    }
                    if (st[idx(1, p, dk, ak)] == 0) {
                        bool any_draw = false;
                        bool all_win = true;
                        U64 legal_dk = Attacks::KingAttacks[dk] & ~Attacks::KingAttacks[ak] & ~patt;
                        if (Attacks::ChebyshevDist[dk][wp] == 1 && Attacks::ChebyshevDist[ak][wp] == 1) {
                            legal_dk &= ~(1ULL << wp);
                        }
                        while (legal_dk) {
                            int to = pop_lsb(legal_dk);
                            if (to == wp) { any_draw = true; break; }
                            uint8_t child = st[idx(0, p, to, ak)];
                            if (child == 1) { any_draw = true; break; }
                            if (child != 2) all_win = false;
                        }
                        if (any_draw) { st[idx(1, p, dk, ak)] = 1; changed = true; }
                        else if (all_win) { st[idx(1, p, dk, ak)] = 2; changed = true; }
                    }
                }
            }
        }
    }

    for (int s = 0; s < 2; ++s) {
        for (int p = 0; p < 24; ++p) {
            for (int dk = 0; dk < 64; ++dk) {
                U64 mask = 0ULL;
                for (int ak = 0; ak < 64; ++ak) {
                    if (st[idx(s, p, dk, ak)] == 2) mask |= (1ULL << ak);
                }
                KPK_WIN[s][p][dk] = mask;
            }
        }
    }
}

inline void init_tables() {
    init_kpk_table();
    std::memset(PSQT_MG, 0, sizeof(PSQT_MG));
    std::memset(PSQT_EG, 0, sizeof(PSQT_EG));
    std::memset(PSQT_S,  0, sizeof(PSQT_S));
    for (int pt = PAWN; pt <= KING; ++pt) {
        for (int sq = 0; sq < 64; ++sq) {
            int wmg, weg, bmg, beg;
            if constexpr (EvalV13::USE_TUNED_WEIGHTS) {
                wmg =  EvalV13::W_MG[(pt - 1) * 64 + sq];
                weg =  EvalV13::W_EG[(pt - 1) * 64 + sq];
                bmg = -EvalV13::W_MG[(pt - 1) * 64 + flip_sq(sq)];
                beg = -EvalV13::W_EG[(pt - 1) * 64 + flip_sq(sq)];
            } else {
                int w_idx = flip_sq(sq);
                int b_idx = sq;
                wmg =  (MG_VALUE[pt] + MG_PST[pt][w_idx]);
                weg =  (EG_VALUE[pt] + EG_PST[pt][w_idx]);
                bmg = -(MG_VALUE[pt] + MG_PST[pt][b_idx]);
                beg = -(EG_VALUE[pt] + EG_PST[pt][b_idx]);
            }
            Piece wp = make_piece(WHITE, PieceType(pt));
            Piece bp = make_piece(BLACK, PieceType(pt));
            PSQT_MG[wp][sq] = wmg;
            PSQT_EG[wp][sq] = weg;
            PSQT_S[wp][sq]  = static_cast<int>(static_cast<uint32_t>(weg) << 16) + wmg;
            PSQT_MG[bp][sq] = bmg;
            PSQT_EG[bp][sq] = beg;
            PSQT_S[bp][sq]  = static_cast<int>(static_cast<uint32_t>(beg) << 16) + bmg;
        }
    }
}

} // namespace Destroyer::Eval
