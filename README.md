# rl-card-game
training RL to play card games and other imperfect information games

## Build

Requirements: CMake 3.28+, a Clang with C++26 support, and
[libtorch](https://pytorch.org/get-started/locally/) in `~/.local/libtorch` or
`/opt/libtorch` (or pass `TORCH_PATH`). For GPU training on Linux, use a CUDA build of
libtorch and install the matching CUDA toolkit; `nvcc` is found on `PATH` or in
`/usr/local/cuda/bin` (or set `CUDACXX`). On Linux the newest installed Clang (18 to 22) is
used unless `CC`/`CXX` is set. Ninja is used when installed. CLI11, FTXUI and GoogleTest are downloaded on
the first configure. GCC does not work on macOS, because libtorch there is built against libc++.

```sh
make                              # release build
make debug                        # debug build
make test                         # build and run unit tests
make TORCH_PATH=/path/to/libtorch
make debug SANITIZE=ON            # ASan + UBSan
build/env_check                   # check the libraries and the compute device
```

## Layout

| Directory | Contents |
|---|---|
| `src/util` | utilities |
| `src/game/core` | interface shared by all games: `Game`, `State`, agents, `play_episode`, registry |
| `src/game/cards` | standard 52-card deck and poker hand evaluator |
| `src/game/<name>` | one game each, e.g. `hit_stay`, `holdem`, `liars_dice`, `scotland_yard` |
| `src/model` | neural network layers and models |
| `src/exp` | experience replay |
| `src/rl` | RL training algorithms |
| `src/ui` | terminal UI |
| `src/app` | one `main()` per file; `foo.cpp` builds `build/foo` |
| `test/<module>` | `*_test.cpp` files, built into `build/<module>_tests` |
| `data` | `checkpoints`, `models` (weights) and `runs` (logs); contents are not committed |
| `bin` | scripts to run and monitor training |

Source files are picked up automatically. To add a component, create `src/<name>/` and declare
it with its dependencies in `src/CMakeLists.txt`.

## Games

Every game implements `Game` and `State` from `src/game/core/game.h`, an interface
for imperfect-information games with explicit chance nodes, modelled on OpenSpiel.
Players see the game only through `observation_string`, `information_state_string`
and `observation_tensor`; `resample_from_infostate` redraws hidden information for
determinized search. To add a game, create `src/game/<name>/` and register it in
`src/game/core/registry.cpp`.

| Game | Rules | Simulator |
|---|---|---|
| Hit,Stay | [`src/game/hit_stay/RULES.md`](src/game/hit_stay/RULES.md) | `build/hit_stay_sim` |
| No-limit Texas hold'em | [`src/game/holdem/RULES.md`](src/game/holdem/RULES.md) | `build/holdem_sim` |
| Liar's dice | [`src/game/liars_dice/RULES.md`](src/game/liars_dice/RULES.md) | `build/liars_dice_sim` |
| Scotland Yard | [`src/game/scotland_yard/RULES.md`](src/game/scotland_yard/RULES.md) | `build/scotland_yard_sim` |

```sh
build/hit_stay_sim -n 1000 -p 3 -a threshold,random   # agent results over 1000 games
build/hit_stay_sim -n 1 -v --max-hands 5              # one game, every move shown
build/hit_stay_sim -n 1 --human 0                     # play seat 0 yourself
build/holdem_sim -n 200 -p 6 -a equity,call,random    # 6-max hold'em between baselines
build/holdem_sim -n 1 --human 0 --blind-increase-every 10
build/liars_dice_sim -n 1000 -p 4 -a probability,random  # Liar's dice baselines
build/scotland_yard_sim -n 500 -x evasive -a greedy   # Mr. X against 5 detectives
build/scotland_yard_sim -n 1 --human 0                # play Mr. X yourself
```

Games are also created by name, e.g. `make_game("holdem", {{"players", 6}, {"exact_bets", 1}})`.

## Training

```sh
bin/train.sh [--detach] <app> [args...]   # run build/<app>, logging to data/runs/
bin/monitor.sh                            # follow the latest run
bin/monitor.sh --list                     # list runs and their status
```
