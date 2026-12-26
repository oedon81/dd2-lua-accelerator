-- Fake re, json, fs, imgui and log for the test host.
local cbs={}
local data
local function on(k,f) cbs[k]=cbs[k] or {};table.insert(cbs[k],f) end
re={on_pre_application_entry=function(n,f) on("pre:"..n,f) end,on_application_entry=function(n,f) on("post:"..n,f) end,on_frame=function(f) on("frame",f) end,on_draw_ui=function(f) on("ui",f) end,on_script_reset=function(f) end,on_config_save=function(f) end}
function fire(k) if k=="status" then local r=data["LuaBoost_result.json"] if r then print(("compare: off %.3f ms (%d frames), on %.3f ms (%d frames)"):format(r.off,r.frames_off,r.on,r.frames_on)) for _,m in ipairs(r.rows) do print("",m.name,("%.3f -> %.3f"):format(m.off,m.on)) end for k,v in pairs(r.stats) do print("",k,v) end end for i=-3,4 do local g=HH_FootwearAPI_v1 and HH_FootwearAPI_v1.get(i);if g then print(i,"enabled",g.enabled,"ready",g.ready,"pose",g.pose_ready,"profile",g.profile_id) end end return end
  for _,f in ipairs(cbs[k] or {}) do f() end end
sdk.hook=function() end sdk.PreHookResult={CALL_ORIGINAL=0,SKIP_ORIGINAL=1}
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

-- extra: closer to the real REFramework
do
  local function vt(T,n) local mt=getmetatable(n==3 and T.new(1,2,3) or T.new(1,2,3,4)); if not mt then return end
    local old=mt.__index; local names={"x","y","z","w"}; local M={}
    local function g(v,i) return (type(old)=="function" and old(v,names[i])) or v[names[i]] end
    local function mk(f) if n==3 then return T.new(f(1),f(2),f(3)) end return T.new(f(1),f(2),f(3),f(4)) end
    M.length=function(v) local s=0 for i=1,n do s=s+g(v,i)^2 end return s^0.5 end
    M.dot=function(a,b) local s=0 for i=1,n do s=s+g(a,i)*g(b,i) end return s end
    M.normalized=function(v) local l=M.length(v) return mk(function(i) return g(v,i)/l end) end
    M.lerp=function(a,b,t) return mk(function(i) return g(a,i)+(g(b,i)-g(a,i))*t end) end
    M.to_vec4=function(v) return Vector4f.new(g(v,1),g(v,2),g(v,3),9) end
    mt.__add=function(a,b) return mk(function(i) return g(a,i)+g(b,i) end) end mt.__sub=function(a,b) return mk(function(i) return g(a,i)-g(b,i) end) end
    mt.__mul=function(a,b) if type(b)=="number" then return mk(function(i) return g(a,i)*b end) end return mk(function(i) return g(a,i)*g(b,i) end) end
    mt.__unm=function(a) return mk(function(i) return -g(a,i) end) end mt.__eq=function(a,b) for i=1,n do if g(a,i)~=g(b,i) then return false end end return true end
    local setf=__vset local ix={x=1,y=2,z=3,w=4} if setf then mt.__newindex=function(v,k,x) setf(v,ix[k],x) end M.normalize=function(v) local l=M.length(v) for i=1,n do setf(v,i,g(v,i)/l) end end end
    mt.__tostring=function(a) return "vec" end
    mt.__index=function(v,k) local m=M[k] if m then return m end if type(old)=="function" then return old(v,k) end return old and old[k] end end
  vt(Vector3f,3) vt(Vector4f,4)
  local function lp() local x=function() return cbs end return debug.upvalueid(x,1) end
  local P1,P2=lp(),lp() local hooks={} local ids={[P1]=1,[P2]=2}
  sdk.hook=function(m,pre,post,ig) hooks[#hooks+1]={m=m,pre=pre,post=post} return #hooks end
  sdk.to_ptr=function(v) return P1 end sdk.to_int64=function(v) if type(v)=="userdata" then return 100+(ids[v] or 0) end return v end sdk.float_to_ptr=function(f) return P2 end sdk.to_float=function(p) return 1.5 end
  local store={} thread={get_hook_storage=function() return store end,get_id=function() return 1 end}
  function runhooks() local out={} for i,h in ipairs(hooks) do store={} local a={P1,P2,P1} local r=h.pre and h.pre(a) local rv=P2 if h.post then rv=h.post(P2) end out[#out+1]=("hook %d: pre %s args %s %s post %s"):format(i,tostring(r),type(a[2]),tostring(ids[a[2]] or a[2]),type(rv).." "..tostring(ids[rv] or rv)) end return out end
end

do local mm={} mm.__index=mm mm.__add=function(a,b) return setmetatable({v=a.v+b.v},mm) end HOSTOBJ=function(v) return setmetatable({v=v},mm) end end
