#pragma once

#include "types.h"

namespace Destroyer::Zobrist {

inline U64 PSQ[PIECE_NB][64];
inline U64 Castling[16];
inline U64 EnPassant[8];
inline U64 Side;

inline U64 splitmix64(U64& state) {
    U64 z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

inline void init() {
    U64 seed = 0x123456789ABCDEF0ULL;
    std::memset(PSQ, 0, sizeof(PSQ));
    for (int c = 0; c < 2; ++c) {
        for (int pt = PAWN; pt <= KING; ++pt) {
            Piece p = make_piece(Color(c), PieceType(pt));
            for (int sq = 0; sq < 64; ++sq) {
                PSQ[p][sq] = splitmix64(seed);
            }
        }
    }
    for (int i = 0; i < 16; ++i) Castling[i] = splitmix64(seed);
    for (int i = 0; i < 8; ++i) EnPassant[i] = splitmix64(seed);
    Side = splitmix64(seed);
}

} // namespace Destroyer::Zobrist
