--!strict
-- ignored by Veil
local plainNumber = 1
(print)("after integer", plainNumber)
local plainString = 'value'
(print)("after string", plainString)
local shadow = 40
local function outer(shadow: number, ...)
    local shadow = shadow + 1
    return function(delta: number)
        shadow += delta
        return shadow, nil, false
    end, ...
end
local advance, label, tail = outer(shadow, 'start', 99)
local nextValue, missing, flag = advance(2)
assert(nextValue == 43 and missing == nil and flag == false and tail == 99)
local function fact(n)
    if n == 0 then return 1 else return n * fact(n - 1) end
end
local t = {shadow = shadow, ["long key"] = "value", [4] = 3}
function t:read(shadow)
    return self.shadow + shadow, self['long key']
end
local x, y = t:read(2)
assert(x == 42 and y == "value" and fact(6) == 720)
local count = 0
repeat
    local previous = count
    count += 1
until previous == 3
local traced = {}
for i = 1, 5 do
    if i == 2 then continue end
    if i % 2 == 1 then
        if i == 5 then table.insert(traced, 'five') else table.insert(traced, 'odd') end
    else
        table.insert(traced, "even")
    end
end
local function echo(v) return v end
local blob = "\0\255\x41\u{1F340}"
local text = [==[
line1
line2]==]
assert(#blob == 7 and #text == 11 and echo"call" == 'call')
assert(1 / -0 == -math.huge and 0b1010 == 10 and 0xffff_ffff == 4294967295)
local function once()
    count += 1
    return count == 5, "ignored"
end
if once() then print("once", count) else error("wrong branch") end
local saved: typeof(t) = t
local a = 7 - -2
local b = 8 // 3
print(advance(1), shadow, label, table.concat(traced, ":"), saved.shadow, a, b)
print(string.byte(blob, 1, 3))
print(text, `nested {`inner {x}`}! {y}`)
local co = coroutine.create(function()
    coroutine.yield('pause')
    return 'resume'
end)
print(coroutine.resume(co))
print(coroutine.resume(co))
