-- Fake re, json, fs, imgui and log for the test host.
local cbs={}
local data
local function on(k,f) cbs[k]=cbs[k] or {};table.insert(cbs[k],f) end
re={on_pre_application_entry=function(n,f) on("pre:"..n,f) end,on_application_entry=function(n,f) on("post:"..n,f) end,on_frame=function(f) on("frame",f) end,on_draw_ui=function(f) on("ui",f) end,on_script_reset=function(f) end,on_config_save=function(f) end}
function fire(k) if k=="status" then local r=data["LuaBoost_result.json"] if r then print(("compare: off %.3f ms (%d frames), on %.3f ms (%d frames)"):format(r.off,r.frames_off,r.on,r.frames_on)) for _,m in ipairs(r.rows) do print("",m.name,("%.3f -> %.3f"):format(m.off,m.on)) end for k,v in pairs(r.stats) do print("",k,v) end end for i=-3,4 do local g=HH_FootwearAPI_v1 and HH_FootwearAPI_v1.get(i);if g then print(i,"enabled",g.enabled,"ready",g.ready,"pose",g.pose_ready,"profile",g.profile_id) end end return end
  for _,f in ipairs(cbs[k] or {}) do f() end end
sdk.PreHookResult={CALL_ORIGINAL=0,SKIP_ORIGINAL=1}
log={info=os.getenv("MISS") and print or function() end,error=print,warn=function() end,debug=function() end}
local toe=os.getenv("TOE") and 90 or nil
data={["HH_UserSettings.json"]={version=1,enabled=true,scope="all",world_range=tonumber(os.getenv("RANGE") or "30"),characters={}},["HH_ProfileOverrides.json"]={version=1},
 ["HighHeelFramework\\profiles\\test_heel.json"]={schema_version=1,id="test_heel",kind="native",match={mesh="character/test/heel_f.mesh",component="PantsLg"},pose={height_offset_cm=6,foot_pitch_deg=40,toe_counter_pitch_deg=40,ankle_forward_mm=10,ankle_vertical_mm=-10,toe_width_pct=toe}}}
json={load_file=function(n) return data[n] end,dump_file=function(n,t) data[n]=t return true end,load_string=function() end,dump_string=function() return "" end}
fs={glob=function(p) if p:find("HighHeelFramework",1,true) and not p:find("local_profiles",1,true) then return {"HighHeelFramework\\profiles\\test_heel.json"} end return {} end}
local dbg=os.getenv("DBG")
imgui=setmetatable({tree_node=function() return true end,collapsing_header=function() return true end,button=function(l) if os.getenv("COMPARE") and l:find("Compare",1,true) and not COMPARED then COMPARED=true return true end return false end,checkbox=function(l,v) if dbg and l:find("Debug",1,true) and not v then return true,true end return false,v end,
 combo=function(l,i) return false,i end,slider_float=function(l,v) return false,v end,slider_int=function(l,v) return false,v end,drag_float=function(l,v) return false,v end,input_text=function(l,v) return false,v end},{__index=function() return function() return false end end})
-- BREAK=... imitates a REFramework this plugin does not know. Mods must keep working either way.
local br = os.getenv("BREAK")
if br == "tomo" then sdk.to_managed_object = nil
elseif br == "typeof" then sdk.typeof = function() error("no") end
elseif br == "string" then sdk.create_managed_string = function() error("no") end
elseif br == "find" then local f = sdk.find_type_definition; sdk.find_type_definition = function(n) return f(n) end
elseif br == "vector" then local f = Vector3f.new; Vector3f.new = function(...) return f(...) end
elseif br == "cache" then _sol_lua_push_objects = nil; _sol_lua_push_objects = setmetatable({}, {__index = function() end})
elseif br == "json" then json = nil
elseif br == "error" then error = function(m) return m end end

data["HH_UserSettings.json"]={version=1,enabled=true,scope="all",gender="female",world_range=0}
data["HighHeelFramework\\profiles\\alt.json"]={schema_version=1,id="alt_heel",kind="alternate",name="Alt",alternate_mesh="character/test/heel_alt.mesh",
 match={mesh="character/test/flat_f.mesh",mesh_id=777,component="PantsLg",gender=1910070090,pants_styles={555}},pose={height_offset_cm=6,foot_pitch_deg=40,toe_counter_pitch_deg=40,ankle_forward_mm=10,ankle_vertical_mm=-10}}
fs={glob=function(p) if p:find("HighHeelFramework",1,true) and not p:find("local_profiles",1,true) then return {"HighHeelFramework\\profiles\\alt.json"} end return {} end}
