local function P(n,...) local r={} for i=1,select("#",...) do local v=select(i,...) local t=type(v) r[i]=(t=="table" or t=="function" or t=="userdata") and t or tostring(v) end print(n,table.concat(r," ")) end
local function T(n,f,...) P(n,pcall(f,...)) end
local a,b=Vector3f.new(1,2,3),Vector3f.new(4,5,6)
for i=1,8 do
 T("add"..i,function() local c=a+b return c.x,c.y,c.z end) T("sub"..i,function() local c=b-a return c.x,c.y,c.z end) T("mul"..i,function() local c=a*2 return c.x,c.y,c.z end) T("mulv"..i,function() return (a*b).z end) T("unm"..i,function() return (-a).y end)
 T("len"..i,function() return (b-a):length() end) T("dot"..i,function() return a:dot(b) end) T("norm"..i,function() return b:normalized():length() end) T("lerp"..i,function() return a:lerp(b,0.5).x end) T("v4"..i,function() return a:to_vec4().w end)
 T("eq"..i,function() return a==Vector3f.new(1,2,3),a==b,a~=b,rawequal(a,a) end) T("set"..i,function() local v=Vector3f.new(0,0,0) v.x=5 local w=v w.y=6 return v.x,v.y,w.x end) T("tostr"..i,function() return tostring(a) end) T("bad"..i,function() return a.nope end) T("type"..i,function() return type(a),type(Vector3f),getmetatable(a)~=nil end)
end
local seen={} T("hook",function() return sdk.hook("m",function(args) seen[#seen+1]=type(args[2]) local st=thread.get_hook_storage() st.this=args[1] st.n=(st.n or 0)+1 args[3]=sdk.float_to_ptr(2) if #seen%2==0 then return sdk.PreHookResult.SKIP_ORIGINAL end end,function(rv) local st=thread.get_hook_storage() seen[#seen+1]=sdk.to_int64(st.this) if st.n==1 then return sdk.to_ptr(1) end return rv end) end)
T("hook2",function() return sdk.hook("m",nil,function(rv) return rv end) end) T("hook3",function() return sdk.hook("m",function(a) a[2]=5 return a[1]==a[3] end,nil) end) T("ptr",function() local p=sdk.to_ptr(1) return p==sdk.to_ptr(2),type(p),sdk.to_int64(p) end)
re.on_frame(function() if not D then D=true for r=1,3 do for _,s in ipairs(runhooks()) do print(s) end end print(#seen,table.concat(seen," ",1,8)) end end)
local ok,e=pcall(function() error(Vector3f.new(1,2,3)) end) P("errvec",ok,type(e),e.y)
local keyed={} local p=sdk.to_ptr(1) keyed[p]="k" P("ptrkey",keyed[sdk.to_ptr(1)])
local s=sdk.find_type_definition("System.String") local k2={[s]=1} P("tdkey",k2[sdk.find_type_definition("System.String")],s==sdk.find_type_definition("System.String"))
