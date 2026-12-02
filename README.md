### Meet IHC
**IHC** is a HCE (Hand-Crafted Evaluation) experimental chess engine written in C++20.

It is built for raw speed and clean classical evaluation. I tried my very best, and after a lot of work, I think I'm giving up. I doubt there's anything left to improve here, and I don't intend for this to be just a copy of another engine. In some specific scenarios, it's capable of draw full game against top NNUE engines like Stockfish 19 or Reckless 0.9.0, but that's the exception, not the rule. I tested this with 4 threads on short time intervals: 1, 2, 3, 4, 5, and 10 seconds per move. Tbh, I haven't drawn a single game against Stockfish 11, which might indicate that the NNUE engines are simply slower.

### UCI Options & Benchmark
- `Hash` (default `64` MB, `1–4096`)
- `Threads` (default `1`, `1–512`)
- Run benchmark: `.\build\IHC.exe bench [depth] [threads]`
