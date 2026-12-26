local fr=0 H1=10 H2="n" re.on_frame(function() fr=fr+1 if fr%6==0 then H1=(H1 or 0)+1 end if fr%9==0 then H2=fr%2==0 and {} and "t"..fr or nil end if fr%14==0 then G1=G1+0.25 end if fr%21==0 then GF=function(x) return x-1 end end
 if fr%37==0 then for i=1,300 do _G["NN"..i.."_"..fr]=i end end if fr%41==0 then for k in pairs(_G) do if type(k)=="string" and k:find("^NN") then _G[k]=nil end end end if fr%25==0 then G2=nil end
 if fr==400 then print("normal end",G1,G2,G3 and G3.n,GF(2),H1,H2,NEWG) end end)
