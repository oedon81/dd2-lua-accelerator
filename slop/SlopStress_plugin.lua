-- SLOP STRESS TEST, plugin copy. Deliberately terrible code: every handler looks everything up again, every single frame.
-- It only reads from the game. It never changes anything. Both copies are identical apart from their names.
SLOP_P_registered = 0
SLOP_P_ms_sum = 0
SLOP_P_ms_frames = 0
SLOP_P_junk = ""
SLOP_P_total = 0
SLOP_P_t0 = 0

function SLOP_P_get_player()
    local cm = sdk.get_managed_singleton("app.CharacterManager")
    if cm == nil then return nil end
    return cm:call("get_ManualPlayer")
end

function SLOP_P_get_position(chara)
    local go = chara:call("get_GameObject")
    if go == nil then return nil end
    local tf = go:call("get_Transform")
    if tf == nil then return nil end
    return tf:call("get_Position"), go:call("get_Name")
end

function SLOP_P_make_list(pos, i)
    local list = {}
    for k = 1, 12 do
        list[#list + 1] = {id = k, name = "item_" .. k .. "_" .. i, dist = math.abs(math.sin(k * 7 + i)) * 100 + pos.x * 0}
    end
    table.sort(list, function(a, b) return a.dist < b.dist end)
    return list
end

function SLOP_P_very_important_update(i)
    local td = sdk.find_type_definition("app.Character")
    local player = SLOP_P_get_player()
    if player == nil or td == nil then return end
    local pos, name = SLOP_P_get_position(player)
    if pos == nil then return end
    local again = SLOP_P_get_position(SLOP_P_get_player())
    local moved = (pos - again):length()
    local sum = 0
    for _, e in ipairs(SLOP_P_make_list(pos, i)) do
        if string.find(e.name, "item_") and e.dist > 1 then sum = sum + e.dist * 0.5 + moved end
    end
    local ok, text = pcall(function() return string.format("%s %.2f %.2f %.2f %d", tostring(name), pos.x, pos.y, pos.z, i) end)
    if ok then SLOP_P_junk = text .. " / " .. tostring(math.floor(sum)) end
    SLOP_P_total = SLOP_P_total + sum
end

function SLOP_P_register(n)
    while SLOP_P_registered < n do
        SLOP_P_registered = SLOP_P_registered + 1
        local i = SLOP_P_registered
        re.on_frame(function()
            if SLOP_MODE ~= "plugin" or i > SLOP_COUNT then return end
            if i == 1 then SLOP_P_t0 = os.clock() end
            SLOP_P_very_important_update(i)
            if i == SLOP_COUNT then
                SLOP_P_ms_sum = SLOP_P_ms_sum + (os.clock() - SLOP_P_t0) * 1000
                SLOP_P_ms_frames = SLOP_P_ms_frames + 1
            end
        end)
    end
end

-- Handlers are only created after you ask for them in the menu, so this costs nothing in normal play.
re.on_draw_ui(function()
    if SLOP_WANT ~= nil and SLOP_P_registered < SLOP_WANT then SLOP_P_register(SLOP_WANT) end
end)
