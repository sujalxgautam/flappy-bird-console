// =============================================================================
//  main.cpp — Flappy Bird (Console Edition) — polished
// =============================================================================
//
//  PROJECT BRIEF
//  -------------
//  A terminal take on Flappy Bird with real production-feel polish:
//  a start menu, a 3-2-1 countdown, colored block graphics, a scrolling
//  ground, an animated bird, and a clean game-over menu.
//
//  The bird sits in a fixed column and you flap (SPACE) to stay aloft
//  while scrolling pipes come at you. Hit a pipe or the ground and it's
//  over. One point per pipe passed.
//
//  DIFFICULTY : Easy
//  STANDARD    : C++17
//  DEPENDENCIES: Standard library only.
//  BUILD       : g++ -std=c++17 -O2 -pthread main.cpp -o flappy
//  RUN         : ./flappy
//
//  VISUAL FEATURES
//  ---------------
//    * Plain sky (no grid dots).
//    * Green block pipes (█ in green).
//    * Yellow bird.
//    * Two-tone ground (green grass + yellow dirt) that scrolls.
//    * Dimmed HUD, bold score.
//    * Full terminal clear at startup (clean canvas on launch).
//
//  STATE MACHINE
//  -------------
//    Menu      -> user picks Start / Quit.
//    Countdown -> 3, 2, 1, GO! overlay (~1s each). Bird visible, physics paused.
//    Playing   -> normal gameplay.
//    GameOver  -> show score + best, offer Restart / Menu / Quit.
//
//  SPEED TUNING (matches the real game's feel)
//  -------------------------------------------
//    * Pipe speed     1 cell/tick
//    * Pipe spacing   1.8 s
//    * Gravity        14 cells/s²
//    * Flap impulse   -5.2 cells/s
//    * Grace window   2 s after countdown before first pipe
//
//  COMMON PITFALLS
//  ---------------
//    * rand() everywhere -> use <random> with a seeded mt19937.
//    * Variable timestep -> physics depends on framerate. Use a fixed tick.
//    * Busy loop with no sleep -> 100% CPU. sleep_for between ticks.
//    * Line-buffered std::cin -> waits for Enter. Use raw mode / _getch.
//    * Forgetting ANSI RESET -> terminal stays colored after exit.
//    * Using render::clearScreen() at startup -> only moves cursor home,
//      does NOT wipe prior terminal content. Use color::clearScreen().
//
//  LICENSE: MIT.
// =============================================================================

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
    #include <conio.h>
    #define FLAPPY_WINDOWS 1
#else
    #include <termios.h>
    #include <unistd.h>
    #include <fcntl.h>
    #define FLAPPY_WINDOWS 0
#endif

// =============================================================================
//  ANSI color helpers
// =============================================================================
namespace color {
    constexpr const char* kReset      = "\033[0m";
    constexpr const char* kBold       = "\033[1m";
    constexpr const char* kDim        = "\033[2m";
    constexpr const char* kRed        = "\033[31m";
    constexpr const char* kGreen      = "\033[32m";
    constexpr const char* kYellow     = "\033[33m";
    constexpr const char* kBlue       = "\033[34m";
    constexpr const char* kMagenta    = "\033[35m";
    constexpr const char* kCyan       = "\033[36m";
    constexpr const char* kWhite      = "\033[37m";
    constexpr const char* kBoldRed    = "\033[1;31m";
    constexpr const char* kBoldGreen  = "\033[1;32m";
    constexpr const char* kBoldYellow = "\033[1;33m";
    constexpr const char* kBoldCyan   = "\033[1;36m";
    constexpr const char* kBoldWhite  = "\033[1;37m";

    inline void clearScreen() { std::cout << "\033[H\033[2J"; }
}

// =============================================================================
//  Playfield constants
// =============================================================================
namespace cfg {
    constexpr int    kWidth        = 44;
    constexpr int    kHeight       = 18;
    constexpr int    kBirdColumn   = 8;
    constexpr int    kGroundRows   = 2;
    constexpr int    kPlayfieldHeight = kHeight - kGroundRows;
    constexpr double kTickSeconds  = 1.0 / 60.0;

    constexpr double kGravity      = 14.0;
    constexpr double kFlapImpulse  = -5.2;

    constexpr double kPipeSpacingSec = 1.8;
    constexpr int    kPipeWidth      = 4;
    constexpr int    kPipeGap        = 5;
    constexpr int    kPipeMinMargin  = 2;
    constexpr int    kPipeSpeed      = 1;

    constexpr double kPipeGraceSec   = 2.0;

    constexpr double kGroundScrollSpeed = 0.5;
    constexpr int    kCountdownTicks     = 60;
}

// =============================================================================
//  Types
// =============================================================================
enum class GameState { Menu, Countdown, Playing, GameOver };

struct Bird {
    double y        = cfg::kPlayfieldHeight / 2.0;
    double velocity = 0.0;
};

struct Pipe {
    int  x         = 0;
    int  gapTop    = 0;
    int  gapBottom = 0;
    bool scored    = false;
};

struct Game {
    GameState state  = GameState::Menu;
    Bird      bird;
    std::vector<Pipe> pipes;

    std::mt19937 rng;
    std::uniform_int_distribution<int> gapDist;

    int    score       = 0;
    int    best        = 0;
    double pipeTimer   = 0.0;
    double groundPhase = 0.0;

    int    countdownTicksLeft = 0;

    Game()
        : rng(std::random_device{}()),
          gapDist(cfg::kPipeMinMargin,
                  cfg::kPlayfieldHeight - cfg::kPipeMinMargin - cfg::kPipeGap)
    {}
};

// =============================================================================
//  Input — non-blocking key press
// =============================================================================
namespace input {

#if !FLAPPY_WINDOWS
struct RawMode {
    termios saved{};
    bool    active = false;
    void enable() {
        if (active) return;
        if (tcgetattr(STDIN_FILENO, &saved) != 0) return;
        termios raw = saved;
        raw.c_lflag &= ~(ICANON | ECHO);
        raw.c_cc[VMIN]  = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        active = true;
    }
    void disable() {
        if (!active) return;
        tcsetattr(STDIN_FILENO, TCSANOW, &saved);
        active = false;
    }
    ~RawMode() { disable(); }
};

inline std::optional<char> pollKey() {
    char c = 0;
    if (read(STDIN_FILENO, &c, 1) == 1) return c;
    return std::nullopt;
}
#else
inline std::optional<char> pollKey() {
    if (_kbhit()) return static_cast<char>(_getch());
    return std::nullopt;
}
#endif

} // namespace input

// =============================================================================
//  Game logic
// =============================================================================
namespace logic {

inline void startCountdown(Game& g) {
    g.state              = GameState::Countdown;
    g.countdownTicksLeft = cfg::kCountdownTicks * 3;
    g.bird               = Bird{};
    g.pipes.clear();
    g.score              = 0;
    g.pipeTimer          = cfg::kPipeGraceSec;
}

inline void beginPlaying(Game& g) {
    g.state         = GameState::Playing;
    g.bird.velocity = 0.0;
}

inline void spawnPipe(Game& g) {
    Pipe p;
    p.x         = cfg::kWidth;
    p.gapTop    = g.gapDist(g.rng);
    p.gapBottom = p.gapTop + cfg::kPipeGap - 1;
    p.scored    = false;
    g.pipes.push_back(p);
}

inline void flap(Game& g) {
    if (g.state == GameState::Playing) g.bird.velocity = cfg::kFlapImpulse;
}

inline void step(Game& g, double dt) {
    g.groundPhase += cfg::kGroundScrollSpeed * dt * 60.0;
    if (g.groundPhase > 1e9) g.groundPhase = 0.0;

    if (g.state == GameState::Countdown) {
        g.countdownTicksLeft -= 1;
        if (g.countdownTicksLeft <= 0) beginPlaying(g);
        return;
    }

    if (g.state != GameState::Playing) return;

    g.bird.velocity += cfg::kGravity * dt;
    g.bird.y        += g.bird.velocity * dt;

    if (g.pipeTimer > 0.0) {
        g.pipeTimer -= dt;
        if (g.pipeTimer <= 0.0) {
            spawnPipe(g);
            g.pipeTimer = cfg::kPipeSpacingSec;
        }
    } else {
        g.pipeTimer -= dt;
        if (g.pipeTimer <= 0.0) {
            spawnPipe(g);
            g.pipeTimer += cfg::kPipeSpacingSec;
        }
    }

    for (auto& p : g.pipes) p.x -= cfg::kPipeSpeed;
    g.pipes.erase(
        std::remove_if(g.pipes.begin(), g.pipes.end(),
                       [](const Pipe& p){ return p.x + cfg::kPipeWidth < 0; }),
        g.pipes.end());

    for (auto& p : g.pipes) {
        if (!p.scored && p.x + cfg::kPipeWidth < cfg::kBirdColumn) {
            p.scored = true;
            g.score += 1;
            if (g.score > g.best) g.best = g.score;
        }
    }

    const int birdRow = static_cast<int>(g.bird.y);

    if (birdRow < 0 || birdRow >= cfg::kPlayfieldHeight) {
        g.state = GameState::GameOver;
        return;
    }

    for (const auto& p : g.pipes) {
        const bool xOverlap = (cfg::kBirdColumn >= p.x) &&
                              (cfg::kBirdColumn <  p.x + cfg::kPipeWidth);
        if (!xOverlap) continue;
        if (birdRow < p.gapTop || birdRow > p.gapBottom) {
            g.state = GameState::GameOver;
            return;
        }
    }
}

} // namespace logic

// =============================================================================
//  Rendering
// =============================================================================
namespace render {

using namespace color;

inline void clearScreen() { std::cout << "\033[H"; }
inline void hideCursor(bool hide) { std::cout << (hide ? "\033[?25l" : "\033[?25h"); }

inline std::string menuScreen(const Game& g) {
    std::ostringstream out;
    out << "\n\n"
        << kBoldCyan
        << "        ███████╗██╗     █████╗ ██████╗ ██████╗ ██╗   ██╗\n"
        << "        ██╔════╝██║    ██╔══██╗██╔══██╗██╔══██╗╚██╗ ██╔╝\n"
        << "        █████╗  ██║    ███████║██████╔╝██████╔╝ ╚████╔╝ \n"
        << "        ██╔══╝  ██║    ██╔══██║██╔═══╝ ██╔══██╗  ╚██╔╝  \n"
        << "        ██║     ███████╗██║  ██║██║     ██████╔╝   ██║   \n"
        << "        ╚═╝     ╚══════╝╚═╝  ╚═╝╚═╝     ╚═════╝    ╚═╝   \n"
        << kReset << "\n"
        << kDim << "                  · · ·  console edition  · · ·\n" << kReset << "\n\n";

    out << "            " << kBold << "[1]" << kReset << "  Start\n"
        << "            " << kBold << "[2]" << kReset << "  Quit\n\n";

    if (g.best > 0)
        out << "            " << kDim << "Best: " << kBoldGreen
            << g.best << kReset << "\n";

    out << "\n            " << kCyan << "Choice: " << kReset;
    return out.str();
}

inline std::string countdownText(const Game& g) {
    const int perDigit = cfg::kCountdownTicks;
    const int t = g.countdownTicksLeft;
    if (t > perDigit * 2)  return "3";
    if (t > perDigit)      return "2";
    if (t > 1)             return "1";
    return "GO!";
}

inline std::string frame(const Game& g) {
    std::vector<std::string> grid(cfg::kPlayfieldHeight,
                                  std::string(cfg::kWidth, ' '));

    for (const auto& p : g.pipes) {
        for (int w = 0; w < cfg::kPipeWidth; ++w) {
            const int x = p.x + w;
            if (x < 0 || x >= cfg::kWidth) continue;
            for (int y = 0; y < cfg::kPlayfieldHeight; ++y) {
                if (y < p.gapTop || y > p.gapBottom) grid[y][x] = 'P';
            }
        }
    }

    const int by = std::clamp(static_cast<int>(g.bird.y), 0, cfg::kPlayfieldHeight - 1);
    grid[by][cfg::kBirdColumn] = 'B';

    std::ostringstream out;
    out << "\n";

    out << kDim << "+" << std::string(cfg::kWidth, '-') << "+" << kReset << "\n";

    for (int y = 0; y < cfg::kPlayfieldHeight; ++y) {
        out << kDim << "|" << kReset;
        for (int x = 0; x < cfg::kWidth; ++x) {
            const char c = grid[y][x];
            if (c == 'P')      out << kGreen << "█" << kReset;
            else if (c == 'B') out << kBoldYellow << "◉" << kReset;
            else               out << ' ';
        }
        out << kDim << "|" << kReset << "\n";
    }

    const int phase = static_cast<int>(g.groundPhase) % 3;
    out << kDim << "+" << kReset;
    for (int x = 0; x < cfg::kWidth; ++x) {
        const bool grass = ((x + phase) % 3) == 0;
        out << (grass ? kBoldGreen : kGreen) << (grass ? "▀" : "▄") << kReset;
    }
    out << kDim << "+" << kReset << "\n";

    out << kDim << "+" << kReset;
    for (int x = 0; x < cfg::kWidth; ++x) {
        const bool dirt = ((x + phase) % 2) == 0;
        out << (dirt ? kBoldYellow : kYellow) << (dirt ? "▄" : "▀") << kReset;
    }
    out << kDim << "+" << kReset << "\n";

    out << "\n  " << kDim << "Score: " << kReset << kBoldWhite << g.score << kReset
        << kDim << "    Best: " << kReset << kBoldGreen << g.best << kReset << "\n";

    if (g.state == GameState::Countdown) {
        out << "\n  " << kBoldYellow << "      " << countdownText(g) << kReset << "\n";
    } else if (g.state == GameState::Playing) {
        out << "  " << kDim << "[SPACE] flap   [Q] menu" << kReset << "\n";
    } else if (g.state == GameState::GameOver) {
        out << "\n  " << kBoldRed << "══════ GAME OVER ══════" << kReset << "\n"
            << "\n  " << kBold << "[R]" << kReset << " Restart   "
            << kBold << "[M]" << kReset << " Menu   "
            << kBold << "[Q]" << kReset << " Quit\n"
            << "  " << kCyan << "Choice: " << kReset;
    }
    return out.str();
}

} // namespace render

// =============================================================================
//  Main loop
// =============================================================================
int main() {
    using clock = std::chrono::steady_clock;

#if !FLAPPY_WINDOWS
    input::RawMode raw;
    raw.enable();
#endif
    render::hideCursor(true);

    // Full terminal clear at startup — matches Tic-Tac-Toe and the others.
    // NOTE: render::clearScreen() only moves the cursor home; it does NOT
    // wipe prior terminal content. color::clearScreen() does a full clear.
    // Use the full clear here, once, at startup.
    color::clearScreen();

    Game game;

    auto   last        = clock::now();
    double accumulator = 0.0;

    auto drainKeys = [&]() -> std::vector<char> {
        std::vector<char> keys;
        while (auto c = input::pollKey()) keys.push_back(*c);
        return keys;
    };

    bool running = true;
    while (running) {
        const auto keys = drainKeys();

        for (char ch : keys) {
            if ((ch == 'q' || ch == 'Q') &&
                (game.state == GameState::Menu || game.state == GameState::GameOver)) {
                running = false;
                break;
            }

            switch (game.state) {
                case GameState::Menu:
                    if (ch == '1') logic::startCountdown(game);
                    if (ch == '2') running = false;
                    break;

                case GameState::Countdown:
                    break;

                case GameState::Playing:
                    if (ch == ' ')  logic::flap(game);
                    if (ch == 'q' || ch == 'Q') game.state = GameState::Menu;
                    break;

                case GameState::GameOver:
                    if (ch == 'r' || ch == 'R') logic::startCountdown(game);
                    if (ch == 'm' || ch == 'M') game.state = GameState::Menu;
                    if (ch == 'q' || ch == 'Q') running = false;
                    break;
            }
        }
        if (!running) break;

        const auto now = clock::now();
        accumulator += std::chrono::duration<double>(now - last).count();
        last = now;
        accumulator = std::min(accumulator, 0.25);

        while (accumulator >= cfg::kTickSeconds) {
            logic::step(game, cfg::kTickSeconds);
            accumulator -= cfg::kTickSeconds;
        }

        render::clearScreen();
        if (game.state == GameState::Menu) {
            std::cout << render::menuScreen(game) << std::flush;
        } else {
            std::cout << render::frame(game) << std::flush;
        }

        std::this_thread::sleep_for(
            std::chrono::duration<double>(cfg::kTickSeconds) / 2);
    }

    render::hideCursor(false);
    std::cout << "\n" << color::kBoldGreen
              << "Thanks for playing!\n" << color::kReset;
    return 0;
}