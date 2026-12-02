#pragma once

#include <cstdint>
#include <cstring>
#include <immintrin.h>

#if defined(_MSC_VER)
    #include <intrin.h>
    #define FORCE_INLINE __forceinline
    #define LIKELY(x) (x)
    #define UNLIKELY(x) (x)
    #define PREFETCH(addr) _mm_prefetch(reinterpret_cast<const char*>(addr), _MM_HINT_T0)
#else
    #define FORCE_INLINE inline __attribute__((always_inline))
    #define LIKELY(x) __builtin_expect(!!(x), 1)
    #define UNLIKELY(x) __builtin_expect(!!(x), 0)
    #define PREFETCH(addr) __builtin_prefetch(addr)
#endif

namespace Destroyer {

using U64 = uint64_t;
using U32 = uint32_t;
using U16 = uint16_t;
using U8  = uint8_t;
using I32 = int32_t;
using I16 = int16_t;

constexpr int MAX_PLY   = 128;
constexpr int MAX_MOVES = 256;
constexpr int INF_SCORE = 32000;
constexpr int MATE_SCORE = 31000;
constexpr int MATE_IN_MAX = MATE_SCORE - MAX_PLY;
constexpr int NO_SCORE = 32001;

enum Color : int { WHITE = 0, BLACK = 1, COLOR_NB = 2 };

enum PieceType : int {
    NO_PIECE_TYPE = 0,
    PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6,
    PIECE_TYPE_NB = 7
};

enum Piece : int {
    NO_PIECE = 0,
    W_PAWN = 1, W_KNIGHT = 2, W_BISHOP = 3, W_ROOK = 4, W_QUEEN = 5, W_KING = 6,
    B_PAWN = 9, B_KNIGHT = 10, B_BISHOP = 11, B_ROOK = 12, B_QUEEN = 13, B_KING = 14,
    PIECE_NB = 16
};

FORCE_INLINE constexpr Color operator~(Color c) { return Color(c ^ 1); }
FORCE_INLINE constexpr Piece make_piece(Color c, PieceType pt) { return Piece((c << 3) | pt); }
FORCE_INLINE constexpr PieceType type_of(Piece p) { return PieceType(p & 7); }
FORCE_INLINE constexpr Color color_of(Piece p) { return Color(p >> 3); }

enum Square : int {
    SQ_A1, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1,
    SQ_A2, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2,
    SQ_A3, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3,
    SQ_A4, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4,
    SQ_A5, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5,
    SQ_A6, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6,
    SQ_A7, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7,
    SQ_A8, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8,
    SQ_NONE = 64,
    SQUARE_NB = 64
};

FORCE_INLINE constexpr int file_of(int sq) { return sq & 7; }
FORCE_INLINE constexpr int rank_of(int sq) { return sq >> 3; }
FORCE_INLINE constexpr int make_sq(int f, int r) { return (r << 3) | f; }
FORCE_INLINE constexpr int relative_rank(Color c, int sq) {
    return c == WHITE ? rank_of(sq) : (7 - rank_of(sq));
}
FORCE_INLINE constexpr int flip_sq(int sq) { return sq ^ 56; }

// Compact 32-bit Move encoding:
// bits 0-5:   from (0..63)
// bits 6-11:  to (0..63)
// bits 12-13: promo piece type - KNIGHT (0=N, 1=B, 2=R, 3=Q)
// bits 14-15: special flag (0=normal, 1=promotion, 2=en passant, 3=castling)
// bit 16:     capture flag (for fast move ordering)
using Move = U32;
constexpr Move MOVE_NONE = 0;

enum MoveFlag : U32 {
    MF_NORMAL    = 0,
    MF_PROMO     = 1 << 14,
    MF_ENPASSANT = 2 << 14,
    MF_CASTLE    = 3 << 14
};

FORCE_INLINE constexpr Move make_move(int from, int to) {
    return Move(from | (to << 6));
}

FORCE_INLINE constexpr Move make_capture(int from, int to) {
    return Move(from | (to << 6) | (1u << 16));
}

FORCE_INLINE constexpr Move make_special(int from, int to, MoveFlag flag, int promo_pt = KNIGHT, bool cap = false) {
    return Move(from | (to << 6) | ((promo_pt - KNIGHT) << 12) | flag | (cap ? (1u << 16) : 0u));
}

FORCE_INLINE constexpr int move_from(Move m) { return m & 63; }
FORCE_INLINE constexpr int move_to(Move m) { return (m >> 6) & 63; }
FORCE_INLINE constexpr int move_from_to(Move m) { return m & 4095; }
FORCE_INLINE constexpr MoveFlag move_flag(Move m) { return MoveFlag(m & (3u << 14)); }
FORCE_INLINE constexpr PieceType move_promo(Move m) { return PieceType(((m >> 12) & 3) + KNIGHT); }
FORCE_INLINE constexpr bool is_capture(Move m) { return (m & (1u << 16)) != 0; }
FORCE_INLINE constexpr bool is_promo(Move m) { return move_flag(m) == MF_PROMO; }
FORCE_INLINE constexpr bool is_tactical(Move m) { return is_capture(m) || is_promo(m); }

// Bitboard helpers using hardware intrinsics
FORCE_INLINE int popcount(U64 b) {
#if defined(_MSC_VER)
    return static_cast<int>(__popcnt64(b));
#else
    return __builtin_popcountll(b);
#endif
}

FORCE_INLINE int lsb(U64 b) {
#if defined(_MSC_VER)
    return static_cast<int>(_tzcnt_u64(b));
#else
    return __builtin_ctzll(b);
#endif
}

FORCE_INLINE int pop_lsb(U64& b) {
    int s = lsb(b);
    b = _blsr_u64(b);
    return s;
}

FORCE_INLINE U64 pext_u64(U64 val, U64 mask) {
    return _pext_u64(val, mask);
}

enum CastlingRight : U8 {
    NO_CASTLING = 0,
    WK_CASTLE = 1,
    WQ_CASTLE = 2,
    BK_CASTLE = 4,
    BQ_CASTLE = 8
};

} // namespace Destroyer
