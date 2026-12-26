local function T(n,f) local r=table.pack(pcall(f)) for i=1,r.n do local t=type(r[i]) r[i]=(t=="table" or t=="function" or t=="userdata") and t or tostring(r[i]):gsub("^.-:%d+: ","") end print(n,table.concat(r," ",1,r.n)) end
MYG=1 local nilv
T("rawget_G",function() return rawget(_G,"MYG"),_G.MYG,_G["MYG"] end) T("rawset_G",function() rawset(_G,"RS",5) return RS,_G.RS end)
T("pairs_G",function() local n,f=0 for k,v in pairs(_G) do if k=="MYG" then f=v end end return f,type(next(_G)) end)
T("G_eq",function() return _G==_ENV,_G._G==_G,_G.print==print end) T("del",function() DELME=1 DELME=nil return DELME,rawget(_G,"DELME") end)
T("setmt_G",function() setmetatable(_G,{__index=function(_,k) return k=="AUTO" and "auto" or nil end,__newindex=function(t,k,v) rawset(t,k,v==7 and "seven" or v) end}) local a=AUTO SEVEN=7 local b=SEVEN setmetatable(_G,nil) return a,b,AUTO end)
T("override",function() local old=tostring tostring=function(x) return "T"..old(x) end local r=tostring(1) tostring=old return r,tostring(2) end)
T("env",function() local e=setmetatable({},{__index=_G}) local f=load("zz=3 return zz,MYG","c","t",e) local a,b=f() return a,b,zz,e.zz end)
T("loadglobal",function() load("LG=9")() return LG end) T("undef",function() return undefinedthing end) T("callundef",function() undefinedfn() end) T("idxundef",function() return undefinedtab.x end)
T("req_err",function() local ok,e=pcall(require,"nope_mod") return ok,type(e) end) T("req_loaded",function() package.loaded.fake={v=3} return require("fake").v,require("string")==string end)
T("req_preload",function() package.preload.pre=function(n) return {name=n} end return require("pre").name end)
T("vecalias",function() local v=Vector3f.new(1,2,3) local t={v,v,k=v} t[1].x=8 HOSTKEEP=v HOSTKEEP.y=9 return v.x,t[2].y,t.k==v,HOSTKEEP.y end)
T("vecself",function() local v=Vector3f.new(1,2,3) v=v+v v.x=v.x+1 local w=v*2 w.z=0 return v.x,v.z,w.x,w.z end) T("veckey",function() local v=Vector3f.new(1,2,3) local t={[v]=1} v.x=2 return t[v] end)
T("veclen",function() return #Vector3f.new(1,2,3) end) T("veccat",function() return Vector3f.new(1,2,3).."" end) T("veclt",function() return Vector3f.new(1,2,3)<Vector3f.new(2,3,4) end) T("vecstr",function() Vector3f.new(1,2,3).x="a" end) T("vecnil",function() Vector3f.new(1,2,3).q=1 end)
T("quat",function() local q=Quaternion.new(1,2,3,4) return q.w,q.x,q.y,q.z end)
local keep={} local fr=0 local sum=0
re.on_frame(function() fr=fr+1 for i=1,150 do local v=Vector3f.new(i,fr,0) local w=(i%3==0) and v+v or v w.z=i keep[(fr*31+i)%400+1]={w,i,v} if i%50==0 then runhooks() end end
 for k,e in pairs(keep) do assert(e[1].z==e[2],"vector changed") sum=(sum+e[1].x)%1e6 end if fr%60==0 then collectgarbage() end if fr==290 then print("frames ok",sum) end end)
