--!optimize 2
local log = {}
local function mark(label, ...)
    table.insert(log, label)
    return ...
end

local a, b = 0, 0
local object = setmetatable({}, {
    __newindex = function(_, key, value)
        mark(key)
        mark(tostring(value))
        mark("set")
    end,
})
for i = 1, 4 do
    if i % 2 == 0 then
        a, b = mark("pair", i, a)
        object.delta = a - b
        a += 1
        mark("last")
    else
        mark("odd")
        a = i
        b = mark("saved", a)
    end
end
local co = coroutine.create(function(...)
    mark("before")
    coroutine.yield(mark("yield", ...))
    mark("after")
    mark("end")
    return a, b
end)
print(coroutine.resume(co, "A", nil, "C"))
print(coroutine.resume(co))
print(table.concat(log, ","))
assert(table.concat(log, ",") == "odd,saved,pair,delta,1,set,last,odd,saved,pair,delta,1,set,last,before,yield,after,end")
