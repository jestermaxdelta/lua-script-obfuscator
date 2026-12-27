"""Exercise the shipped CLI and compare deterministic examples in the pinned VM."""
from pathlib import Path
import random
import re
import struct
import subprocess
import sys
import tempfile

if not __debug__:
    raise RuntimeError('Run the test suite without Python optimization flags')

ROOT = Path(__file__).resolve().parents[1]
VEIL, LUAU = (Path(p).resolve() for p in sys.argv[1:])
COMPILER = LUAU.with_name("luau-compile.exe")
SEEDS = (0, 42, 18446744073709551615)
MODES = ([], ["--strong"], ["--compact"])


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
    for script in (ROOT / "examples/hub.luau", *sorted((ROOT / "tests").glob("*.luau")), gen):
        expected = [run(LUAU, f"-O{level}", script) for level in range(3)]
        for flags in MODES:
            seen = set()
            for seed in SEEDS:
                dest = tmp / f"{checks}.luau"
                log = run(VEIL, script, "-o", dest, "--seed", str(seed), *flags)
                data = dest.read_bytes()
                assert b"ignored by Veil" not in data
                if script.name == "hub.luau":
                    assert b"Captions" not in data and (b"newToggle" in data) == bool(flags)
                    assert b"local Hub" not in data and data.startswith(b"--!strict\n")
                if script.name == "semantics.luau" and not flags:
                    assert b"4 branches" in log and b" 0 pooled strings" not in log
                if script.name == "order.luau" and not flags:
                    assert b" 0 statement groups" not in log and b"repeat if " in data
                    assert re.search(rb"\[\w+[-+]\d+\]", data) and b" states" in log
                assert data not in seen
                seen.add(data)
                for level in range(3):
                    got = run(LUAU, f"-O{level}", dest)
                    assert got == expected[level], (script, seed, flags, level, got[:200])
                    checks += 1
    print(f"{checks} original/output runtime comparisons passed")


def v1_strings(source):
    """Regression probe for the exact v1 layout. No execution or general decoding."""
    layout = re.search(rb'local (\w+)=\{\} do local (\w+)=\{([^}]+)\};', source)
    if not layout:
        return set()
    pool, parts, body = layout.groups()
    chunks = [bytes.fromhex(a.replace(b"\\x", b"").decode()) for a in re.findall(rb'"([^"]*)"', body)]
    values = set()
    for expr in re.findall(pool + rb'\[\d+\]=([^;]+);', source):
        indices = re.findall(parts + rb'\[(\d+)\]', expr)
        values.add(b''.join(chunks[int(i)-1] for i in indices))
    return values


def protection(tmp):
    hub = ROOT / "examples/hub.luau"
    expected = set(re.findall(rb'"([^"]+)"', hub.read_bytes()))
    assert len(expected) == 9
    for seed in SEEDS:
        old = tmp / f"v1-{seed}.luau"
        new = tmp / f"v2-{seed}.luau"
        run(VEIL, hub, "-o", old, "--strong", "--seed", str(seed))
        run(VEIL, hub, "-o", new, "--max", "--seed", str(seed))
        assert v1_strings(old.read_bytes()) == expected
        assert not v1_strings(new.read_bytes())
        repeat = tmp / f"repeat-{seed}.luau"
        run(VEIL, hub, "-o", repeat, "--seed", str(seed))
        assert repeat.read_bytes() == new.read_bytes()
    print("v1 fragment probe recovered 9/9 old and 0/9 Max hub values across three seeds")

    # A separate check for accidental exposure in compiler constants, including
    # literal parts of interpolations, script-owned fields and 64-bit numbers.
    sample = tmp / "probe.luau"
    text = b'local item={PrivateExampleField891="CanaryText4312"}\n'
    text += b'local v = item.PrivateExampleField891\nprint(v, `InterpolationSegment323{v}`, 123456.78912345)\n'
    sample.write_bytes(text)
    needles = [b"CanaryText4312", b"InterpolationSegment323", b"PrivateExampleField891",
               struct.pack("<d", 123456.78912345)]
    clear = run(COMPILER, "--binary", "-O1", "-g0", sample)
    assert all(n in clear for n in needles)
    for seed in SEEDS:
        copy = tmp / f"probe-{seed}.luau"
        run(VEIL, sample, "-o", copy, "--seed", str(seed))
        assert run(LUAU, sample) == run(LUAU, copy)
        for level in range(3):
            binary = run(COMPILER, "--binary", f"-O{level}", "-g0", copy)
            assert binary and not any(n in binary for n in needles)
    print("Four known values absent from Max compiled constants across three seeds and levels")

    big = tmp / "big.luau"
    big.write_bytes(b'local s="' + b'0123456789ABCDEF' * 65536 + b'"\n'
                    b'print(#s, s == string.rep("0123456789ABCDEF", 65536))')
    built = tmp / "large-copy.luau"
    run(VEIL, big, "-o", built, "--seed", "42")
    assert run(LUAU, built).strip() == b"1048576\ttrue"
    print("1 MiB string reconstructed byte-for-byte")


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
    run(VEIL, src, "--strong", "--max", ok=False)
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
        for i, mode in enumerate(MODES):
            target = tmp / (str(i) + script.name)
            if script.name in skipped:
                error = run(VEIL, script, "-o", target, *mode, ok=False)
                assert f"{skipped[script.name]}:1 Incomplete statement".encode() in error
                assert not target.exists()
            else:
                run(VEIL, script, "-o", target, "--seed", "7", *mode)
    print("56 upstream fixtures compiled in all three modes, 2 experimental class fixtures rejected")
    standalone = ("assert attrib bitwise calls clear constructs datetime explicit_type_instantiations "
                  "ifelseexpr iflocal literals locals math move strconv stringinterp strings tpack utf8 whilelocal")
    for name in standalone.split():
        script = name + ".luau"
        assert run(LUAU, directory / script) == run(LUAU, tmp / ("0" + script)), script
    print(f"{len(standalone.split())} upstream standalone runtime comparisons passed in Max")


with tempfile.TemporaryDirectory() as directory:
    compare(Path(directory))
    protection(Path(directory))
    paths(Path(directory))
    corpus(Path(directory))
