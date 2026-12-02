#pragma once

#include "board.h"
#include "movegen.h"
#include "movepick.h"
#include "tt.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <memory>

namespace Destroyer {

struct SearchLimits {
    int depth = MAX_PLY - 1;
    int movetime_ms = 0;
    int wtime = 0, btime = 0, winc = 0, binc = 0, movestogo = 0;
    U64 nodes = 0;
    bool infinite = false;
};

struct SearchStack {
    Move move = MOVE_NONE;
    Move excluded_move = MOVE_NONE;
    Piece moved_piece = NO_PIECE;
    int static_eval = 0;
    int8_t reduction = 0;
    int8_t cutoff_cnt = 0;
    int8_t move_count = 0;
    int8_t double_extensions = 0;
    bool tt_pv = false;
    bool in_check = false;
};

struct alignas(64) ThreadData {
    Board board;
    PawnTable pawn_table;
    EvalTable eval_table;
    SearchStack ss[MAX_PLY + 12]{};
    Move killers[MAX_PLY][2]{};
    Move countermoves[2][64][64]{};
    int history[2][64][64]{};
    int low_ply_history[4][4096]{};
    int cap_history[PIECE_NB][64][PIECE_TYPE_NB]{};
    int corr_history[2][16384]{};
    int minor_corr_history[2][16384]{};
    int np_corr_history[2][2][16384]{}; // [stm][color_of_non_pawn][hash]
    int cont_corr1[2][PIECE_NB][64]{};  // 1-ply continuation correction (L1-resident)
    int cont_corr2[2][PIECE_NB][64]{};  // 2-ply continuation correction (L1-resident)
    std::unique_ptr<I16[][64][PIECE_NB][64]> cont_history;

    Move pv_table[MAX_PLY][MAX_PLY]{};
    int pv_length[MAX_PLY]{};
    U64 nodes = 0;
    int thread_id = 0;
    int root_depth = 0;
    int completed_depth = 0;
    int best_score = -INF_SCORE;
    Move best_move = MOVE_NONE;
    int seldepth = 0;
    int nmp_min_ply = 0;
    bool seek_mate = false;
    Color root_stm = WHITE;

    ThreadData() {
        cont_history = std::make_unique<I16[][64][PIECE_NB][64]>(PIECE_NB);
        clear_heuristics();
    }

    void clear_heuristics() {
        std::memset(killers, 0, sizeof(killers));
        std::memset(countermoves, 0, sizeof(countermoves));
        std::memset(history, 0, sizeof(history));
        std::memset(low_ply_history, 0, sizeof(low_ply_history));
        std::memset(cap_history, 0, sizeof(cap_history));
        std::memset(corr_history, 0, sizeof(corr_history));
        std::memset(minor_corr_history, 0, sizeof(minor_corr_history));
        std::memset(np_corr_history, 0, sizeof(np_corr_history));
        std::memset(cont_corr1, 0, sizeof(cont_corr1));
        std::memset(cont_corr2, 0, sizeof(cont_corr2));
        std::memset(cont_history.get(), 0, sizeof(I16) * PIECE_NB * 64 * PIECE_NB * 64);
        pawn_table.clear();
        eval_table.clear();
    }

    void age_heuristics() {
        std::memset(killers, 0, sizeof(killers));
        __m256i* ptr = reinterpret_cast<__m256i*>(history);
        constexpr size_t vecs = sizeof(history) / 32;
        for (size_t i = 0; i < vecs; ++i) {
            _mm256_storeu_si256(ptr + i, _mm256_srai_epi32(_mm256_loadu_si256(ptr + i), 1));
        }
        __m256i* lptr = reinterpret_cast<__m256i*>(low_ply_history);
        constexpr size_t lvecs = sizeof(low_ply_history) / 32;
        for (size_t i = 0; i < lvecs; ++i) {
            _mm256_storeu_si256(lptr + i, _mm256_srai_epi32(_mm256_loadu_si256(lptr + i), 1));
        }
        int* cptr = &cap_history[0][0][0];
        constexpr size_t ccount = PIECE_NB * 64 * PIECE_TYPE_NB;
        for (size_t i = 0; i < ccount; ++i) cptr[i] >>= 1;
    }
};

class SearchEngine {
public:
    ~SearchEngine();
    void init();
    void set_threads(int n);
    void clear_state();
    void start_search(const Board& root_board, const SearchLimits& limits, bool silent = false);
    void stop();
    U64 perft(Board& b, int depth);

    Move best_move_result = MOVE_NONE;
    U64 last_nodes = 0;
    int last_nps = 0;

private:
    int num_threads_ = 1;
    std::vector<std::unique_ptr<ThreadData>> thread_pool_;
    std::vector<std::thread> worker_threads_;
    std::mutex pool_mtx_;
    std::condition_variable pool_cv_;
    std::condition_variable done_cv_;
    bool exit_pool_ = false;
    uint64_t search_gen_ = 0;
    int active_target_threads_ = 1;
    int active_helpers_ = 0;
    int search_max_d_ = 0;
    std::atomic<bool> stop_flag_{false};
    std::chrono::steady_clock::time_point start_time_;
    int soft_limit_ms_ = 0;
    int hard_limit_ms_ = 0;
    U64 node_limit_ = 0;
    bool depth1_done_ = false;

    static inline int LMR_TABLE[64][64]{};

    void ensure_pool();
    void worker_loop(ThreadData& td, int max_depth, bool is_main, bool silent);
    int negamax(ThreadData& td, int depth, int ply, int alpha, int beta, bool cut_node, bool in_chk);
    int qsearch(ThreadData& td, int ply, int alpha, int beta, bool in_chk);
    FORCE_INLINE int correct_eval(const ThreadData& td, const Board& b, const SearchStack* ss, int raw_eval) const;
    FORCE_INLINE void update_correction(ThreadData& td, const Board& b, const SearchStack* ss, int diff, int depth);
    FORCE_INLINE int draw_value(const ThreadData& td) const;
    FORCE_INLINE bool check_time(ThreadData& td);
};

inline SearchEngine Engine;

std::string move_to_uci(Move m);
Move uci_to_move(const Board& b, const std::string& s);

} // namespace Destroyer
