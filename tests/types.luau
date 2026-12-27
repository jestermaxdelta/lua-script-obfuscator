--!strict
local Ledger = {}
local sample = { label = "sample", amount = 0 }

type Entry = typeof(sample)
type Bucket<T> = { values: { T } }
type PrivateDraftReceipt = { internalApproval: "pending", drafts: Bucket<Bucket<Entry>> }
export type Receipt<T> = { status: string, item: T }

local function first<T>(bucket: Bucket<T>): T
    return bucket.values[1]
end

local function forward<T...>(...: T...): T...
    return ...
end

function Ledger.read(groups: Bucket<Bucket<Entry>>): (Receipt<Entry>, number)
    local entry = first(first(groups)) :: Entry
    local status = if entry.amount > 0 then "credit" else "debit"
    return { status = status, item = entry }, entry.amount
end

local function group(whole: number): Bucket<Bucket<Entry>>
    local row: Entry = { label = "test", amount = whole }
    return { values = { { values = { row } } } }
end

local receipt, amount = forward(Ledger.read(group(12)))
assert(receipt.item.label == "test" and receipt.status == "credit" and amount == 12)
local other, balance = Ledger.read(group(-3))
assert(other.status == "debit" and balance == -3)
local packed = table.pack(forward(receipt.status, nil, balance, nil))
assert(packed.n == 4 and packed[1] == "credit" and packed[2] == nil and packed[3] == -3)
print(receipt.status, amount, other.status, balance, packed.n)
return Ledger
