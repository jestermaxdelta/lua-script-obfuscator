"""Differential tests using only generated offline Luau scripts."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
VEIL = ROOT / "out/Release/obfuscator.exe"
LUAU = ROOT / "out/_deps/luau-build/Release/luau.exe"


def checked(*args):
    proc = subprocess.run(args, capture_output=True, timeout=15)
    if proc.returncode:
        raise RuntimeError(f"{args[0]} exited {proc.returncode}: {proc.stderr[:512]!r}")
    return proc.stdout


def statements(rng, i):
    data = bytes(rng.randrange(256) for _ in range(rng.choice((0, 1, 2, 3, 4, 7, 31, 149))))
    literal = "".join(f"\\x{v:02x}" for v in data)
    number = rng.choice(["-0", "1e-309", "1e200", "2147483648", "0x7fffffff", str(rng.random())])
    actions = ["t.result += k", "t.result -= k", "t.result *= -1", "t.result += #t.tag",
               "t.result = (t.result + 21) % 997", "t.result += if k % 2 == 0 then 3 else 7"]
    chain = "\n".join(rng.choice(actions) for _ in range(rng.randint(2, 20)))
    return f'''do
    type DraftSchema{i} = {{ result: number, tag: string }}
    local t: DraftSchema{i} = {{ result = {rng.randrange(-500, 500)}, tag = "{literal}" }}
    local function pass<T...>(...: T...): T... return ... end
    local function record(n, ...)
        local n = n + 1
        local a, hole, b, tail = pass(...)
        return n, a, hole, b, tail
    end
    local captures = {{}}
    for k = 1, {rng.randrange(4, 11)} do
        if k == {rng.randrange(2, 4)} then continue end
        local v = k + t.result
        captures[k] = function(x) return v + x, "saved{i}", #t.tag end
        if k % 4 == 0 then
            t.result += k
        elseif k % 3 == 0 then
            t.result -= k
        else
            {chain}
        end
        if k > 7 then break end
    end
    local a,b,c,d,e = record(t.result, {i}, nil, false, nil)
    assert(c == nil and d == false and e == nil)
    local x = record(a, 3, nil, 5) :: number
    print(a,b,x,select("#",record(0)),captures[1](7))
    print(string.byte(string.pack("<d", {number}),1,8))
    print(string.byte(t.tag,1,#t.tag))
end'''


def wide(rng):
    count = rng.choice([47, 48, 49, 120, 127, 128, 150, 199, 239])
    segments = ''.join(f'P%{{effect({i})}}' for i in range(1, count + 1))
    args = ",".join("nil" if i % 3 == 0 else f"effect({i})" for i in range(count - 1))
    return '''do
    local hits = 0
    local function effect(k)
        hits = (hits * 31 + k) % 1000003
        return k, 'extra'
    end
    local function report(...)
        local data = table.pack(...)
        print(data.n, data[2], data[data.n], hits)
    end
    local s = ''' + chr(96) + segments + chr(96) + '''
    print(s,hits)
    report(''' + args + ''',nil)
end'''


def run_case(index):
    rng = random.Random(index)
    seed = rng.getrandbits(64)
    program = "\n".join(["--!strict", "--!InternalNote583", wide(rng),
                         *(statements(rng, i) for i in range(12))])
    with tempfile.TemporaryDirectory(prefix="veil-stress-") as tmp:
        original = Path(tmp) / "input.luau"
        result = Path(tmp) / "output.luau"
        original.write_bytes(program.encode())
        expected = [checked(LUAU, "-O" + str(level), original) for level in range(3)]
        checked(VEIL, original, "--seed", str(seed), "-o", result)
        source = result.read_bytes()
        if b"InternalNote583" in source or b"DraftSchema" in source:
            raise ValueError("Build-only labels retained")
        for level in range(3):
            actual = checked(LUAU, "-O" + str(level), result)
            if actual != expected[level]:
                raise ValueError(f"Output mismatch at -O{level}")


def test(index):
    try:
        run_case(index)
    except Exception as error:
        return f"index={index}: {error}"
    return None


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--rounds", type=int, default=32)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    with ThreadPoolExecutor(max_workers=2) as workers:
        failures = [r for r in workers.map(test, range(args.start, args.start + args.rounds)) if r]
    print(f"Generated Max builds: {args.rounds}, failures: {len(failures)}, start: {args.start}")
    for failure in failures[:6]:
        print(failure)
    if failures:
        raise SystemExit(1)
    print(f"{args.rounds * 3} output comparisons passed at -O0, -O1 and -O2")
