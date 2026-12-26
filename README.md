# DD2 Lua Accelerator

An experimental REFramework plugin for **Dragon's Dogma 2** that runs Lua mods in its own faster Lua runtime. The mods themselves are not changed.

> **Test version.** It has run in the real game on one PC (Linux with Proton, REFramework plugin API 1.15). It has not been tried on Windows itself. Back up your saves and `reframework/data` first.

## Does it help?

It depends on the mod. Measured in the real game with `slop/`, a test mod that is terrible on purpose: 3,000 handlers per frame, each looking everything up again, building and sorting tables, joining strings and using global variables.

| 3,000 handlers, standing still | FPS | Time for the slop |
|---|---|---|
| No slop | 53 to 54 | 0 ms |
| Normal Lua | 7.7 | 107.9 ms |
| Normal Lua with Lua Boost | 12.3 | 57.3 ms |
| **This plugin** | **19.2 to 19.5** | **36.5 to 36.9 ms** |

*Lua Boost* is a smaller plugin that keeps the normal Lua and only makes calls into the game cheaper. It is not part of this repository. The raw results are in [slop/result_in_game.json](slop/result_in_game.json).

**A real mod gains less.** With High Heel Framework and 9 to 11 characters in heels, this plugin took 1.7 to 2.2 ms per frame, and Lua Boost alone 1.7 to 2.1 ms: close to the same. Most of that time is the game's own functions, which no Lua plugin can speed up. If your FPS is limited by the graphics card, you will not see a difference at all.

## Install

1. Copy [dist/DD2LuaAccel.dll](dist/DD2LuaAccel.dll) to `reframework/plugins/`.
2. Create the folder `reframework/autorun_fast/` and **move** the mods you want to speed up there from `reframework/autorun/`, together with their helper files. Never leave a copy in both folders, the mod would run twice.
3. Start the game and open **Script Generated UI > DD2 Lua Accelerator**.
4. Tick **Enable JIT (experimental)**. Without it there is little or no gain.

To compare, untick **Enabled** and press **Reset scripts**: the same mods then run in normal Lua. To go back, move the mods back to `autorun`.

## The slop test

Copy `slop/SlopStress.lua` to `reframework/autorun/` and `slop/SlopStress_plugin.lua` to `reframework/autorun_fast/`. Both are the same code, one runs in normal Lua and one in the plugin. Open **Script Generated UI > SLOP STRESS TEST** and press **Compare automatically**. It only reads from the game and does nothing until you start it. Press **Reset scripts** afterwards.

## Known limits

- Only mods in `autorun_fast` are affected. REFramework does not show them in its own script list.
- The machine code is experimental and off by default.
- Game objects a mod is done with are kept a little longer than in normal Lua, usually up to two seconds.
- If a mod behaves differently in `autorun_fast`, that is a bug here, not in the mod. Please do not report it to the mod's author.

## Build and test

Needs gcc, g++ and `x86_64-w64-mingw32-g++`. `NATIVE=1` uses the compilers of your PC, `IMAGE=...` a container image that has them.

```bash
NATIVE=1 ./build.sh windows
```

```bash
NATIVE=1 ./build.sh linux
```

```bash
test/run.sh
```

```bash
test/extra.sh
```

The tests run every script in normal Lua and in the plugin, on a small imitation of REFramework and the game, and compare the output. Parts that need High Heel Framework are skipped, because that mod is not included; set `MOD_DIR` to a folder with its two scripts to run them.

## License

MIT, see [LICENSE](LICENSE). Lua and the REFramework plugin header have their own licenses, see [THIRD_PARTY.md](THIRD_PARTY.md). Not affiliated with Capcom or REFramework.
