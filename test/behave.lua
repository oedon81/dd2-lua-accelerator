-- Every case runs 5 times, so the plugin goes from checking to its fast path. The output must be the same with and without it.
local o, p = sdk.get_managed_singleton("test.One"), sdk.get_managed_singleton("test.Two")
local td = sdk.find_type_definition("test.Object")
local function show(v)
    local t = type(v)
    if t == "number" then return math.type(v) .. ":" .. string.format("%.17g", v) end
    if t == "string" then return ("%q"):format(#v > 60 and #v .. " chars" or v) end
    if t == "userdata" then
        if v == o then return "<one>" elseif v == p then return "<two>" end
        local ok, x = pcall(function() return v.x end)
        if ok and type(x) == "number" then
            local s = "vec(" .. x .. "," .. v.y
            for _, k in ipairs({"z", "w"}) do local ok2, c = pcall(function() return v[k] end); if ok2 and c then s = s .. "," .. c end end
            return s .. ")"
        end
        return "<userdata>"
    end
    return t == "table" and "<table " .. #v .. ">" or t == "function" and "<function>" or tostring(v)
end
local n = 0
local function case(name, f, times)
    n = n + 1
    for i = 1, times or 5 do
        local r = table.pack(pcall(f, i))
        for k = 1, r.n do r[k] = show(r[k]) end
        print(("%02d %s #%d: %s"):format(n, name, i, table.concat(r, " ; ")))
    end
end
for _, g in ipairs({"Bool", "Neg8", "Byte", "Neg16", "U16", "Neg32", "U32", "I64", "U64", "Enum", "Single", "Double", "Text", "Empty", "NullText", "LongText", "Vec", "Quat", "Self", "Null", "Struct", "Joints", "Transform"}) do
    case("call get_" .. g, function() return o:call("get_" .. g) end)
end
case("matrix result", function() return o:call("get_Matrix")[2] end)
case("obj:method()", function() return o:get_Neg32(), o:get_Text(), o:get_Self() end)
case("method object call", function() local m = td:get_method("get_U32"); return m:call(o), m(o) end)
case("static method without object", function() local m = td:get_method("make"); return m:call(nil), m(nil) end)
case("static method with object", function() return td:get_method("make"):call(o) end)
case("missing method", function() return o:call("nope"), o.nope end)
case("nil name", function() return o:call(nil) end)
case("number as name", function() return o:call(5) end)
case("no arguments at all", function() return o.call() end)
case("call on wrong self", function() return o.call({}, "get_Bool") end)
case("too many arguments", function() return o:call("get_Bool", 1, 2) end)
case("too few arguments", function() return o:call("get_Item") end)
case("getter with argument", function(i) return o:call("get_Item", i) end)
case("long name with arguments", function(i) return o:call("find(System.Int32, System.Boolean, System.Int32, System.Int32)", i, true, 3, 4) end)
case("long name built at run time", function(i) return o:call("find(System.Int32, " .. "System.Boolean, System.Int32, System.Int32)", i, false, 3, 4) end)
case("seven arguments", function() return o:call("seven", 1, 2, 3, 4, 5, 6, 7) end)
case("string argument", function() return o:call("len", "hello") end)
case("exception in getter", function() return o:call("get_Throws") end)
case("exception in void method", function() return o:call("doThrow") end)
case("exception through method object", function() return td:get_method("get_Throws"):call(o) end)
case("error value passes through", function() error({1, 2}) end)
sdk.test_reset()
case("action runs exactly once", function() local r = o:call("count"); return r, sdk.test_state() end)
case("void action runs exactly once", function() local r = o:call("countVoid"); return r ~= nil, type(r), sdk.test_state() end)
case("set vector", function(i) o:call("setVec", Vector3f.new(i, 2.5, -3)); return sdk.test_state() end)
case("set quaternion", function(i) o:call("setQuat", Quaternion.new(1, i, 3, 4)); return sdk.test_state() end)
case("set object", function(i) o:call("setObj", i % 2 == 0 and p or o); return sdk.test_state() end)
case("set object to nil", function() o:call("setObj", nil); return sdk.test_state() end)
case("set integer", function(i) o:call("setInt", -i); return sdk.test_state() end)
case("set integer from float", function() o:call("setInt", 4 / 2); return sdk.test_state() end)
case("set number", function() o:call("setNum", 1.75); return sdk.test_state() end)
case("set number from integer", function() o:call("setNum", 5); return sdk.test_state() end)
case("set boolean", function(i) o:call("setBool", i % 2 == 1); return sdk.test_state() end)
for _, f in ipairs({"_Int", "_Single", "_Text", "_Self", "_Null", "_Vec", "_Bool", "_Missing"}) do
    case("field " .. f, function() return o:get_field(f), o[f] end)
end
case("field through definition", function() local f = td:get_field("_Single"); return f:get_data(o), f:get_data(p), f:get_data(nil) end)
case("field named like a wrapper function", function() return type(o.call), type(o.get_address), o:get_field("call"), o:get_field("get_address"), type(o.release) end)
case("wrapper function wins over method", function() return type(o.release), o:call("release") end)
case("identity", function() return o == sdk.get_managed_singleton("test.One"), o:call("get_Self") == o, rawequal(o:get_field("_Self"), o) end)
case("address", function() return o:get_address() == p:get_address(), math.type(o:get_address()), sdk.to_managed_object(o:get_address()) end)
case("type definition", function() return o:get_type_definition() == td, o:get_type_definition():get_full_name(), td:get_name() end)
case("definition lookups", function() return td:get_method("get_Bool") == td:get_method("get_Bool"), td:get_method("nope"), td:get_field("nope"), td:get_method("_Int"), td:get_field("_Int"):get_name(), td:get_method("get_Bool"):get_name() end)
case("definition details", function() local m = td:get_method("setVec"); return m:get_num_params(), m:get_return_type():get_full_name(), m:get_param_types()[1]:get_full_name(), td:get_field("_Int"):get_type():get_full_name() end)
case("unknown type", function() return sdk.find_type_definition("no.Such"), sdk.find_type_definition("test.Object") == td end)
case("vectors", function() local v = Vector3f.new(1, 2.5, 3); return v, v.x + v.y + v.z, v.w, v.nope, v:length(), Vector2f.new(1, 2), Vector4f.new(1, 2, 3, 4) end)
case("vector with wrong arguments", function() return Vector3f.new(1, 2) end)
case("vector from text", function() return Vector3f.new("1", 2, 3) end)
case("quaternion parts", function() local q = Quaternion.new(1, 2, 3, 4); return q.w, q.x, q.y, q.z end)
case("array", function() local a = o:call("get_Joints"); return a:get_size(), a:get_element(1):call("get_Name"), a[2]:call("get_Name"), a:get_element(500) end)
case("transform wrapper", function() local t = o:call("get_Transform"); return t:get_position(), t:call("get_GameObject"):call("get_Name"), t:get_type_definition():get_full_name() end)
case("tostring", function() return tostring(0), tostring(-1), tostring(math.mininteger), tostring(math.maxinteger), tostring(1.0), tostring(1e100), tostring(nil), tostring(true), tostring("a") end)
case("tostring without argument", function() return tostring() end)
case("tostring uses metamethod", function() return tostring(setmetatable({}, {__tostring = function() return "meta" end})) end)
case("inside a coroutine", function() local f = coroutine.wrap(function() for i = 1, 3 do coroutine.yield(o:call("get_Neg32") + i) end end); return f(), f(), f() end)
case("wrapper used as table key", function() local t = {[o] = 1, [p] = 2}; return t[o:call("get_Self")], t[p] end)
case("objects survive collection", function() local keep = {}; for i = 1, 50 do keep[i] = o:call("get_Joints"):get_element(i) end; collectgarbage(); collectgarbage(); local s = 0; for i = 1, 50 do s = s + #keep[i]:call("get_Name") end; return s end)
case("recursion error is caught", function() local function f() return 1 + f() end; local ok, e = pcall(f); return ok, e:find("overflow") ~= nil end)
-- objects the game has freed: every access is an error the mod can catch, never a crash
local dead = sdk.test_freed()
for name, f in pairs({call = function() return dead:call("get_Bool") end, get_field = function() return dead:get_field("_Int") end, index = function() return dead._Int end,
    method = function() return dead:get_Bool() end, type = function() return dead:get_type_definition() end, data = function() return td:get_field("_Int"):get_data(dead) end}) do
    n = n + 1
    local bad = 0
    for i = 1, 300 do if pcall(f) then bad = bad + 1 end end
    print(("90 freed object, %-9s: %d of 300 went unnoticed"):format(name, bad))
end
case("still fine afterwards", function() return o:call("get_Bool"), o:get_field("_Int"), o._Text end)
-- found by random testing after 0.1.2
case("wrapper function of a freed object", function() return type(dead.release), pcall(function() return dead._Int end), pcall(function() return dead.nope end) end)
case("vector key right after z", function() return Vector4f.new(1, 2, 3, 4)["{"], Vector3f.new(1, 2, 3)["{"], Vector2f.new(1, 2)["z"], Quaternion.new(1, 2, 3, 4)["{"] end)
case("vector from huge integers", function() return Vector3f.new(9007199791611905, 0, 0), Vector3f.new(math.mininteger, math.maxinteger, 16777217) end)
-- fills most of the Lua stack with wide calls first, then `f` runs into the limit from a different position for each k
local filler = {}; for i = 1, 240 do filler[i] = i end
local function wide(depth, f, ...) if depth == 0 then return f() end; return (wide(depth - 1, f, ...)) end
local function deep(k, f) local function start(...) return (wide(1900, f, table.unpack(filler))) end; local t = {}; for i = 1, k do t[i] = i end; local ok, e = pcall(start, table.unpack(t)); return ok, tostring(e):find("overflow") ~= nil end
for k = 0, 12, 3 do
    case("runaway recursion through a call, start " .. k, function() local function r() o:call("get_Struct"); return r() + 1 end; return deep(k, r) end, 1)
    case("runaway recursion through tostring, start " .. k, function() local function r() local _ = tostring(o); return r() + 1 end; return deep(k, r) end, 1)
end
case("runaway recursion inside C calls", function() local t = setmetatable({}, {__tostring = function(x) return tostring(x) end}); local ok, e = pcall(tostring, t); return ok, tostring(e):find("overflow") ~= nil end, 1)
case("still fine at the end", function() return o:call("get_Bool"), o:get_field("_Int"), o._Text end)
