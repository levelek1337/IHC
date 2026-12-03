#pragma once

#include "movegen.h"

namespace Destroyer {

// Staged MovePicker:
// Stage 0: TT move (no movegen!)
// Stage 1: Generate & score captures/promos
// Stage 2: Yield good captures (SEE >= 0)
// Stage 3: Generate & score quiets
// Stage 4: Yield killers, countermove, and quiets
// Stage 5: Yield bad captures (SEE < 0)

struct MovePicker {
    enum Stage : int {
        STAGE_TT = 0,
        STAGE_GEN_CAPS = 1,
        STAGE_GOOD_CAPS = 2,
        STAGE_KILLER0 = 3,
        STAGE_KILLER1 = 4,
        STAGE_COUNTERMOVE = 5,
        STAGE_GEN_QUIETS = 6,
        STAGE_QUIETS = 7,
        STAGE_BAD_CAPS = 8,
        STAGE_DONE = 9
    };

    const Board& board;
    Move tt_move;
    Move k0, k1, cm;
    const int (*main_hist)[64][64];
    const I16 (*ch1)[64]; // 1-ply continuation history slice [moved_piece][to]
    const I16 (*ch2)[64]; // 2-ply continuation history slice [moved_piece][to]
    const I16 (*ch4)[64]; // 4-ply continuation history slice [moved_piece][to]
    const I16 (*ch6)[64]; // 6-ply continuation history slice [moved_piece][to]
    const int* low_ply_hist; // low-ply history for ply < 4 [from_to]
    const int (*cap_hist)[64][PIECE_TYPE_NB];
    bool captures_only;
    bool skip_quiets = false;
    int last_score = 0;
    Stage stage;

    MoveList list;
    LegalInfo legal_info;
    Move bad_caps[32];
    int bad_cap_count = 0;
    int bad_cap_idx = 0;
    int list_idx = 0;

    FORCE_INLINE MovePicker(
        const Board& b, Move ttm, Move killer0, Move killer1, Move counterm,
        const int (*mh)[64][64], const I16 (*c1)[64], const I16 (*c2)[64],
        const I16 (*c4)[64], const I16 (*c6)[64], const int* lph,
        const int (*ch)[64][PIECE_TYPE_NB], bool qsearch = false)
        : board(b), tt_move(ttm), k0(killer0), k1(killer1), cm(counterm),
          main_hist(mh), ch1(c1), ch2(c2), ch4(c4), ch6(c6), low_ply_hist(lph),
          cap_hist(ch), captures_only(qsearch)
    {
        if (tt_move != MOVE_NONE && (!qsearch || is_tactical(tt_move)) && board.is_pseudo_legal(tt_move)) {
            stage = STAGE_TT;
        } else {
            tt_move = MOVE_NONE;
            stage = STAGE_GEN_CAPS;
        }
    }

    FORCE_INLINE Move pick_next_from(MoveList& list, int& idx) {
        const int n = list.count;
        if (idx >= n) return MOVE_NONE;
        int best_i = idx;
        int best_s = list.scores[idx];
        int i = idx + 1;

        // Single-pass AVX2 branchless 8-wide argmax (use for n - i >= 28 to avoid store-forwarding stalls on small lists)
        if (n - i >= 28) {
            __m256i vmax = _mm256_set1_epi32(best_s);
            __m256i vidx = _mm256_set1_epi32(best_i);
            __m256i vcur = _mm256_setr_epi32(i, i + 1, i + 2, i + 3, i + 4, i + 5, i + 6, i + 7);
            const __m256i vstep = _mm256_set1_epi32(8);
            for (; i + 8 <= n; i += 8) {
                __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(&list.scores[i]));
                __m256i cmp = _mm256_cmpgt_epi32(v, vmax);
                vmax = _mm256_blendv_epi8(vmax, v, cmp);
                vidx = _mm256_blendv_epi8(vidx, vcur, cmp);
                vcur = _mm256_add_epi32(vcur, vstep);
            }
            alignas(32) int mvals[8];
            alignas(32) int midxs[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(mvals), vmax);
            _mm256_store_si256(reinterpret_cast<__m256i*>(midxs), vidx);
            for (int k = 0; k < 8; ++k) {
                if (mvals[k] > best_s) {
                    best_s = mvals[k];
                    best_i = midxs[k];
                }
            }
        }

        for (; i < n; ++i) {
            if (list.scores[i] > best_s) {
                best_s = list.scores[i];
                best_i = i;
            }
        }
        if (best_i != idx) {
            std::swap(list.moves[idx], list.moves[best_i]);
            std::swap(list.scores[idx], list.scores[best_i]);
        }
        last_score = list.scores[idx];
        return list.moves[idx++];
    }

    FORCE_INLINE bool is_bad_capture() const { return stage == STAGE_BAD_CAPS; }
    FORCE_INLINE bool is_guaranteed_legal() const {
        return stage == STAGE_GOOD_CAPS || stage == STAGE_QUIETS || stage == STAGE_BAD_CAPS;
    }

    inline Move next() {
        switch (stage) {
            case STAGE_TT:
                stage = STAGE_GEN_CAPS;
                last_score = 20000000;
                return tt_move;

            case STAGE_GEN_CAPS: {
                if (!legal_info.computed) init_legal_info(board, legal_info);
                generate_legal_moves<true, false>(board, list, &legal_info);
                bad_cap_count = 0;
                list_idx = 0;
                for (int i = 0; i < list.count; ++i) {
                    Move m = list.moves[i];
                    if (m == tt_move) {
                        list.moves[i--] = list.moves[--list.count];
                        continue;
                    }
                    Piece att = board.mailbox[move_from(m)];
                    Piece vic = (move_flag(m) == MF_ENPASSANT) ? make_piece(~board.stm, PAWN) : board.mailbox[move_to(m)];
                    int mvvlva = Eval::SEE_VALUE[type_of(vic)] * 16 - Eval::SEE_VALUE[type_of(att)];
                    if (cap_hist) mvvlva += cap_hist[att][move_to(m)][type_of(vic)] / 4;
                    if (is_promo(m)) mvvlva += 10000 + move_promo(m) * 100;
                    list.scores[i] = mvvlva;
                }
                stage = STAGE_GOOD_CAPS;
                [[fallthrough]];
            }

            case STAGE_GOOD_CAPS: {
                while (list_idx < list.count) {
                    Move m = pick_next_from(list, list_idx);
                    if (is_promo(m) || board.see_ge(m, 0)) {
                        return m;
                    }
                    if (!captures_only && bad_cap_count < 32) bad_caps[bad_cap_count++] = m;
                }
                if (captures_only) {
                    stage = STAGE_DONE;
                    return MOVE_NONE;
                }
                stage = STAGE_KILLER0;
                [[fallthrough]];
            }

            case STAGE_KILLER0: {
                stage = STAGE_KILLER1;
                if (!skip_quiets && k0 != MOVE_NONE && k0 != tt_move && board.is_pseudo_legal(k0)) {
                    last_score = 10000000;
                    return k0;
                }
                [[fallthrough]];
            }

            case STAGE_KILLER1: {
                stage = STAGE_COUNTERMOVE;
                if (!skip_quiets && k1 != MOVE_NONE && k1 != tt_move && k1 != k0 && board.is_pseudo_legal(k1)) {
                    last_score = 9000000;
                    return k1;
                }
                [[fallthrough]];
            }

            case STAGE_COUNTERMOVE: {
                stage = STAGE_GEN_QUIETS;
                if (!skip_quiets && cm != MOVE_NONE && cm != tt_move && cm != k0 && cm != k1 && board.is_pseudo_legal(cm)) {
                    last_score = 8000000;
                    return cm;
                }
                [[fallthrough]];
            }

            case STAGE_GEN_QUIETS: {
                if (skip_quiets) {
                    stage = STAGE_BAD_CAPS;
                    return next();
                }
                if (!legal_info.computed) init_legal_info(board, legal_info);
                generate_legal_moves<false, true>(board, list, &legal_info);
                int write = 0;
                for (int i = 0; i < list.count; ++i) {
                    Move m = list.moves[i];
                    if (m == tt_move || m == k0 || m == k1 || m == cm) continue;
                    Piece p = board.mailbox[move_from(m)];
                    int to = move_to(m);
                    int sc = main_hist[board.stm][move_from(m)][to];
                    if (ch1) sc += ch1[p][to];
                    if (ch2) sc += ch2[p][to];
                    if (ch4) sc += ch4[p][to] / 2;
                    if (ch6) sc += ch6[p][to] / 2;
                    if (low_ply_hist) sc += low_ply_hist[move_from_to(m)] * 2;
                    list.moves[write] = m;
                    list.scores[write] = sc;
                    ++write;
                }
                list.count = write;
                list_idx = 0;
                stage = STAGE_QUIETS;
                [[fallthrough]];
            }

            case STAGE_QUIETS: {
                if (!skip_quiets) {
                    Move m = pick_next_from(list, list_idx);
                    if (m != MOVE_NONE) return m;
                }
                stage = STAGE_BAD_CAPS;
                [[fallthrough]];
            }

            case STAGE_BAD_CAPS: {
                if (bad_cap_idx < bad_cap_count) {
                    return bad_caps[bad_cap_idx++];
                }
                stage = STAGE_DONE;
                [[fallthrough]];
            }

            case STAGE_DONE:
            default:
                return MOVE_NONE;
        }
    }
};

} // namespace Destroyer
