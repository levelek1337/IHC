#pragma once

#include "types.h"
#include <array>

namespace Destroyer::Attacks {

inline constexpr U64 FILE_A = 0x0101010101010101ULL;
inline constexpr U64 FILE_B = FILE_A << 1;
inline constexpr U64 FILE_C = FILE_A << 2;
inline constexpr U64 FILE_D = FILE_A << 3;
inline constexpr U64 FILE_E = FILE_A << 4;
inline constexpr U64 FILE_F = FILE_A << 5;
inline constexpr U64 FILE_G = FILE_A << 6;
inline constexpr U64 FILE_H = FILE_A << 7;

inline constexpr U64 RANK_1 = 0xFFULL;
inline constexpr U64 RANK_2 = RANK_1 << 8;
inline constexpr U64 RANK_3 = RANK_1 << 16;
inline constexpr U64 RANK_4 = RANK_1 << 24;
inline constexpr U64 RANK_5 = RANK_1 << 32;
inline constexpr U64 RANK_6 = RANK_1 << 40;
inline constexpr U64 RANK_7 = RANK_1 << 48;
inline constexpr U64 RANK_8 = RANK_1 << 56;

struct PextEntry {
    const U64* ptr;
    U64 mask;
};

inline U64 KnightAttacks[64];
inline U64 KingAttacks[64];
inline U64 KingZoneBB[64];
inline U64 RookEmpty[64];
inline U64 BishopEmpty[64];
inline U64 PawnAttacks[2][64];
inline U64 BetweenBB[64][64];
inline U64 LineBB[64][64];
inline U64 PassedPawnMask[2][64];
inline U64 BackwardPawnMask[2][64];
inline U64 FileBB[8];
inline U64 AdjacentFilesBB[8];
inline U8 ChebyshevDist[64][64];

inline PextEntry RookPext[64];
inline PextEntry BishopPext[64];
inline U64 RookTable[102400];
inline U64 BishopTable[5248];

FORCE_INLINE U64 bishop_attacks(int sq, U64 occ) {
    const PextEntry& e = BishopPext[sq];
    return e.ptr[pext_u64(occ, e.mask)];
}

FORCE_INLINE U64 rook_attacks(int sq, U64 occ) {
    const PextEntry& e = RookPext[sq];
    return e.ptr[pext_u64(occ, e.mask)];
}

FORCE_INLINE U64 queen_attacks(int sq, U64 occ) {
    return bishop_attacks(sq, occ) | rook_attacks(sq, occ);
}

FORCE_INLINE U64 sliding_attacks_slow(int sq, U64 occ, const int dirs[4][2]) {
    U64 attacks = 0;
    int r0 = rank_of(sq), f0 = file_of(sq);
    for (int d = 0; d < 4; ++d) {
        int r = r0 + dirs[d][0], f = f0 + dirs[d][1];
        while (r >= 0 && r < 8 && f >= 0 && f < 8) {
            int s = make_sq(f, r);
            attacks |= (1ULL << s);
            if (occ & (1ULL << s)) break;
            r += dirs[d][0];
            f += dirs[d][1];
        }
    }
    return attacks;
}

inline void init() {
    for (int f = 0; f < 8; ++f) FileBB[f] = FILE_A << f;
    for (int f = 0; f < 8; ++f) {
        AdjacentFilesBB[f] = (f > 0 ? FileBB[f - 1] : 0ULL) | (f < 7 ? FileBB[f + 1] : 0ULL);
    }

    for (int sq = 0; sq < 64; ++sq) {
        int r = rank_of(sq), f = file_of(sq);

        // Knight
        U64 kn = 0;
        constexpr int kdr[8] = {-2,-2,-1,-1, 1, 1, 2, 2};
        constexpr int kdf[8] = {-1, 1,-2, 2,-2, 2,-1, 1};
        for (int i = 0; i < 8; ++i) {
            int nr = r + kdr[i], nf = f + kdf[i];
            if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8) kn |= 1ULL << make_sq(nf, nr);
        }
        KnightAttacks[sq] = kn;

        // King
        U64 kg = 0;
        for (int dr = -1; dr <= 1; ++dr) {
            for (int df = -1; df <= 1; ++df) {
                if (dr == 0 && df == 0) continue;
                int nr = r + dr, nf = f + df;
                if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8) kg |= 1ULL << make_sq(nf, nr);
            }
        }
        KingAttacks[sq] = kg;

        // Extended King Zone (3x5 box around king for sacrifice/attack detection)
        U64 kz = kg | (1ULL << sq);
        for (int dr = -2; dr <= 2; ++dr) {
            for (int df = -1; df <= 1; ++df) {
                int nr = r + dr, nf = f + df;
                if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8) kz |= 1ULL << make_sq(nf, nr);
            }
        }
        KingZoneBB[sq] = kz;

        // Pawns
        U64 wp = 0, bp = 0;
        if (r < 7) {
            if (f > 0) wp |= 1ULL << make_sq(f - 1, r + 1);
            if (f < 7) wp |= 1ULL << make_sq(f + 1, r + 1);
        }
        if (r > 0) {
            if (f > 0) bp |= 1ULL << make_sq(f - 1, r - 1);
            if (f < 7) bp |= 1ULL << make_sq(f + 1, r - 1);
        }
        PawnAttacks[WHITE][sq] = wp;
        PawnAttacks[BLACK][sq] = bp;

        // Passed & backward pawn masks
        U64 wmask = 0, bmask = 0, wback = 0, bback = 0;
        U64 files = FileBB[f] | AdjacentFilesBB[f];
        for (int rr = r + 1; rr < 8; ++rr) wmask |= (RANK_1 << (rr * 8)) & files;
        for (int rr = r - 1; rr >= 0; --rr) bmask |= (RANK_1 << (rr * 8)) & files;
        for (int rr = 0; rr <= r; ++rr) wback |= (RANK_1 << (rr * 8)) & AdjacentFilesBB[f];
        for (int rr = r; rr < 8; ++rr)  bback |= (RANK_1 << (rr * 8)) & AdjacentFilesBB[f];
        PassedPawnMask[WHITE][sq] = wmask;
        PassedPawnMask[BLACK][sq] = bmask;
        BackwardPawnMask[WHITE][sq] = wback;
        BackwardPawnMask[BLACK][sq] = bback;
    }

    // PEXT tables
    constexpr int rdirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    constexpr int bdirs[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}};

    int r_offset = 0;
    int b_offset = 0;

    for (int sq = 0; sq < 64; ++sq) {
        int r = rank_of(sq), f = file_of(sq);

        // Rook mask (exclude outer edges unless on same rank/file)
        U64 edges = ((RANK_1 | RANK_8) & ~((RANK_1) << (r * 8))) |
                    ((FILE_A | FILE_H) & ~(FILE_A << f));
        U64 rmask = sliding_attacks_slow(sq, 0ULL, rdirs) & ~edges;
        RookPext[sq].mask = rmask;
        RookPext[sq].ptr  = &RookTable[r_offset];

        int rbits = popcount(rmask);
        int rsize = 1 << rbits;
        U64 subset = 0;
        for (int i = 0; i < rsize; ++i) {
            U64 idx = pext_u64(subset, rmask);
            RookTable[r_offset + idx] = sliding_attacks_slow(sq, subset, rdirs);
            subset = (subset - rmask) & rmask;
        }
        r_offset += rsize;

        // Bishop mask
        U64 bedges = RANK_1 | RANK_8 | FILE_A | FILE_H;
        U64 bmask = sliding_attacks_slow(sq, 0ULL, bdirs) & ~bedges;
        BishopPext[sq].mask = bmask;
        BishopPext[sq].ptr  = &BishopTable[b_offset];

        int bbits = popcount(bmask);
        int bsize = 1 << bbits;
        subset = 0;
        for (int i = 0; i < bsize; ++i) {
            U64 idx = pext_u64(subset, bmask);
            BishopTable[b_offset + idx] = sliding_attacks_slow(sq, subset, bdirs);
            subset = (subset - bmask) & bmask;
        }
        b_offset += bsize;
        RookEmpty[sq]   = sliding_attacks_slow(sq, 0ULL, rdirs);
        BishopEmpty[sq] = sliding_attacks_slow(sq, 0ULL, bdirs);
    }

    // BetweenBB, LineBB & ChebyshevDist
    for (int s1 = 0; s1 < 64; ++s1) {
        for (int s2 = 0; s2 < 64; ++s2) {
            int df = file_of(s1) - file_of(s2); if (df < 0) df = -df;
            int dr = rank_of(s1) - rank_of(s2); if (dr < 0) dr = -dr;
            ChebyshevDist[s1][s2] = static_cast<U8>(df > dr ? df : dr);
            BetweenBB[s1][s2] = 0;
            LineBB[s1][s2] = 0;
            if (s1 == s2) continue;
            if (bishop_attacks(s1, 0ULL) & (1ULL << s2)) {
                LineBB[s1][s2] = (bishop_attacks(s1, 0ULL) & bishop_attacks(s2, 0ULL)) | (1ULL << s1) | (1ULL << s2);
                BetweenBB[s1][s2] = bishop_attacks(s1, 1ULL << s2) & bishop_attacks(s2, 1ULL << s1);
            } else if (rook_attacks(s1, 0ULL) & (1ULL << s2)) {
                LineBB[s1][s2] = (rook_attacks(s1, 0ULL) & rook_attacks(s2, 0ULL)) | (1ULL << s1) | (1ULL << s2);
                BetweenBB[s1][s2] = rook_attacks(s1, 1ULL << s2) & rook_attacks(s2, 1ULL << s1);
            }
        }
    }
}

} // namespace Destroyer::Attacks
