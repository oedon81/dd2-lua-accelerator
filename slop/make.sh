#!/usr/bin/env bash
# Makes the two identical copies from the templates, so they can only differ in their names.
cd "$(dirname "$0")"; gen() { sed -e "s/@P@/$1/g; s/@WHO@/$2/g" worker.lua.in; }
{ gen SLOP_N normal; cat panel.lua.in; } > SlopStress.lua; gen SLOP_P plugin > SlopStress_plugin.lua
