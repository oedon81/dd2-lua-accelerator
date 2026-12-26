-- SLOP STRESS TEST, normal copy. Deliberately terrible code: every handler looks everything up again, every single frame.
-- It only reads from the game. It never changes anything. Both copies are identical apart from their names.
SLOP_N_registered = 0
SLOP_N_ms_sum = 0
SLOP_N_ms_frames = 0
SLOP_N_junk = ""
SLOP_N_total = 0
SLOP_N_t0 = 0

function SLOP_N_get_player()
    local cm = sdk.get_managed_singleton("app.CharacterManager")
    if cm == nil then return nil end
    return cm:call("get_ManualPlayer")
end

function SLOP_N_get_position(chara)
    local go = chara:call("get_GameObject")
    if go == nil then return nil end
    local tf = go:call("get_Transform")
    if tf == nil then return nil end
    return tf:call("get_Position"), go:call("get_Name")
end

function SLOP_N_make_list(pos, i)
    local list = {}
    for k = 1, 12 do
        list[#list + 1] = {id = k, name = "item_" .. k .. "_" .. i, dist = math.abs(math.sin(k * 7 + i)) * 100 + pos.x * 0}
    end
    table.sort(list, function(a, b) return a.dist < b.dist end)
    return list
end

function SLOP_N_very_important_update(i)
    local td = sdk.find_type_definition("app.Character")
    local player = SLOP_N_get_player()
    if player == nil or td == nil then return end
    local pos, name = SLOP_N_get_position(player)
    if pos == nil then return end
    local again = SLOP_N_get_position(SLOP_N_get_player())
    local moved = (pos - again):length()
    local sum = 0
    for _, e in ipairs(SLOP_N_make_list(pos, i)) do
        if string.find(e.name, "item_") and e.dist > 1 then sum = sum + e.dist * 0.5 + moved end
    end
    local ok, text = pcall(function() return string.format("%s %.2f %.2f %.2f %d", tostring(name), pos.x, pos.y, pos.z, i) end)
    if ok then SLOP_N_junk = text .. " / " .. tostring(math.floor(sum)) end
    SLOP_N_total = SLOP_N_total + sum
end

function SLOP_N_register(n)
    while SLOP_N_registered < n do
        SLOP_N_registered = SLOP_N_registered + 1
        local i = SLOP_N_registered
        re.on_frame(function()
            if SLOP_MODE ~= "normal" or i > SLOP_COUNT then return end
            if i == 1 then SLOP_N_t0 = os.clock() end
            SLOP_N_very_important_update(i)
            if i == SLOP_COUNT then
                SLOP_N_ms_sum = SLOP_N_ms_sum + (os.clock() - SLOP_N_t0) * 1000
                SLOP_N_ms_frames = SLOP_N_ms_frames + 1
            end
        end)
    end
end

-- Handlers are only created after you ask for them in the menu, so this costs nothing in normal play.
re.on_draw_ui(function()
    if SLOP_WANT ~= nil and SLOP_N_registered < SLOP_WANT then SLOP_N_register(SLOP_WANT) end
end)

-- Control panel: only in the normal copy.
SLOP_MODE = "off"
SLOP_COUNT = 3000
SLOP_WANT = nil
do
    local results, compare, status = {}, nil, ""
    local frames, last, fps = 0, os.clock(), 0
    local order = {"off", "normal", "plugin", "off", "normal", "plugin"}
    local cfg = json.load_file("LuaAccel.json")
    local plugin_on = type(cfg) == "table" and cfg.enabled ~= false
    local function reset_ms() SLOP_N_ms_sum, SLOP_N_ms_frames, SLOP_P_ms_sum, SLOP_P_ms_frames = 0, 0, 0, 0 end
    local function ms(mode)
        if mode == "normal" and SLOP_N_ms_frames > 0 then return SLOP_N_ms_sum / SLOP_N_ms_frames end
        if mode == "plugin" and (SLOP_P_ms_frames or 0) > 0 then return SLOP_P_ms_sum / SLOP_P_ms_frames end
        return 0
    end
    local function set_mode(m) SLOP_MODE = m; reset_ms() end
    re.on_frame(function()
        frames = frames + 1
        local now = os.clock()
        if now - last >= 1 then fps = frames / (now - last); frames, last = 0, now end
        local c = compare
        if not c then return end
        c.n = c.n + 1
        if not c.measuring then
            if now - c.start >= 2 then c.measuring, c.t, c.n = true, now, 0; reset_ms() end
        elseif now - c.t >= 5 then
            local r = c.sum[order[c.step]]
            r.fps = r.fps + c.n / (now - c.t) / 2
            r.ms = r.ms + ms(order[c.step]) / 2
            c.step = c.step + 1
            if order[c.step] then
                set_mode(order[c.step]); c.start, c.measuring = now, false
            else
                compare = nil
                set_mode("off")
                results = {handlers = SLOP_COUNT, plugin_active = plugin_on, time = os.date("%H:%M:%S"), off = c.sum.off, normal = c.sum.normal, plugin = c.sum.plugin}
                local all = json.load_file("SlopStress_result.json")
                if type(all) ~= "table" then all = {} end
                all[#all + 1] = results
                json.dump_file("SlopStress_result.json", all)
                status = "Done. Saved to reframework/data/SlopStress_result.json"
            end
        end
    end)
    re.on_draw_ui(function()
        if not imgui.tree_node("SLOP STRESS TEST") then return end
        imgui.text(("FPS: %.1f   mode: %s   handlers: %d"):format(fps, SLOP_MODE, SLOP_COUNT))
        if not plugin_on then imgui.text("The plugin is switched off, so both modes run in normal Lua right now!") end
        if compare then
            imgui.text(("Comparing, step %d of %d (%s). Stand still."):format(compare.step, #order, order[compare.step]))
            if imgui.button("Cancel") then compare = nil; set_mode("off") end
        else
            local changed, v = imgui.slider_int("Terrible handlers per frame", SLOP_COUNT, 100, 10000)
            if changed then SLOP_COUNT = math.max(100, math.min(10000, math.floor(v))); reset_ms(); if SLOP_MODE ~= "off" then SLOP_WANT = SLOP_COUNT end end
            if imgui.button("Off") then set_mode("off") end
            imgui.same_line()
            if imgui.button("Slop in NORMAL LUA") then SLOP_WANT = SLOP_COUNT; set_mode("normal") end
            imgui.same_line()
            if imgui.button("Slop in the PLUGIN") then SLOP_WANT = SLOP_COUNT; set_mode("plugin") end
            if SLOP_MODE ~= "off" then imgui.text(("This slop takes %.2f ms per frame"):format(ms(SLOP_MODE))) end
            if imgui.button("Compare automatically (42 seconds, stand still)") then
                SLOP_WANT = SLOP_COUNT
                status = ""
                set_mode("off")
                compare = {step = 1, start = os.clock(), measuring = false, n = 0, sum = {off = {fps = 0, ms = 0}, normal = {fps = 0, ms = 0}, plugin = {fps = 0, ms = 0}}}
            end
        end
        if results.off then
            imgui.text(("Last result, %d handlers:"):format(results.handlers))
            for _, m in ipairs({"off", "normal", "plugin"}) do imgui.text(("  %-7s %6.1f FPS   %6.2f ms of slop"):format(m, results[m].fps, results[m].ms)) end
        end
        if status ~= "" then imgui.text(status) end
        imgui.text("Press Reset scripts afterwards to remove all handlers again.")
        imgui.tree_pop()
    end)
end
