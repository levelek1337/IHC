#pragma once

#include "types.h"
#include "attacks.h"
#include "eval_tables.h"
#include "zobrist.h"
#include <string>

namespace Destroyer {

struct UndoInfo {
    U64 key;
    U64 pawn_key;
    U64 minor_key;
    U64 non_pawn_key[2];
    int psqt_score;
    int phase;
    Piece captured;
    U8 castling;
    U8 ep_sq;
    U8 halfmove;
};

struct CheckInfo {
    U64 check_sq[PIECE_TYPE_NB];
    U64 dc_candidates;
    int eksq;
};

struct alignas(32) PawnEntry {
    U64 key = 0;
    U64 passed_w_bb = 0;
    U64 passed_b_bb = 0;
    int score_s = 0;
    U8 passed_w = 0;
    U8 passed_b = 0;
    U16 pad = 0;
};

struct PawnTable {
    static constexpr size_t SIZE = 16384;
    PawnEntry entries[SIZE]{};
    void clear() { std::memset(entries, 0, sizeof(entries)); }
};

struct EvalTable {
    static constexpr size_t SIZE = 16384;
    // Packed 64-bit entry: upper 48 bits = key >> 16, lower 16 bits = (uint16_t)(int16_t)eval
    U64 entries[SIZE]{};
    void clear() { std::memset(entries, 0, sizeof(entries)); }
    FORCE_INLINE bool probe(U64 key, int& out_eval) const {
        U64 e = entries[key & (SIZE - 1)];
        if (e && (e >> 16) == (key >> 16)) {
            out_eval = static_cast<I16>(e & 0xFFFFULL);
            return true;
        }
        return false;
    }
    FORCE_INLINE void store(U64 key, int ev) {
        entries[key & (SIZE - 1)] = (key & ~0xFFFFULL) | static_cast<U16>(static_cast<I16>(ev));
    }
};

inline constexpr U64 MINOR_KEY_MASK[PIECE_TYPE_NB] = {
    0ULL, 0ULL, ~0ULL, ~0ULL, 0ULL, 0ULL, ~0ULL
};

struct alignas(64) Board {
    U64 by_type[PIECE_TYPE_NB]{};
    U64 by_color[COLOR_NB]{};
    U64 occ = 0;
    Piece mailbox[64]{};

    Color stm = WHITE;
    U8 castling = 0;
    U8 ep_sq = SQ_NONE;
    U8 halfmove = 0;
    U16 fullmove = 1;

    U64 key = 0;
    U64 pawn_key = 0;
    U64 minor_key = 0;
    U64 non_pawn_key[2]{};
    int psqt_score = 0;
    int phase = 0;

    int game_ply = 0;
    UndoInfo undo_stack[1024]{};
    U64 key_history[1024]{};

    FORCE_INLINE U64 pieces(Color c, PieceType pt) const {
        return by_color[c] & by_type[pt];
    }

    FORCE_INLINE int king_sq(Color c) const {
        return lsb(pieces(c, KING));
    }

    void clear();
    void set_fen(const std::string& fen);
    std::string to_fen() const;

    FORCE_INLINE void put_piece(Piece p, int sq) {
        U64 bb = 1ULL << sq;
        Color c = color_of(p);
        PieceType pt = type_of(p);
        by_type[pt] |= bb;
        by_color[c] |= bb;
        occ |= bb;
        mailbox[sq] = p;
        U64 z = Zobrist::PSQ[p][sq];
        key ^= z;
        minor_key ^= z & MINOR_KEY_MASK[pt];
        if (pt == PAWN) pawn_key ^= z;
        else            non_pawn_key[c] ^= z;
        psqt_score += Eval::PSQT_S[p][sq];
        phase += Eval::PHASE_WEIGHT[pt];
    }

    FORCE_INLINE void remove_piece(Piece p, int sq) {
        U64 bb = 1ULL << sq;
        Color c = color_of(p);
        PieceType pt = type_of(p);
        by_type[pt] ^= bb;
        by_color[c] ^= bb;
        occ ^= bb;
        mailbox[sq] = NO_PIECE;
        U64 z = Zobrist::PSQ[p][sq];
        key ^= z;
        minor_key ^= z & MINOR_KEY_MASK[pt];
        if (pt == PAWN) pawn_key ^= z;
        else            non_pawn_key[c] ^= z;
        psqt_score -= Eval::PSQT_S[p][sq];
        phase -= Eval::PHASE_WEIGHT[pt];
    }

    FORCE_INLINE void move_piece(Piece p, int from, int to) {
        U64 bb = (1ULL << from) | (1ULL << to);
        Color c = color_of(p);
        PieceType pt = type_of(p);
        by_type[pt] ^= bb;
        by_color[c] ^= bb;
        occ ^= bb;
        mailbox[from] = NO_PIECE;
        mailbox[to] = p;
        U64 z = Zobrist::PSQ[p][from] ^ Zobrist::PSQ[p][to];
        key ^= z;
        minor_key ^= z & MINOR_KEY_MASK[pt];
        if (pt == PAWN) pawn_key ^= z;
        else            non_pawn_key[c] ^= z;
        psqt_score += Eval::PSQT_S[p][to] - Eval::PSQT_S[p][from];
    }

    FORCE_INLINE void unmake_put_piece(Piece p, int sq) {
        U64 bb = 1ULL << sq;
        by_type[type_of(p)] |= bb;
        by_color[color_of(p)] |= bb;
        occ |= bb;
        mailbox[sq] = p;
    }

    FORCE_INLINE void unmake_remove_piece(Piece p, int sq) {
        U64 bb = 1ULL << sq;
        by_type[type_of(p)] ^= bb;
        by_color[color_of(p)] ^= bb;
        occ ^= bb;
        mailbox[sq] = NO_PIECE;
    }

    FORCE_INLINE void unmake_move_piece(Piece p, int from, int to) {
        U64 bb = (1ULL << from) | (1ULL << to);
        by_type[type_of(p)] ^= bb;
        by_color[color_of(p)] ^= bb;
        occ ^= bb;
        mailbox[from] = NO_PIECE;
        mailbox[to] = p;
    }

    FORCE_INLINE bool is_sq_attacked_occ(int sq, Color by, U64 custom_occ) const {
        if (Attacks::PawnAttacks[~by][sq] & pieces(by, PAWN)) return true;
        if (Attacks::KnightAttacks[sq] & pieces(by, KNIGHT)) return true;
        if (Attacks::KingAttacks[sq] & pieces(by, KING)) return true;
        U64 queens = pieces(by, QUEEN);
        U64 bq = pieces(by, BISHOP) | queens;
        if ((Attacks::BishopEmpty[sq] & bq) && (Attacks::bishop_attacks(sq, custom_occ) & bq)) return true;
        U64 rq = pieces(by, ROOK) | queens;
        if ((Attacks::RookEmpty[sq] & rq) && (Attacks::rook_attacks(sq, custom_occ) & rq)) return true;
        return false;
    }

    FORCE_INLINE bool is_sq_attacked(int sq, Color by) const {
        return is_sq_attacked_occ(sq, by, occ);
    }

    FORCE_INLINE U64 attackers_to(int sq, Color by) const {
        U64 queens = pieces(by, QUEEN);
        return (Attacks::PawnAttacks[~by][sq] & pieces(by, PAWN)) |
               (Attacks::KnightAttacks[sq] & pieces(by, KNIGHT)) |
               (Attacks::KingAttacks[sq] & pieces(by, KING)) |
               (Attacks::bishop_attacks(sq, occ) & (pieces(by, BISHOP) | queens)) |
               (Attacks::rook_attacks(sq, occ) & (pieces(by, ROOK) | queens));
    }

    FORCE_INLINE bool in_check() const {
        return is_sq_attacked(king_sq(stm), ~stm);
    }

    FORCE_INLINE bool has_non_pawn_material(Color c) const {
        return (by_color[c] & (by_type[KNIGHT] | by_type[BISHOP] | by_type[ROOK] | by_type[QUEEN])) != 0;
    }

    FORCE_INLINE U64 compute_pinned(Color us) const {
        const Color them = ~us;
        const int ksq = king_sq(us);
        U64 pinned = 0;
        U64 snipers = ((Attacks::RookEmpty[ksq]   & (pieces(them, ROOK)   | pieces(them, QUEEN))) |
                       (Attacks::BishopEmpty[ksq] & (pieces(them, BISHOP) | pieces(them, QUEEN))));
        while (snipers) {
            int ssq = pop_lsb(snipers);
            U64 between = Attacks::BetweenBB[ksq][ssq] & occ;
            if (between && !(between & (between - 1))) {
                pinned |= (between & by_color[us]);
            }
        }
        return pinned;
    }

    FORCE_INLINE bool is_insufficient_material() const {
        if (phase > 1 || by_type[PAWN]) return false;
        return true;
    }

    FORCE_INLINE bool is_repetition() const {
        if (halfmove < 4) return false;
        int limit = (game_ply > halfmove) ? (game_ply - halfmove) : 0;
        for (int i = game_ply - 2; i >= limit; i -= 2) {
            if (key_history[i] == key) return true;
        }
        return false;
    }

    bool make_move(Move m);
    bool make_move_fast(Move m, bool in_chk, U64 pinned);
    void make_move_legal(Move m);
    void unmake_move(Move m);
    void make_null_move();
    void unmake_null_move();

    bool is_pseudo_legal(Move m) const;
    void init_check_info(CheckInfo& ci) const;
    bool gives_check(Move m, const CheckInfo& ci) const;
    bool gives_check(Move m) const;
    bool see_ge_slow(Move m, int threshold) const;
    FORCE_INLINE bool see_ge(Move m, int threshold) const {
        if (move_flag(m) != MF_NORMAL) return true;
        int swap = Eval::SEE_VALUE[type_of(mailbox[move_to(m)])] - threshold;
        if (swap < 0) return false;
        if (Eval::SEE_VALUE[type_of(mailbox[move_from(m)])] - swap <= 0) return true;
        return see_ge_slow(m, threshold);
    }
    int evaluate(PawnTable& pt_cache, int alpha = -INF_SCORE, int beta = INF_SCORE, bool* was_lazy = nullptr) const;
    int evaluate_fast(PawnTable& pt_cache) const;
    int evaluate() const;
};

} // namespace Destroyer
