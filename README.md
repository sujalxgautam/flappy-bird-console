# Flappy Bird — Console Edition (C++17)

A terminal take on Flappy Bird with production-feel polish: a start menu,
a 3-2-1 countdown, ANSI-colored block graphics, a scrolling two-tone
ground, and a clean game-over menu.

The bird sits in a fixed column and you flap (SPACE) to stay aloft while
scrolling pipes come at you. Hit a pipe or the ground and it's over. One
point per pipe passed.

A deliberately minimal C++17 project — standard library only, no external
dependencies — built to teach the fixed-timestep game loop, physics,
cross-platform non-blocking input, and a small state machine.

## Features

- **Start menu → countdown → play → game over** state machine.
- **3-2-1-GO! countdown** with a 2-second grace window before the first pipe.
- **ANSI color** — green pipes, yellow bird, two-tone scrolling ground,
  dim HUD with a bold score.
- **Full terminal clear** at startup for a clean canvas.
- **60 Hz fixed-timestep loop** so physics don't depend on render speed.

## Controls

| Key | Action |
|-----|--------|
| `1` | Start (from the menu) |
| `SPACE` | Flap (while playing) |
| `R` | Restart (on game over) |
| `M` | Return to menu |
| `Q` | Quit |

## Build & Run

### Quick build (g++)

```bash
g++ -std=c++17 -O2 -pthread main.cpp -o flappy
./flappy
```

### With CMake

```bash
cmake -B build
cmake --build build
./flappy
```

## How it works

- **Fixed-timestep loop.** Real time is accumulated and consumed in whole
  `1/60 s` ticks, so physics are stable regardless of render speed. The
  accumulator is capped so a stalled terminal cannot fast-forward the
  simulation into a collision.
- **State machine.** `Menu → Countdown → Playing → GameOver`. The bird
  is visible during the countdown but physics are paused; a 2-second grace
  window after the countdown gives the player a moment before the first
  pipe.
- **Bird physics.** Gravity of 14 cells/s², flap impulse of −5.2 cells/s,
  position tracked as a `double` so sub-cell motion is possible.
- **Pipes.** Spawn every 1.8 s, scroll one cell per tick, despawn
  off-screen. Gap position uses `std::mt19937` + `uniform_int_distribution`.
- **Collision.** The bird's current row is tested against the pipe gap
  when its column overlaps a pipe.

## What this project teaches

- The `input → update → render` loop and why it needs a fixed timestep.
- `enum class` for state and a small but real state machine.
- `<random>` used correctly: seed once, distribute properly.
- Cross-platform non-blocking input behind a small abstraction
  (`termios` on POSIX, `_getch()` on Windows).
- ANSI colors and Unicode block glyphs in a terminal renderer.
- Rendering a frame to an `ostringstream` and flushing once per tick.

## Requirements

- **Compiler:** any C++17 compiler (`g++`, `clang++`, MSVC)
- **Platform:** Linux, macOS, or Windows
- **Terminal:** ANSI color + UTF-8 support (default in modern terminals)
- **Dependencies:** standard library only
- **Threads:** `-pthread` (GCC/Clang) or `Threads::Threads` (CMake)

## Roadmap

- [ ] Half-cell bird motion using `▀` / `▄`
- [ ] Parallax background (clouds / distant hills)
- [ ] Sound (terminal bell or platform beep)
- [ ] Persisted best score across runs
- [ ] Difficulty ramp (shrinking gap over time)

## Notes

- The terminal is a deliberately constrained canvas — this project leans
  into it rather than fighting it: block glyphs and ANSI color give a
  surprisingly game-like result for zero dependencies.
- The binary is named `flappy`. Both the `g++` command and the CMake build
  produce it at the project root.

## License

MIT.