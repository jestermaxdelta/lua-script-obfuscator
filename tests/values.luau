--!strict
local huge = 1.7976931348623157e308
local tiny = 4.9406564584124654e-324
local values = {0, -0, 2147483647, 2147483648, 4294967295, 9007199254740991, 9007199254740992, -122.00000001, tiny, huge, 1e309}
local function hex(value)
    return (string.gsub(value, ".", function(c) return string.format("%02x", string.byte(c)) end))
end
for _, n in values do
    print(hex(string.pack("<d", n)))
end
local bytes = "\x00\x01\x7f\x80\x81\xfe\xff"
assert(hex(bytes) == "00017f8081feff" and #"" == 0)
local pick = function(text) return text end
assert(pick'quoted' == pick[[quoted]] and pick"" == "")
local function count(...) return select("#", ...) end
assert(count(123.45) == 1)
local number = 7
local mixed = `Before% \{()} {number} after!`
assert(mixed == "Before% {()} 7 after!")
local function functions()
    local function odd(n)
        if n == 0 then return false
        elseif n == 1 then return true
        elseif n < 0 then return odd(-n)
        else return odd(n-2) end
    end
    return odd
end
local check = functions()
for i = -7, 7 do assert(check(i) == (i%2 == 1)) end
local hub = {config = {}}
function hub.config:sum(...)
    local total = 0
    for _, part in {...} do total += part end
    self.total = total
    return self.total
end
assert(hub.config:sum(1, 2, 3) == 6)
print("values ok", mixed, hub.config.total)
