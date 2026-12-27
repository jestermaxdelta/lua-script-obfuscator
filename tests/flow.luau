local cells = {}
local n = 0
local value = 10
repeat
    n += 1
    local step = n
    local value = value + step
    if step == 2 then continue end
    if step == 5 then break end
    cells[step] = function(delta)
        value += delta
        return step, value
    end
until step == 6

local function check(index, delta, expected)
    local step, current = cells[index](delta)
    assert(step == index and current == expected)
end
assert(n == 5 and value == 10 and not cells[2] and not cells[5])
check(1, 2, 13)
check(3, -4, 9)
check(4, 0, 14)
check(1, 5, 18)
print("cells", cells[1](0))

local function forward(depth, ...)
    if depth == 0 then return select("#", ...), ... end
    return forward(depth - 1, ...)
end
local count, first, hole, third, last = forward(3, "one", nil, false, nil)
assert(count == 4 and first == "one" and hole == nil and third == false and last == nil)
print(count, first, hole, third, last)

local events = {}
local function note(tag, result)
    table.insert(events, tag)
    return result
end
local chosen = if note("gate", true) or note("unused", false)
    then (if note("inner", false) and note("unused", true) then 0 else note("chosen", 7))
    else note("unused", 1)
assert(chosen == 7)

local backing = 3
local proxy = setmetatable({}, {
    __index = function(_, key)
        note("get-" .. key)
        if key == "total" then return backing end
        assert(key == "add")
        return function(self, amount)
            self.total = self.total + amount
            return self.total
        end
    end,
    __newindex = function(_, key, amount)
        assert(key == "total")
        note("set-" .. key)
        backing = amount
    end,
})
local total = note("receiver", proxy):add(chosen)
assert(total == 10 and backing == 10)

local label = setmetatable({}, {
    __tostring = function()
        return note("convert", "ready")
    end,
})
local text = `\{status} {note("label", label)} {note("number", total)}%`
assert(text == "{status} ready 10%")
local trace = table.concat(events, ",")
assert(trace == "gate,inner,chosen,receiver,get-add,get-total,set-total,get-total,label,number,convert")
print(text, trace)

-- A callback first invoked after the enclosing block exits must not depend
-- on the enclosing dispatcher still being at the declaration.
local function deferred()
    local item = {answer = 42}
    local lookup = function() return item.answer, "late" end
    item.answer += 1
    return lookup
end
local read = deferred()
local answer, tag = read()
assert(answer == 43 and tag == "late")
print(answer, tag)
