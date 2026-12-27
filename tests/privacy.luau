--!strict
-- The same key is used with dot, quoted and escaped syntax.
local record = { amount = 4, ["total"] = 2, ["x\0y"] = 9, [""] = 5 }
record["\97mount"] += record.total
function record.read(delta: number)
    return record.amount + record["total"] + record["x\0y"] + record[""] + delta
end
local function delayed()
    local read = record.read
    local record = { amount = 99 }
    return read(record.amount)
end
assert(delayed() == 121)

local public = { name = "first" }
local alias = public
alias["name"] = "second"
assert(public.name == "second")
local dynamic = { fee = 20 }
local key = "fee"
assert(dynamic[key] == 20)
local scanned = { one = 4 }
for k, v in scanned do assert(k == "one" and v == 4) end
local rebound = { data = 1 }
rebound = { data = 3 }
assert(rebound.data == 3)
local watched = {}
setmetatable(watched, { __index = function(_, k) return k end })
assert(watched.audit == "audit")
local api = { count = 10 }
function api:callback()
    local function captured()
        return self.count
    end
    local self = { count = 9 }
    return captured, self.count
end
local report, shadow = api:callback()
assert(report() == 10 and shadow == 9)
local function give()
    local exposed = { answer = 33 }
    return exposed
end
assert(give().answer == 33)

local unused = "not needed"
local bytes = "AB\0C"
local changed = "short"
local before = #changed
changed = "longer"
assert(before == 5 and #changed == 6)
assert(#bytes == 4 and bytes ~= "AB\0X" and "AB\0C" == bytes)
assert(#"\255\0" == 2 and "foo" ~= "Foo" and "" == "")
local function multiple() return "x", "excess" end
local function format(...)
    return `%{multiple()} %% {`inner{1}`} {...}`
end
assert(format(nil, "tail") == "%x %% inner1 nil")
print(delayed(), report(), shadow, #bytes, format("ok", "tail"))
