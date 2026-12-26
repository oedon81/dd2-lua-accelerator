-- shared globals under rehashing, deletion, type changes and collection, read and written from both sides
G1=1 G2="a" G3={n=1} function GF(x) return x+G1 end
local fr,log=0,{}
local function rd() return G1,G2,G3 and G3.n,GF and GF(1),H1,H2,TMP5,NEWG end
re.on_frame(function() fr=fr+1 for r=1,30 do rd() end
 local a,b,c,d,e,f,g,h=rd() log[#log+1]=table.concat({fr,tostring(a),tostring(b),tostring(c),tostring(d),tostring(e),tostring(f),tostring(g),tostring(h)}," ")
 if fr%7==0 then G1=fr*1.5 end if fr%11==0 then G2="s"..fr end if fr%13==0 then G3={n=fr} end if fr%17==0 then local k=fr GF=function(x) return x*k end end
 if fr%19==0 then for i=1,40 do _G["TMP"..(i+fr%3)]=i*fr end end if fr%23==0 then for i=1,45 do _G["TMP"..i]=nil end end if fr%5==0 then collectgarbage() end
 if fr%29==0 then G3=nil end if fr%31==0 then NEWG=(NEWG or 0)+1 H1=(H1 or 0)+0.5 end
 if fr==400 then print("fast log",#log) for i=1,400,9 do print(log[i]) end end end)
