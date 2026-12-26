# DD2 Lua Boost 0.1.3

A REFramework plugin for Dragon's Dogma 2 that makes Lua mods run faster without changing them. Made with Claude.

**Status: test version.** Version 0.1.2 was used in the game: with one mod list, all Lua mods together went from 5.0 to 2.8 ms per frame (1.8x). Version 0.1.3 passes every check in a simulated REFramework and has not been tried in the game yet.

## Install
Put [dist/DD2LuaBoost.dll](dist/DD2LuaBoost.dll) in `reframework/plugins/` in the game folder.
To remove it, delete that file. It changes no game files, saves or other mods.

## Check that it works
Open the REFramework menu, then **Script Generated UI > DD2 Lua Boost**.
- **Enabled** switches it on and off while playing.
- **Compare off and on** takes about 20 seconds and shows the time each mod used, with and without it. Stand still and keep menus closed. The result is also saved to `reframework/data/LuaBoost_result.json`.

`re2_framework_log.txt` has a line starting with `[LuaBoost]` that says whether it is active.

## What it does
Lua mods call the game through REFramework. Each call looks up the method by name, takes a lock, and works out the result type from its name. The plugin remembers those answers. It still uses REFramework's own Lua and its own `invoke` for every game call.

- `obj:call`, `obj:method()`, `method:call`, `get_field`, `obj.field`, `field:get_data`
- `Vector2f/3f/4f` and `Quaternion`: reading parts and creating them
- lookups in the type database, and `tostring` for whole numbers

It cannot speed up a mod's own Lua code, only its use of the game.

## Safety
- Works with REFramework plugin API 1.15 (November 2026) and 1.17 (December 2026).
- Checks at startup how REFramework stores things. Whatever looks different stays on the original path.
- The first two reads of every getter and field are compared with REFramework's own result. One that keeps differing goes back to the original for good.
- An access to an object the game has already freed stays a Lua error, as in REFramework.
- A function that another mod has replaced is left alone when the boost is switched off or on.

## Good to know for mod authors
When a mod passes wrong arguments, the error text can lose the file name and line number while the boost is on. Untick **Enabled** to see where the error comes from.

## Changes in 0.1.3
- Endless recursion in a mod no longer crashes the game with a REFramework whose Lua uses C++ exceptions.
- **Enabled** and **Compare** no longer remove another mod's own replacement of a function.
- Long loops no longer pile up memory when Lua collects garbage by itself, and an error in a finalizer no longer stops the collection.
- **Reset scripts** no longer leaks memory each time.
- Small differences from REFramework removed: functions of freed objects, fields named like a REFramework function, very large whole numbers in vectors.

## Building and testing
`./build.sh` builds the DLL (`./build.sh linux` for a native test build). `test/run.sh` runs the behaviour and stress tests under Proton's Wine (`test/run.sh linux` natively).

`test/host.cpp` is a fake REFramework, a model of the real bindings and not the real code. It cannot show how the plugin works together with the real sol2 library, other plugins or the game's threads. That needs a test in the game.

## Licenses
Contains Lua 5.4.3, Copyright (C) 1994-2021 Lua.org, PUC-Rio (MIT, see [dist/DD2LuaBoost.licenses.txt](dist/DD2LuaBoost.licenses.txt)). The REFramework plugin header is by praydog (MIT).
