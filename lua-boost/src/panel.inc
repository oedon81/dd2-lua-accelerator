R"LUA(
-- Settings panel and timing for DD2 Lua Boost. Runs once, before any mod is loaded.
local B = ...
local FILE = "LuaBoost.json"
local cfg = json.load_file(FILE)
if type(cfg) ~= "table" then cfg = {} end
if cfg.enabled == nil then cfg.enabled = true end
if B.active and not cfg.enabled then B.set(false) end

local measuring = false
local function label(fn)
    local ok, i = pcall(debug.getinfo, fn, "S")
    local s = ok and i and i.short_src or "?"
    return s:match("([^/\\]+)$") or s
end
local function timed(fn)
    if type(fn) ~= "function" then return fn end
    local id, enter, leave = B.new_timer(label(fn)), B.enter, B.leave
    return function(...)
        if not measuring then return fn(...) end
        enter(id)
        return leave(id, fn(...))
    end
end
for _, n in ipairs({"on_frame", "on_draw_ui", "on_pre_gui_draw_element", "on_gui_draw_element"}) do
    local f = re[n]
    if f then re[n] = function(fn, ...) return f(timed(fn), ...) end end
end
for _, n in ipairs({"on_pre_application_entry", "on_application_entry"}) do
    local f = re[n]
    if f then re[n] = function(name, fn, ...) return f(name, timed(fn), ...) end end
end
if sdk.hook then
    local f = sdk.hook
    sdk.hook = function(m, pre, post, ...) return f(m, timed(pre), timed(post), ...) end
end
if sdk.hook_vtable then
    local f = sdk.hook_vtable
    sdk.hook_vtable = function(o, m, pre, post, ...) return f(o, m, timed(pre), timed(post), ...) end
end

-- Comparison: switches the boost off and on every 2 seconds, 4 times each, and averages the time spent in Lua mods.
local WINDOW, ROUNDS, SETTLE = 2.0, 8, 10
local test, result, note
local function add(into, frames)
    into.frames = into.frames + frames
    for _, t in ipairs(B.timers(true)) do
        if t.calls > 0 then into.mods[t.name] = (into.mods[t.name] or 0) + t.ms end
    end
end
local function start()
    test = {round = 1, frames = 0, skip = SETTLE, t = os.clock(), off = {frames = 0, mods = {}}, on = {frames = 0, mods = {}}}
    result, note = nil, nil
    measuring = true
    B.set(false)
    B.timers(true)
end
local function finish()
    measuring = false
    B.set(cfg.enabled)
    local rows, sum = {}, {off = 0, on = 0}
    for name in pairs(test.off.mods) do
        local a, b = test.off.mods[name] / math.max(1, test.off.frames), (test.on.mods[name] or 0) / math.max(1, test.on.frames)
        rows[#rows + 1] = {name = name, off = a, on = b}
        sum.off, sum.on = sum.off + a, sum.on + b
    end
    table.sort(rows, function(x, y) return x.off > y.off end)
    result = {rows = rows, off = sum.off, on = sum.on, frames_off = test.off.frames, frames_on = test.on.frames, stats = B.stats(), version = B.version}
    json.dump_file("LuaBoost_result.json", result)
    test = nil
end
re.on_frame(function()
    if not test then return end
    if test.skip > 0 then   -- let the caches settle after switching
        test.skip = test.skip - 1
        if test.skip == 0 then B.timers(true); test.t = os.clock(); test.frames = 0 end
        return
    end
    test.frames = test.frames + 1
    if os.clock() - test.t < WINDOW then return end
    local on = test.round % 2 == 0
    add(on and test.on or test.off, test.frames)
    test.round = test.round + 1
    if test.round > ROUNDS then finish() return end
    B.set(test.round % 2 == 0)
    test.skip = SETTLE
end)

re.on_draw_ui(function()
    if not imgui.tree_node("DD2 Lua Boost " .. B.version) then return end
    if not B.active then
        imgui.text("Not active: this REFramework version is not supported. Mods run normally.")
    elseif test then
        imgui.text(("Comparing... step %d of %d. Stand still and keep menus closed."):format(test.round, ROUNDS))
        if imgui.button("Stop") then finish() result = nil end
    else
        local changed, v = imgui.checkbox("Enabled", cfg.enabled)
        if changed then cfg.enabled = v; B.set(v); json.dump_file(FILE, cfg) end
        if imgui.button("Compare off and on (about 20 seconds)") then start() end
    end
    if result then
        imgui.text(("All mods: %.3f ms per frame off, %.3f ms on (%.2fx)"):format(result.off, result.on, result.on > 0 and result.off / result.on or 0))
        for i = 1, math.min(15, #result.rows) do
            local r = result.rows[i]
            imgui.text(("  %-34s %.3f -> %.3f ms"):format(r.name, r.off, r.on))
        end
    end
    if B.active and imgui.tree_node("Details") then
        local s = B.stats()
        imgui.text(("Fast calls %d, original calls %d"):format(s.fast_calls, s.original_calls))
        imgui.text(("Methods and fields: %d fast, %d original, %d being checked"):format(s.fast_entries, s.original_entries, s.checking_entries))
        imgui.text(("Turned off after a mismatch: %d"):format(s.mismatches))
        imgui.tree_pop()
    end
    imgui.tree_pop()
end)
)LUA"
