R"LUA(
-- Settings & status UI for DD2 Lua Accelerator (runs in REFramework host Lua via pcall).
local A = ...
local FILE = "LuaAccel.json"
local cfg = {}
if type(json) == "table" and type(json.load_file) == "function" then
    local ok, loaded = pcall(json.load_file, FILE)
    if ok and type(loaded) == "table" then cfg = loaded end
end
if cfg.enabled == nil then cfg.enabled = true end
if cfg.jit == nil then cfg.jit = false end

local function save_cfg()
    if type(json) == "table" and type(json.dump_file) == "function" then
        pcall(json.dump_file, FILE, cfg)
    end
end

if type(re) == "table" and type(re.on_draw_ui) == "function" then
    re.on_draw_ui(function()
        if type(imgui) ~= "table" or not imgui.tree_node("DD2 Lua Accelerator " .. A.version) then return end
        local st = A.stats()
        if not st.active then
            imgui.text("Status: Inactive (incompatible REFramework / Lua build)")
        else
            imgui.text(("Status: Active (%s)"):format(st.jit and "JIT" or "Interpreter"))
            local c1, v1 = imgui.checkbox("Enabled (takes effect on Reset Scripts)", cfg.enabled)
            if c1 then cfg.enabled = v1; save_cfg() end
            local c2, v2 = imgui.checkbox("Enable JIT (experimental)", st.jit)
            if c2 then
                cfg.jit = v2
                A.set_jit(v2)
                save_cfg()
            end
            imgui.text(("Folder: %s (%d loaded, %d failed)"):format(st.dir, st.scripts_loaded, st.scripts_failed))
            imgui.text(("Fast SDK calls: %d | Fast fields: %d | Host fallbacks: %d"):format(st.fast_calls, st.fast_fields, st.host_fallbacks))
        end
        imgui.tree_pop()
    end)
end
)LUA"
