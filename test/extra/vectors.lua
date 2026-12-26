local function T(n,f) local r=table.pack(pcall(f)) for i=1,r.n do r[i]=tostring(r[i]) end print(n,table.concat(r," ")) end
for i=1,6 do
T("set"..i,function() local v=Vector3f.new(1,2,3) v.x=5 local w=v w.y=6 return v.x,v.y,w.x end)
T("inplace"..i,function() local v=Vector3f.new(3,0,4) v:normalize() return v.x,v.z end)
T("incr"..i,function() local v=Vector3f.new(1,1,1) for k=1,3 do v.z=v.z+k end return v.z end)
T("tab"..i,function() local t={p=Vector3f.new(1,1,1)} t.p.x=9 return t.p.x end)
T("arg"..i,function() local v=Vector3f.new(1,1,1) local function f(a) a.x=7 end f(v) return v.x end)
T("add"..i,function() return (Vector3f.new(1,2,3)+Vector3f.new(1,1,1)).z end)
T("hostobj"..i,function() return (HOSTOBJ(1)+HOSTOBJ(2)).v end) end
