#include "types.h"
#include "attacks.h"
#include "eval_tables.h"
#include "zobrist.h"
#include "board.h"
#include "movegen.h"
#include "tt.h"
#include "search.h"

#include <iostream>
#include <sstream>
#include <string>
#include <chrono>
#include <thread>

using namespace Destroyer;

static const std::string STARTPOS_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

static void run_bench(int depth = 13, int threads = 1) {
    static const char* BENCH_FENS[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10"
    };
    TT.clear();
    Engine.set_threads(threads);
    Engine.clear_state();
    SearchLimits lim;
    lim.depth = depth;

    U64 total_nodes = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (const char* fen : BENCH_FENS) {
        Board b;
        b.set_fen(fen);
        Engine.start_search(b, lim, true);
        total_nodes += Engine.last_nodes;
    }
    auto elapsed = std::max<long long>(1, std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count());
    U64 nps = (total_nodes * 1000ULL) / elapsed;
    std::cout << "===========================\n"
              << "Total time (ms) : " << elapsed << "\n"
              << "Nodes searched  : " << total_nodes << "\n"
              << "Nodes/second    : " << nps << "\n";
}

int main(int argc, char* argv[]) {
    Attacks::init();
    Eval::init_tables();
    Zobrist::init();
    TT.resize(64);
    Engine.init();
    Engine.set_threads(1);

    if (argc > 1 && std::string(argv[1]) == "bench") {
        int depth = (argc > 2) ? std::stoi(argv[2]) : 13;
        int threads = (argc > 3) ? std::stoi(argv[3]) : 1;
        run_bench(depth, threads);
        return 0;
    }

    Board board;
    board.set_fen(STARTPOS_FEN);
    std::thread search_thread;

    auto join_search = [&]() {
        if (search_thread.joinable()) {
            Engine.stop();
            search_thread.join();
        }
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd)) continue;

        if (cmd == "uci") {
            std::cout << "id name IHC (I Hate Chess)\n"
                      << "option name Hash type spin default 64 min 1 max 4096\n"
                      << "option name Threads type spin default 1 min 1 max 512\n"
                      << "uciok\n" << std::flush;
        } else if (cmd == "isready") {
            std::cout << "readyok\n" << std::flush;
        } else if (cmd == "ucinewgame") {
            join_search();
            TT.clear();
            Engine.clear_state();
        } else if (cmd == "setoption") {
            std::string tok, name, val;
            while (iss >> tok) {
                if (tok == "name") {
                    name.clear();
                    while (iss >> tok && tok != "value") {
                        if (!name.empty()) name += ' ';
                        name += tok;
                    }
                    if (tok == "value") {
                        iss >> val;
                    }
                }
            }
            if (name == "Hash" && !val.empty()) {
                TT.resize(std::max(1, std::stoi(val)));
            } else if (name == "Threads" && !val.empty()) {
                Engine.set_threads(std::max(1, std::stoi(val)));
            }
        } else if (cmd == "position") {
            join_search();
            std::string sub;
            iss >> sub;
            if (sub == "startpos") {
                board.set_fen(STARTPOS_FEN);
            } else if (sub == "fen") {
                std::string fen, part;
                while (iss >> part && part != "moves") {
                    if (!fen.empty()) fen += ' ';
                    fen += part;
                }
                board.set_fen(fen);
                if (part == "moves") {
                    std::string mstr;
                    while (iss >> mstr) {
                        Move m = uci_to_move(board, mstr);
                        if (m != MOVE_NONE) board.make_move(m);
                    }
                }
                continue;
            }
            std::string tok;
            if (iss >> tok && tok == "moves") {
                std::string mstr;
                while (iss >> mstr) {
                    Move m = uci_to_move(board, mstr);
                    if (m != MOVE_NONE) board.make_move(m);
                }
            }
        } else if (cmd == "go") {
            join_search();
            SearchLimits lim;
            std::string tok;
            while (iss >> tok) {
                if (tok == "depth") iss >> lim.depth;
                else if (tok == "movetime") iss >> lim.movetime_ms;
                else if (tok == "wtime") iss >> lim.wtime;
                else if (tok == "btime") iss >> lim.btime;
                else if (tok == "winc") iss >> lim.winc;
                else if (tok == "binc") iss >> lim.binc;
                else if (tok == "movestogo") iss >> lim.movestogo;
                else if (tok == "nodes") iss >> lim.nodes;
                else if (tok == "infinite") lim.infinite = true;
            }
            Board copy = board;
            search_thread = std::thread([copy, lim]() {
                Engine.start_search(copy, lim, false);
            });
        } else if (cmd == "stop") {
            join_search();
        } else if (cmd == "eval") {
            std::cout << "eval: " << board.evaluate() << " cp (stm=" << (board.stm == WHITE ? "w" : "b") << ")\n" << std::flush;
        } else if (cmd == "perft") {
            int d = 5;
            iss >> d;
            auto t0 = std::chrono::steady_clock::now();
            U64 n = Engine.perft(board, d);
            auto ms = std::max<long long>(1, std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
            std::cout << "perft " << d << ": " << n << " nodes in " << ms << " ms ("
                      << (n * 1000ULL / ms) << " NPS)\n" << std::flush;
        } else if (cmd == "bench") {
            int d = 13, th = 1;
            iss >> d >> th;
            run_bench(d, th);
        } else if (cmd == "quit") {
            join_search();
            break;
        }
    }

    join_search();
    return 0;
}
