local o = sdk.get_managed_singleton("test.One")
local function check(name, ok, info) print((ok and "ok    " or "FAIL  ") .. name .. (info and "  (" .. tostring(info) .. ")" or "")) end
-- values that change on every read must still be passed on correctly
local last, good = 0, true
for i = 1, 200 do local v = o:call("get_Changing"); if v <= last then good = false end; last = v end
check("changing getter always gives a newer value", good, last)
last = 0
for i = 1, 200 do local v = o:get_field("_Changing"); if v <= last then good = false end; last = v end
check("changing field always gives a newer value", good, last)
sdk.test_reset()
for i = 1, 1000 do o:call("count"); o:call("countVoid") end
local st = sdk.test_state()
check("1000 actions ran exactly 1000 times", st:find("void=1000 count=1000", 1, true) ~= nil, st:sub(1, 24))
sdk.test_reset()
for i = 1, 100 do if o:call("get_Fresh") == nil then good = false end end
local made = tonumber(sdk.test_state():match("count=(%d+)"))
check("a getter that makes objects is called at most once too often", good and made <= 101, made)
-- more names than any cache can hold, short and long
local miss = 0
for i = 1, 20000 do if o:call("no_such_" .. i) ~= nil then miss = miss + 1 end end
for i = 1, 3000 do if o:call(("no_such_long_name_that_is_not_interned_by_lua_%d"):format(i)) ~= nil then miss = miss + 1 end end
for i = 1, 9000 do if o["f" .. i] ~= nil or o:get_type_definition():get_method("m" .. i) ~= nil then miss = miss + 1 end end
check("full caches still give the right answer", miss == 0 and o:call("get_Neg32") == -7 and o:get_field("_Int") == -42 and o:call("get_U16") == 65000)
for i = 1, 5 do o:call("get_Double") end
check("methods first used after the cache is full", o:call("get_Double") == 0.1 and o:get_Double() == 0.1)
-- exceptions do not leave anything behind
local bad = 0
for i = 1, 5000 do local ok, e = pcall(o.call, o, "get_Throws"); if ok or e ~= "lua: error: Invoke threw an exception" then bad = bad + 1 end end
check("5000 exceptions", bad == 0)
-- lots of garbage and wrappers
local arr = o:call("get_Joints")
for r = 1, 200 do for i = 0, 119 do local j = arr:get_element(i); if j:call("get_Name") == nil then bad = bad + 1 end; local v = j:call("get_Position"); if v.x ~= v.x then bad = bad + 1 end end; if r % 20 == 0 then collectgarbage() end end
check("24000 short-lived objects", bad == 0)
local held = {}
for i = 0, 119 do held[i] = arr:get_element(i) end
for r = 1, 10 do collectgarbage("step") collectgarbage() end
for i = 0, 119 do if held[i] ~= arr:get_element(i) then bad = bad + 1 end end
check("held objects stay the same object", bad == 0)
-- deep nesting of protected calls and coroutines
local function nest(n) if n == 0 then return o:call("get_Neg32") end; local ok, v = pcall(nest, n - 1); return v end
check("150 nested protected calls", nest(150) == -7, nest(150))
local cos = {}
for i = 1, 500 do cos[i] = coroutine.wrap(function() local v = o:call("get_Vec"); coroutine.yield(v.x); return o:get_field("_Text") end) end
for i = 1, 500 do if cos[i]() ~= 1.5 then bad = bad + 1 end end
for i = 1, 500 do if cos[i]() ~= "field" then bad = bad + 1 end end
check("500 interleaved coroutines", bad == 0)
-- a mod's own replacement of a function survives switching the plugin off and on (the panel's Enabled box and Compare)
local switch, seen = nil, {}
local function dig(f, d)
    if seen[f] or d > 6 then return end
    seen[f] = true
    for i = 1, 200 do
        local name, v = debug.getupvalue(f, i)
        if not name then return end
        if name == "B" and type(v) == "table" and v.set then switch = v.set; return end
        if type(v) == "function" then dig(v, d + 1)
        elseif type(v) == "table" and d < 3 then
            for _, x in pairs(v) do
                if type(x) == "function" then dig(x, d + 1)
                elseif type(x) == "table" then for _, y in pairs(x) do if type(y) == "function" then dig(y, d + 1) end end end
            end
        end
    end
end
dig(fire, 0) dig(re.on_frame, 0)
local mine, find, new = 0, sdk.find_type_definition, Vector3f.new
sdk.find_type_definition = function(...) mine = mine + 1; return find(...) end
Vector3f.new = function(...) mine = mine + 1; return new(...) end
local function use() sdk.find_type_definition("test.Object"); return Vector3f.new(1, 2, 3).x == 1 and o:call("get_Neg32") == -7 end
local fine = use()
for i = 1, 3 do switch(false); fine = use() and fine; switch(true); fine = use() and fine end
check("a mod's own wrappers survive switching", fine and mine == 14, mine)
sdk.find_type_definition, Vector3f.new = find, new
switch(false); fine = use(); switch(true); fine = use() and fine
check("switching still works after they are gone", fine and mine == 14, mine)
-- when Lua collects garbage by itself, a long loop must not pile it up
local peak, start = 0, collectgarbage("count")
if collectgarbage("isrunning") then
    for i = 1, 600000 do local _ = Vector3f.new(i, 0, 0), tostring(i); if i % 5000 == 0 then peak = math.max(peak, collectgarbage("count") - start) end end
end
check("long loops do not pile up memory", peak < 8192, math.floor(peak) .. " KB")
print("END")
