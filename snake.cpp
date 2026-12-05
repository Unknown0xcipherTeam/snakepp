// ============================================================
// Snake++ — jogo da cobrinha no terminal
// C++17, sem dependências externas.
//
// Build:
//   g++ -std=c++17 -O2 -Wall -Wextra snake.cpp -o snake
//   cl /std:c++17 /O2 /EHsc snake.cpp
//
// Controles: WASD / setas · P pausa · Q sai
// ============================================================

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <conio.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {

constexpr int kWidth = 34;
constexpr int kHeight = 16;
constexpr int kBaseDelayMs = 140;
constexpr int kMinDelayMs = 45;

struct Point {
    int x{};
    int y{};

    bool operator==(const Point& other) const { return x == other.x && y == other.y; }
};

enum class Dir { Up, Down, Left, Right };
enum class State { Running, Paused, Dead, Won, Quit };

// ---------- terminal ----------

class Terminal {
public:
    Terminal() {
#ifdef _WIN32
        SetConsoleOutputCP(CP_UTF8);
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(out, &mode)) {
            SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
#else
        if (tcgetattr(STDIN_FILENO, &original_) == 0) {
            termios raw = original_;
            raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
            rawMode_ = true;
        }
#endif
        std::cout << "\x1b[?25l";  // esconde o cursor
    }

    ~Terminal() {
        std::cout << "\x1b[?25h\x1b[0m\n";  // mostra o cursor, reseta cores
        std::cout.flush();
#ifdef _WIN32
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(out, &mode)) {
            SetConsoleMode(out, mode & ~ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
#else
        if (rawMode_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &original_);
        }
#endif
    }

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

private:
#ifndef _WIN32
    termios original_{};
    bool rawMode_{false};
#endif
};

int readKey() {
#ifdef _WIN32
    if (!_kbhit()) return -1;
    int c = _getch();
    if (c == 0 || c == 224) {
        int code = _getch();
        switch (code) {
            case 72: return 'w';
            case 80: return 's';
            case 75: return 'a';
            case 77: return 'd';
            default: return -1;
        }
    }
    return c;
#else
    auto readable = [](int ms) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(STDIN_FILENO, &set);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = ms * 1000;
        return select(STDIN_FILENO + 1, &set, nullptr, nullptr, &tv) > 0;
    };

    if (!readable(0)) return -1;

    unsigned char c = 0;
    if (read(STDIN_FILENO, &c, 1) != 1) return -1;

    if (c == 27) {  // sequência de escape: ESC [ A/B/C/D
        if (!readable(10)) return -1;
        unsigned char bracket = 0;
        if (read(STDIN_FILENO, &bracket, 1) != 1 || bracket != '[') return -1;
        if (!readable(10)) return -1;
        unsigned char code = 0;
        if (read(STDIN_FILENO, &code, 1) != 1) return -1;
        switch (code) {
            case 'A': return 'w';
            case 'B': return 's';
            case 'C': return 'd';
            case 'D': return 'a';
            default: return -1;
        }
    }
    return c;
#endif
}

// ---------- jogo ----------

class Game {
public:
    Game() : rng_(std::random_device{}()) {
        reset();
    }

    void reset() {
        snake_.clear();
        const int cx = kWidth / 2;
        const int cy = kHeight / 2;
        snake_.push_back({cx, cy});
        snake_.push_back({cx - 1, cy});
        snake_.push_back({cx - 2, cy});
        dir_ = Dir::Right;
        pending_ = Dir::Right;
        score_ = 0;
        state_ = State::Running;
        placeFood();
    }

    void handleKey(int key) {
        if (key < 0) return;
        const char k = static_cast<char>(key);

        if (k == 'q' || k == 'Q' || k == 27) {
            state_ = State::Quit;
            return;
        }
        if (k == 'p' || k == 'P') {
            if (state_ == State::Running) {
                state_ = State::Paused;
            } else if (state_ == State::Paused) {
                state_ = State::Running;
            }
            return;
        }
        if ((state_ == State::Dead || state_ == State::Won) && (k == 'r' || k == 'R')) {
            reset();
            return;
        }
        if (state_ != State::Running) return;

        Dir wanted = dir_;
        switch (k) {
            case 'w': case 'W': wanted = Dir::Up; break;
            case 's': case 'S': wanted = Dir::Down; break;
            case 'a': case 'A': wanted = Dir::Left; break;
            case 'd': case 'D': wanted = Dir::Right; break;
            default: return;
        }
        if (!isOpposite(wanted, dir_)) {
            pending_ = wanted;
        }
    }

    void step() {
        if (state_ != State::Running) return;

        dir_ = pending_;

        Point head = snake_.front();
        switch (dir_) {
            case Dir::Up: --head.y; break;
            case Dir::Down: ++head.y; break;
            case Dir::Left: --head.x; break;
            case Dir::Right: ++head.x; break;
        }

        if (head.x < 0 || head.y < 0 || head.x >= kWidth || head.y >= kHeight) {
            state_ = State::Dead;
            return;
        }

        const bool eating = (head == food_);

        // A cauda só colide se não estiver saindo neste passo.
        const std::size_t limit = eating ? snake_.size() : snake_.size() - 1;
        for (std::size_t i = 0; i < limit; ++i) {
            if (snake_[i] == head) {
                state_ = State::Dead;
                return;
            }
        }

        snake_.push_front(head);

        if (eating) {
            ++score_;
            if (static_cast<int>(snake_.size()) == kWidth * kHeight) {
                state_ = State::Won;
                return;
            }
            placeFood();
        } else {
            snake_.pop_back();
        }
    }

    void render() const {
        std::string out;
        out.reserve(static_cast<std::size_t>(kWidth * kHeight * 8 + 512));
        out += "\x1b[H";

        out += "\x1b[38;5;240m";
        out += "+";
        for (int x = 0; x < kWidth; ++x) out += "--";
        out += "+\x1b[0m\n";

        for (int y = 0; y < kHeight; ++y) {
            out += "\x1b[38;5;240m|\x1b[0m";
            for (int x = 0; x < kWidth; ++x) {
                const Point p{x, y};
                if (p == snake_.front()) {
                    out += "\x1b[1;38;5;118m@@\x1b[0m";
                } else if (std::find(snake_.begin() + 1, snake_.end(), p) != snake_.end()) {
                    out += "\x1b[38;5;77moo\x1b[0m";
                } else if (p == food_) {
                    out += "\x1b[1;38;5;203m**\x1b[0m";
                } else {
                    out += "  ";
                }
            }
            out += "\x1b[38;5;240m|\x1b[0m\n";
        }

        out += "\x1b[38;5;240m";
        out += "+";
        for (int x = 0; x < kWidth; ++x) out += "--";
        out += "+\x1b[0m\n";

        out += "\x1b[1;38;5;118m score \x1b[0m" + std::to_string(score_);
        out += "   \x1b[38;5;240mvelocidade\x1b[0m " + std::to_string(delayMs()) + "ms";
        out += "   \x1b[38;5;240mwasd/setas · p pausa · q sai\x1b[0m\n";

        if (state_ == State::Paused) {
            out += "\x1b[1;38;5;220m  == PAUSADO ==\x1b[0m\n";
        } else if (state_ == State::Dead) {
            out += "\x1b[1;38;5;203m  == FIM DE JOGO ==  score " + std::to_string(score_) +
                   "  ·  r reinicia  ·  q sai\x1b[0m\n";
        } else if (state_ == State::Won) {
            out += "\x1b[1;38;5;118m  == VOCÊ PREENCHEU O TABULEIRO ==  score " +
                   std::to_string(score_) + "  ·  r reinicia  ·  q sai\x1b[0m\n";
        } else {
            out += "\n";
        }

        std::cout << out << std::flush;
    }

    int delayMs() const {
        return std::max(kMinDelayMs, kBaseDelayMs - score_ * 3);
    }

    State state() const { return state_; }

private:
    static bool isOpposite(Dir a, Dir b) {
        return (a == Dir::Up && b == Dir::Down) || (a == Dir::Down && b == Dir::Up) ||
               (a == Dir::Left && b == Dir::Right) || (a == Dir::Right && b == Dir::Left);
    }

    void placeFood() {
        std::vector<Point> free;
        free.reserve(static_cast<std::size_t>(kWidth * kHeight));
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                Point p{x, y};
                if (std::find(snake_.begin(), snake_.end(), p) == snake_.end()) {
                    free.push_back(p);
                }
            }
        }
        if (free.empty()) {
            state_ = State::Won;
            return;
        }
        std::uniform_int_distribution<std::size_t> dist(0, free.size() - 1);
        food_ = free[dist(rng_)];
    }

    std::deque<Point> snake_;
    Point food_{};
    Dir dir_{Dir::Right};
    Dir pending_{Dir::Right};
    int score_{0};
    State state_{State::Running};
    std::mt19937 rng_;
};

}  // namespace

int main() {
    Terminal terminal;
    Game game;

    std::cout << "\x1b[2J";
    game.render();

    while (game.state() != State::Quit) {
        // Drena todas as teclas disponíveis neste frame.
        int key = readKey();
        while (key != -1) {
            game.handleKey(key);
            key = readKey();
        }

        if (game.state() == State::Running) {
            game.step();
        }

        game.render();
        std::this_thread::sleep_for(std::chrono::milliseconds(game.delayMs()));
    }

    std::cout << "\x1b[2J\x1b[H";
    std::cout << "Snake++ — obrigado por jogar.\n";
    return 0;
}
