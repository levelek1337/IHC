#include "search.h"
#include <iostream>
#include <cmath>
#include <algorithm>
#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

namespace Destroyer {

static FORCE_INLINE int score_to_tt(int score, int ply) {
    if (score >= MATE_IN_MAX)  return score + ply;
    if (score <= -MATE_IN_MAX) return score - ply;
    return score;
}

static FORCE_INLINE int score_from_tt(int score, int ply) {
    if (score >= MATE_IN_MAX)  return score - ply;
    if (score <= -MATE_IN_MAX) return score + ply;
    return score;
}

static FORCE_INLINE void update_history(int& entry, int bonus, int max_val = 16384) {
    int clamped = std::clamp(bonus, -max_val, max_val);
    entry += clamped - entry * std::abs(clamped) / max_val;
}

static FORCE_INLINE void update_cont_history(I16& entry, int bonus, int max_val = 16384) {
    int clamped = std::clamp(bonus, -max_val, max_val);
    int v = entry + clamped - static_cast<int>(entry) * std::abs(clamped) / max_val;
    entry = static_cast<I16>(std::clamp(v, -max_val, max_val));
}

void SearchEngine::init() {
    for (int d = 1; d < 64; ++d) {
        for (int m = 1; m < 64; ++m) {
            LMR_TABLE[d][m] = static_cast<int>((0.80 + std::log(d) * std::log(m) / 2.15) * 1024.0);
        }
    }
    ensure_pool();
}

SearchEngine::~SearchEngine() {
    {
        std::lock_guard<std::mutex> lk(pool_mtx_);
        exit_pool_ = true;
    }
    pool_cv_.notify_all();
    for (auto& t : worker_threads_) {
        if (t.joinable()) t.join();
    }
}

void SearchEngine::ensure_pool() {
    while (static_cast<int>(thread_pool_.size()) < num_threads_) {
        int id = static_cast<int>(thread_pool_.size());
        auto td = std::make_unique<ThreadData>();
        td->thread_id = id;
        thread_pool_.push_back(std::move(td));
        if (id > 0) {
            worker_threads_.emplace_back([this, id]() {
#if defined(_WIN32)
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
                uint64_t my_gen = 0;
                while (true) {
                    int max_d = 0;
                    {
                        std::unique_lock<std::mutex> lk(pool_mtx_);
                        pool_cv_.wait(lk, [&]() {
                            return exit_pool_ || (search_gen_ > my_gen && id < active_target_threads_);
                        });
                        if (exit_pool_) return;
                        my_gen = search_gen_;
                        max_d = search_max_d_;
                    }
                    worker_loop(*thread_pool_[id], max_d, false, true);
                    {
                        std::lock_guard<std::mutex> lk(pool_mtx_);
                        if (--active_helpers_ == 0) done_cv_.notify_one();
                    }
                }
            });
        }
    }
}

void SearchEngine::set_threads(int n) {
    num_threads_ = std::max(1, std::min(n, 512));
    ensure_pool();
}

void SearchEngine::clear_state() {
    for (auto& td : thread_pool_) {
        td->clear_heuristics();
    }
}

void SearchEngine::stop() {
    stop_flag_.store(true, std::memory_order_relaxed);
}

FORCE_INLINE int SearchEngine::correct_eval(const ThreadData& td, const Board& b, const SearchStack* ss, int raw_eval) const {
    int p_corr  = td.corr_history[b.stm][b.pawn_key & 16383];
    int m_corr  = td.minor_corr_history[b.stm][b.minor_key & 16383];
    int nw_corr = td.np_corr_history[b.stm][WHITE][b.non_pawn_key[WHITE] & 16383];
    int nb_corr = td.np_corr_history[b.stm][BLACK][b.non_pawn_key[BLACK] & 16383];
    int c1_corr = ((ss - 1)->move != MOVE_NONE) ? td.cont_corr1[b.stm][(ss - 1)->moved_piece][move_to((ss - 1)->move)] : 0;
    int c2_corr = ((ss - 2)->move != MOVE_NONE) ? td.cont_corr2[b.stm][(ss - 2)->moved_piece][move_to((ss - 2)->move)] : 0;
    int corr = (p_corr * 2 + m_corr + nw_corr + nb_corr + (c1_corr + c2_corr) / 2) / 768;
    return std::clamp(raw_eval + corr, -MATE_IN_MAX + 1, MATE_IN_MAX - 1);
}

FORCE_INLINE void SearchEngine::update_correction(ThreadData& td, const Board& b, const SearchStack* ss, int diff, int depth) {
    int clamped = std::clamp(diff, -256, 256);
    int w = std::min(depth + 1, 16);
    auto upd = [&](int& entry) {
        entry = (entry * (256 - w) + clamped * 256 * w) / 256;
        entry = std::clamp(entry, -16384, 16384);
    };
    upd(td.corr_history[b.stm][b.pawn_key & 16383]);
    upd(td.minor_corr_history[b.stm][b.minor_key & 16383]);
    upd(td.np_corr_history[b.stm][WHITE][b.non_pawn_key[WHITE] & 16383]);
    upd(td.np_corr_history[b.stm][BLACK][b.non_pawn_key[BLACK] & 16383]);
    if ((ss - 1)->move != MOVE_NONE) upd(td.cont_corr1[b.stm][(ss - 1)->moved_piece][move_to((ss - 1)->move)]);
    if ((ss - 2)->move != MOVE_NONE) upd(td.cont_corr2[b.stm][(ss - 2)->moved_piece][move_to((ss - 2)->move)]);
}

FORCE_INLINE int SearchEngine::draw_value(const ThreadData&) const {
    return 0; // Solid draw handling against stronger opponents (no self-sabotaging contempt)
}

FORCE_INLINE bool SearchEngine::check_time(ThreadData& td) {
    if ((td.nodes & 4095ULL) != 0) [[likely]] return false;
    if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return true;
    if (node_limit_ && td.thread_id == 0 && td.nodes >= node_limit_) {
        stop_flag_.store(true, std::memory_order_relaxed);
        return true;
    }
    if (hard_limit_ms_ > 0 && td.thread_id == 0 && depth1_done_) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time_).count();
        if (elapsed >= hard_limit_ms_) {
            stop_flag_.store(true, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

int SearchEngine::qsearch(ThreadData& td, int ply, int alpha, int beta, bool in_chk) {
    if (check_time(td)) [[unlikely]] return 0;
    ++td.nodes;
    if (ply > td.seldepth) td.seldepth = ply;

    Board& b = td.board;
    td.pv_length[ply] = ply;
    if (b.is_insufficient_material()) return 0;
    if (b.halfmove >= 100 || b.is_repetition()) return draw_value(td);
    if (ply >= MAX_PLY - 1) return b.evaluate(td.pawn_table);

    const bool is_pv = (beta - alpha > 1);
    const int orig_alpha = alpha;

    Move tt_move = MOVE_NONE;
    int tt_score = 0, tt_eval = TT_NO_EVAL, tt_depth = -1;
    Bound tt_bound = BOUND_NONE;
    bool tt_pv = is_pv;
    bool tt_hit = TT.probe(b.key, tt_move, tt_score, tt_eval, tt_depth, tt_bound, tt_pv);
    if (tt_hit) {
        tt_score = score_from_tt(tt_score, ply);
        if (!is_pv) {
            if (tt_bound == BOUND_EXACT) return tt_score;
            if (tt_bound == BOUND_LOWER && tt_score >= beta) return tt_score;
            if (tt_bound == BOUND_UPPER && tt_score <= alpha) return tt_score;
        }
    }

    SearchStack* __restrict ss = &td.ss[ply + 6];
    int raw_eval = TT_NO_EVAL;
    int best_score = -INF_SCORE;
    int stand_pat = -INF_SCORE;

    if (!in_chk) {
        bool was_lazy = false;
        if (tt_hit && tt_eval != TT_NO_EVAL) {
            raw_eval = tt_eval;
        } else if (!td.eval_table.probe(b.key, raw_eval)) {
            int ev = b.evaluate(td.pawn_table, alpha, beta, &was_lazy);
            if (was_lazy) {
                raw_eval = TT_NO_EVAL;
                stand_pat = ev;
                if (stand_pat >= beta) return stand_pat;
                best_score = stand_pat;
                if (stand_pat > alpha) alpha = stand_pat;
            } else {
                raw_eval = ev;
                td.eval_table.store(b.key, ev);
            }
        }
        if (!was_lazy) {
            stand_pat = correct_eval(td, b, ss, raw_eval);
            if (tt_hit && std::abs(tt_score) < MATE_IN_MAX) {
                if (tt_bound == BOUND_EXACT ||
                    (tt_bound == BOUND_LOWER && tt_score > stand_pat) ||
                    (tt_bound == BOUND_UPPER && tt_score < stand_pat)) {
                    stand_pat = tt_score;
                }
            }
            if (stand_pat >= beta) return stand_pat;
            best_score = stand_pat;
            if (stand_pat > alpha) alpha = stand_pat;
        }
    }

    U64 pinned = 0;
    bool pinned_computed = false;
    CheckInfo ci;
    bool ci_computed = false;
    MovePicker mp(b, tt_move, MOVE_NONE, MOVE_NONE, MOVE_NONE,
                  td.history, nullptr, nullptr, nullptr, nullptr, nullptr, td.cap_history, !in_chk);

    Move best_move = MOVE_NONE;
    int legal_moves = 0;
    Move m;
    while ((m = mp.next()) != MOVE_NONE) {
        if (!in_chk && !is_promo(m)) {
            Piece cap = (move_flag(m) == MF_ENPASSANT) ? make_piece(~b.stm, PAWN) : b.mailbox[move_to(m)];
            if (stand_pat + Eval::SEE_VALUE[type_of(cap)] + 160 < alpha) continue;
            // MovePicker STAGE_GOOD_CAPS already verified see_ge(m, 0); only check if m == tt_move!
            if (m == tt_move && !b.see_ge(m, 0)) continue;
        }

        if (!ci_computed) {
            b.init_check_info(ci);
            ci_computed = true;
        }
        Piece moved_p = b.mailbox[move_from(m)];
        bool child_chk = b.gives_check(m, ci);
        if (mp.is_guaranteed_legal()) {
            b.make_move_legal(m);
        } else {
            if (!pinned_computed) {
                pinned = b.compute_pinned(b.stm);
                pinned_computed = true;
            }
            if (!b.make_move_fast(m, in_chk, pinned)) continue;
        }
        TT.prefetch(b.key);
        ++legal_moves;
        ss->move = m;
        ss->moved_piece = is_promo(m) ? make_piece(~b.stm, move_promo(m)) : moved_p;
        int score = -qsearch(td, ply + 1, -beta, -alpha, child_chk);
        b.unmake_move(m);

        if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;
        if (score > best_score) {
            best_score = score;
            best_move = m;
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) break;
            }
        }
    }

    if (in_chk && legal_moves == 0) {
        return -MATE_SCORE + ply;
    }

    Bound bnd = (best_score >= beta) ? BOUND_LOWER : (best_score > orig_alpha ? BOUND_EXACT : BOUND_UPPER);
    TT.store(b.key, best_move, score_to_tt(best_score, ply), raw_eval, 0, bnd, tt_pv);
    return best_score;
}

int SearchEngine::negamax(ThreadData& td, int depth, int ply, int alpha, int beta, bool cut_node, bool in_chk) {
    if (check_time(td)) [[unlikely]] return 0;
    if (ply >= MAX_PLY - 1) return td.board.evaluate(td.pawn_table);

    Board& b = td.board;
    SearchStack* __restrict ss = &td.ss[ply + 6];
    const bool is_root = (ply == 0);
    const bool is_pv   = (beta - alpha > 1);
    if (is_pv) td.pv_length[ply] = ply;
    const Move excluded = ss->excluded_move;

    if (!is_root) {
        if (b.is_insufficient_material()) return 0;
        if (b.halfmove >= 100 || b.is_repetition()) return draw_value(td);
        alpha = std::max(alpha, -MATE_SCORE + ply);
        beta  = std::min(beta,   MATE_SCORE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    td.pv_length[ply] = ply;
    if (in_chk && depth < MAX_PLY - 1 && ply < td.root_depth * 2) ++depth;

    if (depth <= 0) return qsearch(td, ply, alpha, beta, in_chk);

    ++td.nodes;
    if (ply > td.seldepth) td.seldepth = ply;

    const int prior_red = (ss - 1)->reduction;
    (ss - 1)->reduction = 0;
    (ss + 2)->cutoff_cnt = 0;
    ss->in_check = in_chk;
    ss->move_count = 0;
    ss->double_extensions = (ply > 0) ? (ss - 1)->double_extensions : 0;

    // TT Probe
    Move tt_move = MOVE_NONE;
    int tt_score = 0, tt_eval = TT_NO_EVAL, tt_depth = -1;
    Bound tt_bound = BOUND_NONE;
    bool tt_hit_pv = false;
    bool tt_hit = !excluded && TT.probe(b.key, tt_move, tt_score, tt_eval, tt_depth, tt_bound, tt_hit_pv);
    ss->tt_pv = is_pv || tt_hit_pv;

    if (tt_hit) {
        tt_score = score_from_tt(tt_score, ply);
        if (!is_pv && tt_depth >= depth) {
            if (tt_bound == BOUND_EXACT ||
                (tt_bound == BOUND_LOWER && tt_score >= beta) ||
                (tt_bound == BOUND_UPPER && tt_score <= alpha))
            {
                if (tt_move != MOVE_NONE && tt_score >= beta) {
                    if (!is_tactical(tt_move)) {
                        int bonus = std::min(142 * depth, 2048);
                        update_history(td.history[b.stm][move_from(tt_move)][move_to(tt_move)], bonus);
                    }
                    if (ply >= 2 && (ss - 1)->move != MOVE_NONE && (ss - 1)->move_count < 5 &&
                        !is_tactical((ss - 1)->move) && (ss - 2)->move != MOVE_NONE)
                    {
                        update_cont_history(
                            td.cont_history[(ss - 2)->moved_piece][move_to((ss - 2)->move)]
                                           [(ss - 1)->moved_piece][move_to((ss - 1)->move)],
                            -1600);
                    }
                }
                return tt_score;
            }
        }
    }

    int raw_eval = TT_NO_EVAL;
    int eval = -INF_SCORE;
    if (!in_chk) {
        if (tt_hit && tt_eval != TT_NO_EVAL) {
            raw_eval = tt_eval;
        } else if (!td.eval_table.probe(b.key, raw_eval)) {
            raw_eval = b.evaluate(td.pawn_table);
            td.eval_table.store(b.key, raw_eval);
        }
        eval = correct_eval(td, b, ss, raw_eval);
        if (tt_hit && std::abs(tt_score) < MATE_IN_MAX) {
            if (tt_bound == BOUND_EXACT ||
                (tt_bound == BOUND_LOWER && tt_score > eval) ||
                (tt_bound == BOUND_UPPER && tt_score < eval)) {
                eval = tt_score;
            }
        }
        ss->static_eval = eval;
    } else {
        ss->static_eval = (ply >= 2) ? (ss - 2)->static_eval : -INF_SCORE;
    }
    bool improving = !in_chk && ply >= 2 && (ss - 2)->static_eval != -INF_SCORE && ss->static_eval > (ss - 2)->static_eval;
    bool opp_worsening = !in_chk && ply >= 1 && (ss - 1)->static_eval != -INF_SCORE && ss->static_eval > -(ss - 1)->static_eval;

    // Hindsight Reduction Adjustment
    if (!in_chk && !is_root && !excluded) {
        if (prior_red >= 3 && !opp_worsening && depth < MAX_PLY - 2) ++depth;
        if (prior_red >= 2 && depth >= 2 && (ss - 1)->static_eval != -INF_SCORE &&
            ss->static_eval + (ss - 1)->static_eval > 166) --depth;
    }

    // Static Eval Difference -> Quiet History Bonus
    if (!in_chk && !is_root && (ss - 1)->move != MOVE_NONE && !(ss - 1)->in_check &&
        !is_tactical((ss - 1)->move) && (ss - 1)->static_eval != -INF_SCORE)
    {
        int eval_diff = std::clamp(-(ss - 1)->static_eval - ss->static_eval, -180, 180) + 50;
        Move pm = (ss - 1)->move;
        update_history(td.history[~b.stm][move_from(pm)][move_to(pm)], eval_diff * 4);
    }

    // Pre-move pruning (non-PV, not in check, not singular search)
    const bool sm = td.seek_mate;
    if (!is_pv && !in_chk && !excluded) {
        // 1. Reverse Futility Pruning (disabled during NMP verification search so verification is real!)
        if (!ss->tt_pv && !td.nmp_min_ply && depth <= (sm ? 5 : 8) && eval < MATE_IN_MAX) {
            int rfp_mult = std::min(56 + 4 * depth, 88) - 13 * improving - 8 * opp_worsening;
            if (eval - rfp_mult * depth >= beta) {
                return (eval + beta) / 2;
            }
        }
        // 2. Razoring (S3: up to depth 4)
        if (!sm && depth <= 4 && eval + 140 * depth + 60 < alpha) {
            int q = qsearch(td, ply, alpha, beta, false);
            if (q <= alpha) return q;
        }
        // 3. Null-Move Pruning with Verification Search at depth >= 14 + SMP thread diversification
        // Safe R formula so opponent always sees quiet checks / mating threats (e.g. Rg6+!) at depth >= 6
        if (depth >= 3 && ply >= td.nmp_min_ply && eval >= beta && (ss - 1)->move != MOVE_NONE && b.has_non_pawn_material(b.stm)) {
            int R = 3 + depth / 4 + std::min((eval - beta) / 200, 3) - (td.thread_id & 1);
            if (sm) R -= R / 2;
            int nmp_depth = depth - 1 - R;
            if (depth >= 6 && nmp_depth < 1) nmp_depth = 1;
            ss->move = MOVE_NONE;
            ss->moved_piece = NO_PIECE;
            b.make_null_move();
            TT.prefetch(b.key);
            int null_score = -negamax(td, nmp_depth, ply + 1, -beta, -beta + 1, !cut_node, false);
            b.unmake_null_move();
            if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;
            if (null_score >= beta) {
                if (null_score >= MATE_IN_MAX) null_score = beta;
                if (td.nmp_min_ply || depth < 14) return null_score;
                td.nmp_min_ply = ply + 3 * (depth - R) / 4;
                int v = negamax(td, depth - R, ply, beta - 1, beta, false, false);
                td.nmp_min_ply = 0;
                if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;
                if (v >= beta) return null_score;
            }
        }
        // 4. ProbCut (disabled when seeking mate)
        if (!sm && depth >= 5 && std::abs(beta) < MATE_IN_MAX) {
            int pc_beta = beta + 185 - 45 * improving;
            // Fast TT-ProbCut (0-movegen cutoff when TT already proves a strong fail-high!)
            if (tt_hit && tt_depth >= depth - 4 && (tt_bound == BOUND_LOWER || tt_bound == BOUND_EXACT) && tt_score >= pc_beta) {
                return pc_beta;
            }
            const U64 pc_pinned = b.compute_pinned(b.stm);
            CheckInfo pc_ci;
            b.init_check_info(pc_ci);
            MovePicker pc_mp(b, tt_move, MOVE_NONE, MOVE_NONE, MOVE_NONE,
                             td.history, nullptr, nullptr, nullptr, nullptr, nullptr, td.cap_history, true);
            Move pcm;
            while ((pcm = pc_mp.next()) != MOVE_NONE) {
                if (!b.see_ge(pcm, pc_beta - eval)) continue;
                bool pc_chk = b.gives_check(pcm, pc_ci);
                if (!b.make_move_fast(pcm, false, pc_pinned)) continue;
                TT.prefetch(b.key);
                ss->move = pcm;
                ss->moved_piece = b.mailbox[move_to(pcm)];
                int sc = -qsearch(td, ply + 1, -pc_beta, -pc_beta + 1, pc_chk);
                if (sc >= pc_beta) {
                    sc = -negamax(td, depth - 4, ply + 1, -pc_beta, -pc_beta + 1, !cut_node, pc_chk);
                }
                b.unmake_move(pcm);
                if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;
                if (sc >= pc_beta) {
                    TT.store(b.key, pcm, score_to_tt(sc, ply), raw_eval, depth - 3, BOUND_LOWER, ss->tt_pv);
                    return sc;
                }
            }
        }
    }

    // Internal Iterative Reductions (IIR from depth >= 3)
    if (depth >= 3 && tt_move == MOVE_NONE && !excluded) {
        --depth;
    }

    const Move prev_move = (ss - 1)->move;
    const Piece prev_p   = (ss - 1)->moved_piece;
    const int prev_to    = (prev_move != MOVE_NONE) ? move_to(prev_move) : 0;
    const I16 (*ch1)[64] = (prev_move != MOVE_NONE) ? td.cont_history[prev_p][prev_to] : nullptr;

    const Move prev2_move = (ss - 2)->move;
    const Piece prev2_p   = (ss - 2)->moved_piece;
    const int prev2_to    = (prev2_move != MOVE_NONE) ? move_to(prev2_move) : 0;
    const I16 (*ch2)[64]  = (prev2_move != MOVE_NONE) ? td.cont_history[prev2_p][prev2_to] : nullptr;

    const Move prev4_move = (ss - 4)->move;
    const Piece prev4_p   = (ss - 4)->moved_piece;
    const int prev4_to    = (prev4_move != MOVE_NONE) ? move_to(prev4_move) : 0;
    const I16 (*ch4)[64]  = (prev4_move != MOVE_NONE) ? td.cont_history[prev4_p][prev4_to] : nullptr;

    const Move prev6_move = (ss - 6)->move;
    const Piece prev6_p   = (ss - 6)->moved_piece;
    const int prev6_to    = (prev6_move != MOVE_NONE) ? move_to(prev6_move) : 0;
    const I16 (*ch6)[64]  = (prev6_move != MOVE_NONE) ? td.cont_history[prev6_p][prev6_to] : nullptr;

    const int* lph = (ply < 4) ? td.low_ply_history[ply] : nullptr;

    Move cm = (prev_move != MOVE_NONE) ? td.countermoves[~b.stm][move_from(prev_move)][prev_to] : MOVE_NONE;
    const bool tt_capture = (tt_move != MOVE_NONE && is_capture(tt_move));
    U64 pinned = 0;
    bool pinned_computed = false;
    CheckInfo ci;
    bool ci_computed = false;

    MovePicker mp(b, tt_move, td.killers[ply][0], td.killers[ply][1], cm,
                  td.history, ch1, ch2, ch4, ch6, lph, td.cap_history, false);

    int legal_moves = 0;
    int best_score = -INF_SCORE;
    Move best_move = MOVE_NONE;
    Bound bound = BOUND_UPPER;
    Move quiets_tried[64];
    int quiet_count = 0;
    Move caps_tried[32];
    int cap_count = 0;

    Move m;
    while ((m = mp.next()) != MOVE_NONE) {
        if (m == excluded) continue;

        if (!ci_computed) {
            b.init_check_info(ci);
            ci_computed = true;
        }
        bool quiet = !is_tactical(m);
        bool gives_chk = b.gives_check(m, ci);
        Piece moved_p = b.mailbox[move_from(m)];
        int to_sq = move_to(m);
        int move_hist = (quiet && mp.last_score < 7000000) ? mp.last_score : 0;

        // Futility, LMP, History Pruning, and SEE pruning (NEVER prune checks or king-zone sacrifices!)
        const bool king_zone_move = (Attacks::KingZoneBB[ci.eksq] & (1ULL << to_sq)) != 0;
        if (!is_root && best_score > -MATE_IN_MAX && !in_chk && !gives_chk) {
            if (quiet) {
                int lmp_limit = (3 + depth * depth) / (2 - improving);
                if (depth <= 10 && legal_moves >= lmp_limit) {
                    mp.skip_quiets = true;
                    continue;
                }
                if (depth <= 9 && eval + 75 * depth + 95 <= alpha) {
                    mp.skip_quiets = true;
                    continue;
                }
                if (depth <= 8 && move_hist < -2200 * depth) continue;
                if (depth <= 8 && !b.see_ge(m, -20 * depth * depth)) continue;
            } else if (!king_zone_move) {
                if (depth <= 7 && !b.see_ge(m, -100 * depth)) continue;
            }
        }

        // Singular Extensions + Multi-Cut + Negative Extensions (skipped in seek_mate)
        int ext = 0;
        if (!is_root && !excluded && !sm && m == tt_move && depth >= 7 &&
            tt_depth >= depth - 3 && tt_bound != BOUND_UPPER && std::abs(tt_score) < MATE_IN_MAX)
        {
            int singular_beta = tt_score - 2 * depth;
            int singular_depth = (depth - 1) / 2;
            ss->excluded_move = m;
            int sc = negamax(td, singular_depth, ply, singular_beta - 1, singular_beta, cut_node, in_chk);
            ss->excluded_move = MOVE_NONE;
            if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;

            if (sc < singular_beta) {
                ext = 1;
                if (!is_pv && sc < singular_beta - 25 && ss->double_extensions <= 6) {
                    ext = 2;
                }
            } else if (singular_beta >= beta) {
                return singular_beta; // Multi-cut
            } else if (tt_score >= beta) {
                ext = -1; // Negative extension
            }
        }

        if (mp.is_guaranteed_legal()) {
            b.make_move_legal(m);
        } else {
            if (!pinned_computed) {
                pinned = b.compute_pinned(b.stm);
                pinned_computed = true;
            }
            if (!b.make_move_fast(m, in_chk, pinned)) continue;
        }
        TT.prefetch(b.key);
        ++legal_moves;
        ss->move_count = static_cast<int8_t>(std::min(legal_moves, 127));
        ss->move = m;
        ss->moved_piece = is_promo(m) ? make_piece(~b.stm, move_promo(m)) : moved_p;
        ss->double_extensions = (ply > 0 ? (ss - 1)->double_extensions : 0) + (ext == 2 ? 1 : 0);

        int new_depth = depth - 1 + ext;
        int score;

        if (legal_moves == 1) {
            score = -negamax(td, new_depth, ply + 1, -beta, -alpha, false, gives_chk);
        } else {
            int R = 0;
            if (depth >= 2 && legal_moves >= 2 && !in_chk) {
                if (quiet) {
                    int r = LMR_TABLE[std::min(depth, 63)][std::min(legal_moves, 63)];
                    if (is_pv) r -= 1024;
                    if (!ss->tt_pv) r += 900;
                    if (cut_node) r += 1024;
                    if (!improving) r += 800;
                    if (tt_capture) r += 800;
                    if ((ss + 1)->cutoff_cnt > 1) r += 900 + 600 * ((ss + 1)->cutoff_cnt > 2);
                    if (m == td.killers[ply][0] || m == td.killers[ply][1]) r -= 1024;
                    if (gives_chk) r -= 1024;
                    r -= move_hist / 8;
                    if (sm && r > 0) r = gives_chk ? 0 : (r + r / 3);
                    R = std::clamp(r / 1024, 0, std::max(0, new_depth - 1));
                } else if (!is_pv && !king_zone_move && depth >= 3 && mp.is_bad_capture()) {
                    int r = LMR_TABLE[std::min(depth, 63)][std::min(legal_moves, 63)] / 2;
                    if (gives_chk) r -= 1024;
                    R = std::clamp(r / 1024, 0, std::max(0, new_depth - 1));
                }
            }

            ss->reduction = static_cast<int8_t>(R);
            score = -negamax(td, new_depth - R, ply + 1, -alpha - 1, -alpha, true, gives_chk);
            ss->reduction = 0;
            if (score > alpha && R > 0) {
                const bool do_deeper    = (score > best_score + 60 + 10 * new_depth);
                const bool do_shallower = (score < best_score + 8 && new_depth > 1);
                int research_depth = new_depth + do_deeper - do_shallower;
                if (research_depth > new_depth - R) {
                    score = -negamax(td, research_depth, ply + 1, -alpha - 1, -alpha, !cut_node, gives_chk);
                }
            }
            if (score > alpha && score < beta) {
                score = -negamax(td, new_depth, ply + 1, -beta, -alpha, false, gives_chk);
            }
        }

        b.unmake_move(m);
        if (stop_flag_.load(std::memory_order_relaxed)) [[unlikely]] return 0;

        if (is_root) {
            if (b.phase < 20 && score < 50 && is_capture(m) && !is_promo(m) && !gives_chk && !b.see_ge(m, 50)) {
                score -= 6;
            } else if (quiet && !gives_chk && type_of(moved_p) == ROOK && b.phase >= 14 &&
                       (b.pieces(b.stm, PAWN) & Attacks::FileBB[file_of(to_sq)]) &&
                       (b.stm == WHITE ? rank_of(to_sq) : 7 - rank_of(to_sq)) < 6) {
                score -= 5;
            }
        }

        if (score > best_score) {
            best_score = score;
            best_move = m;
            if (score > alpha) {
                alpha = score;
                bound = BOUND_EXACT;
                if (is_pv) {
                    td.pv_table[ply][ply] = m;
                    const int child_len = td.pv_length[ply + 1];
                    for (int k = ply + 1; k < child_len; ++k) {
                        td.pv_table[ply][k] = td.pv_table[ply + 1][k];
                    }
                    td.pv_length[ply] = child_len;
                }

                if (alpha >= beta) {
                    bound = BOUND_LOWER;
                    if (ss->cutoff_cnt < 120) ++ss->cutoff_cnt;
                    int bonus = std::min(16 * depth * depth + 160 * depth, 2048);
                    int malus = -std::min(12 * depth * depth + 120 * depth, 1600);
                    if (quiet) {
                        if (td.killers[ply][0] != m) {
                            td.killers[ply][1] = td.killers[ply][0];
                            td.killers[ply][0] = m;
                        }
                        if (prev_move != MOVE_NONE) {
                            td.countermoves[~b.stm][move_from(prev_move)][prev_to] = m;
                        }
                        update_history(td.history[b.stm][move_from(m)][to_sq], bonus);
                        if (ply < 4) update_history(td.low_ply_history[ply][move_from_to(m)], bonus);
                        if (ch1) update_cont_history(td.cont_history[prev_p][prev_to][moved_p][to_sq], bonus);
                        if (ch2) update_cont_history(td.cont_history[prev2_p][prev2_to][moved_p][to_sq], bonus);
                        if (ch4) update_cont_history(td.cont_history[prev4_p][prev4_to][moved_p][to_sq], bonus);
                        if (ch6) update_cont_history(td.cont_history[prev6_p][prev6_to][moved_p][to_sq], bonus);

                        for (int q = 0; q < quiet_count; ++q) {
                            Move qm = quiets_tried[q];
                            Piece qp = b.mailbox[move_from(qm)];
                            int qto = move_to(qm);
                            update_history(td.history[b.stm][move_from(qm)][qto], malus);
                            if (ply < 4) update_history(td.low_ply_history[ply][move_from_to(qm)], malus);
                            if (ch1) update_cont_history(td.cont_history[prev_p][prev_to][qp][qto], malus);
                            if (ch2) update_cont_history(td.cont_history[prev2_p][prev2_to][qp][qto], malus);
                            if (ch4) update_cont_history(td.cont_history[prev4_p][prev4_to][qp][qto], malus);
                            if (ch6) update_cont_history(td.cont_history[prev6_p][prev6_to][qp][qto], malus);
                        }
                    } else {
                        Piece vic = (move_flag(m) == MF_ENPASSANT) ? make_piece(~b.stm, PAWN) : b.mailbox[to_sq];
                        update_history(td.cap_history[moved_p][to_sq][type_of(vic)], bonus);
                    }
                    for (int c = 0; c < cap_count; ++c) {
                        Move cmv = caps_tried[c];
                        Piece cp = b.mailbox[move_from(cmv)];
                        int cto = move_to(cmv);
                        Piece cvic = (move_flag(cmv) == MF_ENPASSANT) ? make_piece(~b.stm, PAWN) : b.mailbox[cto];
                        update_history(td.cap_history[cp][cto][type_of(cvic)], malus);
                    }
                    break;
                }
            }
        }
        if (quiet && quiet_count < 64) quiets_tried[quiet_count++] = m;
        else if (!quiet && cap_count < 32) caps_tried[cap_count++] = m;
    }

    if (legal_moves == 0) {
        return excluded ? alpha : (in_chk ? (-MATE_SCORE + ply) : 0);
    }

    if (!excluded) {
        TT.store(b.key, best_move, score_to_tt(best_score, ply), raw_eval, depth, bound, ss->tt_pv);
        if (!in_chk && (!best_move || !is_tactical(best_move)) &&
            std::abs(best_score) < MATE_IN_MAX && raw_eval != TT_NO_EVAL &&
            (bound == BOUND_EXACT || (bound == BOUND_LOWER && best_score > eval) || (bound == BOUND_UPPER && best_score < eval)))
        {
            update_correction(td, b, ss, best_score - raw_eval, depth);
        }
    }
    return best_score;
}

void SearchEngine::worker_loop(ThreadData& td, int max_depth, bool is_main, bool silent) {
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
    Move best_move = MOVE_NONE;
    Move prev_iter_best = MOVE_NONE;
    int prev_score = 0;
    int stability = 0;

    for (int d = 1; d <= max_depth; ++d) {
        if (!is_main && d > 1) {
            if ((td.thread_id & 1) && ((d + td.thread_id) & 1) == 0) continue;
            if (!(td.thread_id & 1) && ((d + td.thread_id) % 3) == 0) continue;
        }

        td.seldepth = 0;
        td.root_depth = d;
        int seek_mate_thresh = 650 + 180000 / (d * d);
        td.seek_mate = (d >= 4 && std::abs(prev_score) >= seek_mate_thresh);
        int alpha = -INF_SCORE, beta = INF_SCORE;
        int delta = 14;
        int search_d = d;

        if (d >= 4) {
            alpha = std::max(-INF_SCORE, prev_score - delta);
            beta  = std::min( INF_SCORE, prev_score + delta);
        }

        const bool root_chk = td.board.in_check();
        int score;
        while (true) {
            score = negamax(td, search_d, 0, alpha, beta, false, root_chk);
            if (stop_flag_.load(std::memory_order_relaxed)) break;
            if (score <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = (delta > 500) ? -INF_SCORE : std::max(-INF_SCORE, score - delta);
                search_d = d;
                delta += delta / 2 + 5;
            } else if (score >= beta) {
                beta = (delta > 500) ? INF_SCORE : std::min(INF_SCORE, score + delta);
                if (search_d > std::max(1, d - 3)) --search_d;
                delta += delta / 2 + 5;
            } else {
                break;
            }
        }

        if (stop_flag_.load(std::memory_order_relaxed)) break;

        if (td.pv_length[0] > 0) best_move = td.pv_table[0][0];
        if (d >= 4) {
            stability = (best_move == prev_iter_best) ? (stability + 1) : 0;
        }
        int score_drop = (d >= 4) ? (prev_score - score) : 0;
        prev_iter_best = best_move;
        prev_score = score;
        td.completed_depth = d;
        td.best_score = score;
        td.best_move = best_move;

        if (is_main) {
            best_move_result = best_move;
            depth1_done_ = true;
            if (!silent) {
                auto elapsed = std::max<long long>(1, std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start_time_).count());
                U64 total_nodes = 0;
                for (int i = 0; i < num_threads_; ++i) total_nodes += thread_pool_[i]->nodes;
                U64 nps = (total_nodes * 1000ULL) / elapsed;
                std::cout << "info depth " << d << " seldepth " << td.seldepth;
                if (std::abs(score) >= MATE_IN_MAX) {
                    int mate_in = (score > 0 ? (MATE_SCORE - score + 1) / 2 : -(MATE_SCORE + score + 1) / 2);
                    std::cout << " score mate " << mate_in;
                } else {
                    std::cout << " score cp " << score;
                }
                std::cout << " nodes " << total_nodes
                          << " nps " << nps
                          << " hashfull " << TT.hashfull()
                          << " time " << elapsed << " pv";
                for (int k = 0; k < td.pv_length[0]; ++k) {
                    std::cout << ' ' << move_to_uci(td.pv_table[0][k]);
                }
                std::cout << '\n' << std::flush;
            }

            if (soft_limit_ms_ > 0) {
                if (std::abs(score) >= MATE_IN_MAX && d >= 10) {
                    stop_flag_.store(true, std::memory_order_relaxed);
                    break;
                }
                long long scale_1024 = 1024;
                if (d >= 5) {
                    if (stability == 0) scale_1024 += 240;
                    else if (stability >= 6 && std::abs(score_drop) <= 10) scale_1024 -= 240;
                    if (score_drop >= 25) scale_1024 += std::min(460, score_drop * 6);
                }
                scale_1024 = std::clamp(scale_1024, 650LL, 1650LL);
                long long eff_soft = (static_cast<long long>(soft_limit_ms_) * scale_1024) / 1024;
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start_time_).count();
                // Stop before starting depth d+1 if >= 70% of effective soft limit is spent
                if (d >= 4 && elapsed * 100 >= eff_soft * 70) {
                    stop_flag_.store(true, std::memory_order_relaxed);
                    break;
                }
            }
        }
    }
}

void SearchEngine::start_search(const Board& root_board, const SearchLimits& limits, bool silent) {
    stop_flag_.store(false, std::memory_order_relaxed);
    start_time_ = std::chrono::steady_clock::now();
    best_move_result = MOVE_NONE;
    depth1_done_ = false;
    TT.new_search();
    ensure_pool();

    node_limit_ = limits.nodes;
    soft_limit_ms_ = 0;
    hard_limit_ms_ = 0;

    if (limits.movetime_ms > 0) {
        hard_limit_ms_ = limits.movetime_ms;
    } else if (!limits.infinite) {
        int my_time = (root_board.stm == WHITE) ? limits.wtime : limits.btime;
        int my_inc  = (root_board.stm == WHITE) ? limits.winc  : limits.binc;
        if (my_time > 0) {
            // Count legal moves at root to avoid wasting clock on forced single moves
            MoveList root_list;
            Board tmp_b = root_board;
            generate_moves<false>(tmp_b, root_list);
            bool in_chk = tmp_b.in_check();
            U64 pinned = tmp_b.compute_pinned(tmp_b.stm);
            int legal_cnt = 0;
            for (int i = 0; i < root_list.count; ++i) {
                if (tmp_b.make_move_fast(root_list.moves[i], in_chk, pinned)) {
                    ++legal_cnt;
                    tmp_b.unmake_move(root_list.moves[i]);
                    if (legal_cnt > 1) break;
                }
            }
            if (legal_cnt <= 1) {
                soft_limit_ms_ = 15;
                hard_limit_ms_ = std::max(15, std::min(40, my_time - 20));
            } else {
                int mtg = limits.movestogo > 0
                    ? limits.movestogo
                    : (root_board.game_ply < 10 ? 46 : (root_board.phase >= 14 ? 36 : 26));
                int alloc = my_time / mtg + (my_inc * 3) / 4;
                if (root_board.game_ply < 8 && limits.movestogo == 0) {
                    alloc = (alloc * 3) / 5;
                }
                int safe_max = std::max(15, my_time - 25);
                soft_limit_ms_ = std::max(5, std::min(alloc, safe_max / 3));
                hard_limit_ms_ = std::max(10, std::min({alloc * 2 + my_inc / 2, (my_time * 2) / 5, safe_max}));
            }
        }
    }

    int max_d = std::min(limits.depth, MAX_PLY - 2);
    for (int i = 0; i < num_threads_; ++i) {
        ThreadData& td = *thread_pool_[i];
        td.board = root_board;
        td.root_stm = root_board.stm;
        td.nodes = 0;
        td.completed_depth = 0;
        td.best_score = -INF_SCORE;
        td.best_move = MOVE_NONE;
        td.nmp_min_ply = 0;
        td.age_heuristics();
        std::memset(td.ss, 0, sizeof(td.ss));
    }

    if (num_threads_ > 1) {
        {
            std::lock_guard<std::mutex> lk(pool_mtx_);
            active_target_threads_ = num_threads_;
            active_helpers_ = num_threads_ - 1;
            search_max_d_ = max_d;
            ++search_gen_;
        }
        pool_cv_.notify_all();
    }

    worker_loop(*thread_pool_[0], max_d, true, silent);
    stop_flag_.store(true, std::memory_order_relaxed);
    if (num_threads_ > 1) {
        std::unique_lock<std::mutex> lk(pool_mtx_);
        done_cv_.wait(lk, [&]() { return active_helpers_ == 0; });
    }

    // Lazy SMP best-thread voting when using multiple threads
    if (num_threads_ > 1) {
        int min_score = INF_SCORE;
        for (int i = 0; i < num_threads_; ++i) {
            if (thread_pool_[i]->completed_depth > 0 && thread_pool_[i]->best_move != MOVE_NONE) {
                min_score = std::min(min_score, thread_pool_[i]->best_score);
            }
        }
        int best_idx = 0;
        long long best_vote = -1;
        for (int i = 0; i < num_threads_; ++i) {
            const ThreadData& ti = *thread_pool_[i];
            if (ti.completed_depth <= 0 || ti.best_move == MOVE_NONE) continue;
            // Always prefer a forced mate found by any thread
            if (ti.best_score >= MATE_IN_MAX && ti.best_score > thread_pool_[best_idx]->best_score) {
                best_idx = i;
                best_vote = 1LL << 60;
                continue;
            }
            long long vote = 0;
            for (int j = 0; j < num_threads_; ++j) {
                const ThreadData& tj = *thread_pool_[j];
                if (tj.completed_depth > 0 && tj.best_move == ti.best_move) {
                    vote += static_cast<long long>(tj.best_score - min_score + 14) * tj.completed_depth;
                }
            }
            if (vote > best_vote || (vote == best_vote && ti.completed_depth > thread_pool_[best_idx]->completed_depth)) {
                best_vote = vote;
                best_idx = i;
            }
        }
        if (thread_pool_[best_idx]->best_move != MOVE_NONE) {
            best_move_result = thread_pool_[best_idx]->best_move;
        }
    }

    U64 total_nodes = 0;
    for (int i = 0; i < num_threads_; ++i) total_nodes += thread_pool_[i]->nodes;
    last_nodes = total_nodes;
    auto elapsed = std::max<long long>(1, std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time_).count());
    last_nps = static_cast<int>((total_nodes * 1000ULL) / elapsed);

    if (best_move_result == MOVE_NONE) {
        MoveList list;
        generate_moves<false>(thread_pool_[0]->board, list);
        for (int i = 0; i < list.count; ++i) {
            if (thread_pool_[0]->board.make_move(list.moves[i])) {
                best_move_result = list.moves[i];
                thread_pool_[0]->board.unmake_move(list.moves[i]);
                break;
            }
        }
    }

    if (!silent) {
        std::cout << "bestmove " << move_to_uci(best_move_result) << '\n' << std::flush;
    }
}

U64 SearchEngine::perft(Board& b, int depth) {
    if (depth == 0) return 1ULL;
    MoveList list;
    generate_legal_moves<false>(b, list);
    if (depth == 1) return static_cast<U64>(list.count);
    U64 nodes = 0;
    for (int i = 0; i < list.count; ++i) {
        b.make_move_legal(list.moves[i]);
        nodes += perft(b, depth - 1);
        b.unmake_move(list.moves[i]);
    }
    return nodes;
}

std::string move_to_uci(Move m) {
    if (m == MOVE_NONE) return "0000";
    int from = move_from(m);
    int to   = move_to(m);
    std::string s;
    s += char('a' + file_of(from));
    s += char('1' + rank_of(from));
    s += char('a' + file_of(to));
    s += char('1' + rank_of(to));
    if (is_promo(m)) {
        static constexpr char PROMO_CH[4] = {'n', 'b', 'r', 'q'};
        s += PROMO_CH[(m >> 12) & 3];
    }
    return s;
}

Move uci_to_move(const Board& b, const std::string& s) {
    if (s.size() < 4) return MOVE_NONE;
    int from = make_sq(s[0] - 'a', s[1] - '1');
    int to   = make_sq(s[2] - 'a', s[3] - '1');
    PieceType promo = NO_PIECE_TYPE;
    if (s.size() >= 5) {
        switch (s[4]) {
            case 'n': promo = KNIGHT; break;
            case 'b': promo = BISHOP; break;
            case 'r': promo = ROOK; break;
            case 'q': promo = QUEEN; break;
            default: break;
        }
    }
    MoveList list;
    generate_moves<false>(b, list);
    for (int i = 0; i < list.count; ++i) {
        Move m = list.moves[i];
        if (move_from(m) == from && move_to(m) == to) {
            if (is_promo(m)) {
                if (move_promo(m) == promo) return m;
            } else {
                return m;
            }
        }
    }
    return MOVE_NONE;
}

} // namespace Destroyer
