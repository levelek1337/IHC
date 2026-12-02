#pragma once

#include "types.h"
#include <vector>
#include <atomic>
#include <algorithm>

namespace Destroyer {

enum Bound : U8 {
    BOUND_NONE  = 0,
    BOUND_UPPER = 1,
    BOUND_LOWER = 2,
    BOUND_EXACT = 3
};

constexpr int TT_NO_EVAL = -32000;

// 16-byte lockless TT entry using XOR trick (key ^ data)
// data layout (64 bits):
// bits  0..16: move (17 bits)
// bits 17..32: score (int16_t, 16 bits)
// bits 33..48: static_eval (int16_t, 16 bits)
// bits 49..55: depth (7 bits, 0..127)
// bits 56..57: bound (2 bits)
// bit  58:     tt_pv (1 bit)
// bits 59..63: age (5 bits, 0..31)
struct TTEntry {
    U64 key_xor_data;
    U64 data;
};

struct alignas(64) TTBucket {
    TTEntry entries[4];
};

class TranspositionTable {
public:
    void resize(size_t mb) {
        size_t bytes = mb * 1024ULL * 1024ULL;
        size_t num_buckets = std::max<size_t>(1, bytes / sizeof(TTBucket));
        buckets_.assign(num_buckets, TTBucket{});
        buckets_ptr_ = buckets_.data();
        num_buckets_ = num_buckets;
        age_ = 0;
    }

    void clear() {
        std::memset(buckets_ptr_, 0, buckets_.size() * sizeof(TTBucket));
        age_ = 0;
    }

    void new_search() {
        age_ = (age_ + 1) & 31;
    }

    FORCE_INLINE size_t index(U64 key) const {
#if defined(_MSC_VER)
        return static_cast<size_t>(__umulh(key, num_buckets_));
#else
        return static_cast<size_t>((static_cast<unsigned __int128>(key) * num_buckets_) >> 64);
#endif
    }

    FORCE_INLINE void prefetch(U64 key) const {
        PREFETCH(&buckets_ptr_[index(key)]);
    }

    FORCE_INLINE bool probe(U64 key, Move& tt_move, int& tt_score, int& tt_eval, int& tt_depth, Bound& tt_bound, bool& tt_pv) const {
        const TTBucket& b = buckets_ptr_[index(key)];
        for (int i = 0; i < 4; ++i) {
            U64 kxd = b.entries[i].key_xor_data;
            U64 d   = b.entries[i].data;
            if ((kxd ^ d) == key) {
                tt_move  = static_cast<Move>(d & 0x1FFFFULL);
                tt_score = static_cast<I16>((d >> 17) & 0xFFFF);
                tt_eval  = static_cast<I16>((d >> 33) & 0xFFFF);
                tt_depth = static_cast<int>((d >> 49) & 0x7F);
                tt_bound = static_cast<Bound>((d >> 56) & 3);
                tt_pv    = ((d >> 58) & 1) != 0;
                return true;
            }
        }
        return false;
    }

    FORCE_INLINE void store(U64 key, Move move, int score, int eval, int depth, Bound bound, bool tt_pv) {
        TTBucket& b = buckets_ptr_[index(key)];
        int replace_idx = 0;
        int worst_val = 1000000;
        int clamped_depth = std::clamp(depth, 0, 127);

        for (int i = 0; i < 4; ++i) {
            U64 kxd = b.entries[i].key_xor_data;
            U64 d   = b.entries[i].data;
            if ((kxd ^ d) == key) {
                int old_depth = static_cast<int>((d >> 49) & 0x7F);
                if (bound == BOUND_EXACT || clamped_depth + 3 >= old_depth) {
                    // Preserve existing best move if new move is MOVE_NONE
                    if (move == MOVE_NONE) move = static_cast<Move>(d & 0x1FFFFULL);
                    replace_idx = i;
                    break;
                }
                return;
            }
            if (d == 0) {
                replace_idx = i;
                break;
            }
            int e_depth = static_cast<int>((d >> 49) & 0x7F);
            int e_age   = static_cast<int>((d >> 59) & 31);
            int age_diff = (age_ - e_age) & 31;
            int val = e_depth - age_diff * 8;
            if (val < worst_val) {
                worst_val = val;
                replace_idx = i;
            }
        }

        U64 d = (static_cast<U64>(move) & 0x1FFFFULL) |
                (static_cast<U64>(static_cast<U16>(static_cast<I16>(score))) << 17) |
                (static_cast<U64>(static_cast<U16>(static_cast<I16>(eval)))  << 33) |
                (static_cast<U64>(static_cast<U8>(clamped_depth))            << 49) |
                (static_cast<U64>(bound & 3)                                 << 56) |
                (static_cast<U64>(tt_pv ? 1ULL : 0ULL)                       << 58) |
                (static_cast<U64>(age_ & 31)                                 << 59);

        b.entries[replace_idx].key_xor_data = key ^ d;
        b.entries[replace_idx].data = d;
    }

    int hashfull() const {
        int used = 0;
        size_t sample = std::min<size_t>(250, buckets_.size());
        for (size_t i = 0; i < sample; ++i) {
            for (int j = 0; j < 4; ++j) {
                if (buckets_[i].entries[j].data != 0) ++used;
            }
        }
        return used;
    }

private:
    std::vector<TTBucket> buckets_;
    TTBucket* buckets_ptr_ = nullptr;
    size_t num_buckets_ = 1;
    U8 age_ = 0;
};

inline TranspositionTable TT;

} // namespace Destroyer
