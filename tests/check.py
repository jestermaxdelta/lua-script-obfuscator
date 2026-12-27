"""Exercise the shipped CLI and compare deterministic examples in the pinned VM."""
from pathlib import Path
import random
import subprocess
import sys
import tempfile

if not __debug__:
    raise RuntimeError('Run the test suite without Python optimization flags')

ROOT = Path(__file__).resolve().parents[1]
VEIL, LUAU = (Path(p).resolve() for p in sys.argv[1:])
SEEDS = (0, 42, 18446744073709551615)


def run(*args, ok=True):
    p = subprocess.run(args, capture_output=True, timeout=30)
    if p.returncode != (0 if ok else 1):
        raise RuntimeError((args, p.returncode, p.stdout, p.stderr))
    return p.stdout if ok else p.stderr


def generated():
    rng = random.Random(916)
    lines = ["local sum = 0"]
    for i in range(80):
        value = rng.randrange(2**32)
        key = "".join("\\%03d" % rng.randrange(256) for _ in range(i + 1))
        lines.append(f"""do
            local x = {value}
            local s = '{key}'
            local function choose(a, ...)
                local x = x + a
                if x % 3 == 0 then return x, ... else return -x, ... end
            end
            local n, b = choose({i}, s)
            sum += n
            print(n, #b, string.byte(b, 1, #b))
        end""")
    return "\n".join(lines + ["print(sum)"])


def compare(tmp):
    gen = tmp / "matrix.lua"
    gen.write_text(generated(), encoding="utf-8")
    checks = 0
    for script in (ROOT / "examples/hub.luau", ROOT / "tests/semantics.luau", ROOT / "tests/order.luau", gen):
        expected = [run(LUAU, f"-O{level}", script) for level in range(3)]
        for flags in ([], ["--compact"]):
            seen = set()
            for seed in SEEDS:
                dest = tmp / f"{checks}.luau"
                log = run(VEIL, script, "-o", dest, "--seed", str(seed), *flags)
                data = dest.read_bytes()
                assert b"ignored by Veil" not in data
                if script.name == "hub.luau":
                    assert b"Captions" not in data and b"newToggle" in data
                    assert b"local Hub" not in data and data.startswith(b"--!strict\n")
                if script.name == "semantics.luau" and not flags:
                    assert b"4 branches" in log and b"0 pooled strings" not in log
                if script.name == "order.luau" and not flags:
                    assert b"0 statement groups" not in log and b"repeat if " in data
                assert data not in seen
                seen.add(data)
                for level in range(3):
                    got = run(LUAU, f"-O{level}", dest)
                    assert got == expected[level], (script, seed, flags, level, got[:200])
                    checks += 1
    print(f"{checks} original/output runtime comparisons passed")


def paths(tmp):
    src = tmp / "source"
    child = src / "nested"
    child.mkdir(parents=True)
    (child / "message.lua").write_bytes(b"\xef\xbb\xbfreturn 'module text'\r\n")
    (src / "entry.luau").write_text('print(require("./nested/message"))', encoding="utf-8")
    (src / "ignore.md").write_text("ignore")
    dest = tmp / "result"
    run(VEIL, src, "-o", dest, "--seed", "29")
    assert run(LUAU, dest / "entry.luau").strip() == b"module text"
    assert not (dest / "ignore.md").exists()
    saved = (dest / "nested/message.lua").read_bytes()
    run(VEIL, src, "-o", dest, ok=False)
    assert (dest / "nested/message.lua").read_bytes() == saved
    run(VEIL, src, "-o", src / "inside", ok=False)
    run(VEIL, src / "entry.luau", "-o", src / "entry.luau", ok=False)
    run(VEIL, src, "-o", tmp / "repeat", "--seed", "29")
    assert saved == (tmp / "repeat/nested/message.lua").read_bytes()
    run(VEIL, src, "--seed", "18446744073709551616", ok=False)
    for bad in (b"local =", b"print(1)\0print(2)", b"break"):
        (src / "z.luau").write_bytes(bad)
        run(VEIL, src, "-o", tmp / "bad", ok=False)
        assert not (tmp / "bad").exists() and not list(tmp.glob(".veil-*"))
    typed = tmp / "typed.luau"
    typed.write_text("local library = {}\ntype X = library.T\nlocal x: typeof(library) = library\nreturn x")
    run(VEIL, typed, "--seed", "42")
    assert b"library" not in (tmp / "build/typed.luau").read_bytes()
    print("Folder, module, type reference, seed, error and overwrite checks passed")


def corpus(tmp):
    directory = ROOT / "out/_deps/luau-src/tests/conformance"
    scripts = sorted(directory.glob("*.luau"))
    assert len(scripts) == 58
    skipped = {"classes.luau": 19, "jit_inliner.luau": 143}
    for script in scripts:
        for mode in ([], ["--compact"]):
            target = tmp / (str(len(mode)) + script.name)
            if script.name in skipped:
                error = run(VEIL, script, "-o", target, *mode, ok=False)
                assert f"{skipped[script.name]}:1 Incomplete statement".encode() in error
                assert not target.exists()
            else:
                run(VEIL, script, "-o", target, "--seed", "7", *mode)
    print("56 upstream fixtures compiled in both modes, 2 experimental class fixtures rejected")


with tempfile.TemporaryDirectory() as directory:
    compare(Path(directory))
    paths(Path(directory))
    corpus(Path(directory))
