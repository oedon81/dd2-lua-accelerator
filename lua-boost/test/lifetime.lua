-- Game objects a mod touched once must be let go as quickly as without the plugin.
local frame, chars = 0, {}
local function held() local n = 0; for _ in pairs(_sol_lua_push_objects) do n = n + 1 end; return n end
local log = {}
re.on_frame(function()
    frame = frame + 1
    for i = 1, 300 do local _ = {i} end   -- other mods make garbage all the time, that is what drives the collector
    if frame <= 40 and frame % 2 == 0 then   -- like a cutscene: many objects looked at for a short time
        local list = sdk.call_native_func():call("findComponents(System.Type)", sdk.typeof("app.Character"))
        for i = 0, list:get_size() - 1 do
            local ch = list:get_element(i)
            local go = ch:call("get_GameObject"); local t = go:call("get_Transform"); local sw = ch:call("get_HumanPartSwapper")
            local item = sw:get_field("_PantsSwapItem"); local mesh = sw:get_field("_PantsLgMesh"); local holder = mesh:call("getMesh")
            local eye = t:call("get_Child"):call("get_GameObject"); local j = t:call("get_Joints")
        end
    end
    for _, f in ipairs({41, 43, 45, 60, 120, 300, 600}) do if frame == f then log[#log + 1] = f .. ":" .. held() end end
    if frame == 600 then print("objects still held after frame  " .. table.concat(log, "  ")) end
end)
