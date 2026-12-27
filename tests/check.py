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
    # Keep the exact original test even when the packaged demo changes.
    hub = ROOT / "tests/hub_v210.luau"
    expected = set(re.findall(rb'"([^"]+)"', hub.read_bytes()))
    assert len(expected) == 9
    sample = ROOT / "examples/hub.luau"
    labels = {b"On", b"Off", b"Captions", b"Menu sounds"}
    captions = {b"Captions [On]", b"Menu sounds [Off]", b"Captions [Off]"}
    test_only = {b", ", b"Captions=true, Menu sounds=false, Captions=false"}
    assert expected == labels | captions | test_only
    assert set(re.findall(rb'"([^"]+)"', sample.read_bytes())) == labels
    for level in range(3):
        opt = f"-O{level}"
        output = run(LUAU, opt, sample)
        assert output == run(LUAU, opt, hub)
        assert all(caption in output for caption in captions)
        compiled = run(COMPILER, "--binary", opt, "-g0", sample)
        assert all(s not in compiled for s in captions | test_only)
    print("Packaged demo retains four label literals and prints the same three captions")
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
    print("v1 fragment probe recovered 9/9 old and 0/9 Max values from the original nine-string fixture across three seeds")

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


def max_regressions(tmp):
    sample = tmp / "release.luau"
    sample.write_bytes(b'--!strict\n--!PrototypeName429\n--!optimize 2 InternalRelease901\n'
                       b'type ConfidentialFeature387 = { DraftApproval631: "InternalLabel422" }\n'
                       b'local state: ConfidentialFeature387? = nil\nprint(state)\n')
    labels = [b"PrototypeName429", b"InternalRelease901", b"ConfidentialFeature387",
              b"DraftApproval631", b"InternalLabel422"]
    for seed in SEEDS:
        result = tmp / f"release-{seed}.luau"
        run(VEIL, sample, "--seed", str(seed), "-o", result)
        data = result.read_bytes()
        assert data.startswith(b"--!strict\n--!optimize 2\n")
        assert all(label not in data for label in labels)
        assert run(LUAU, sample) == run(LUAU, result)
    typed = tmp / "keep.luau"
    run(VEIL, sample, "--keep-types", "-o", typed)
    assert all(name in typed.read_bytes() for name in labels[2:4])
    assert all(name not in typed.read_bytes() for name in labels[:2])
    for mode in ("--strong", "--compact"):
        run(VEIL, sample, mode, "--keep-types", "-o", tmp / "invalid.luau", ok=False)
        assert not (tmp / "invalid.luau").exists()
    for i, header in enumerate((b"--!native\n", b"@native ")):
        sample.write_bytes(header + b'local function f(x:number):number return x+2 end; print(f(1))')
        result = tmp / f"native-{i}.luau"
        log = run(VEIL, sample, "-o", result, "--seed", "42")
        assert b"native types retained" in log and b":number" in result.read_bytes()
        assert run(LUAU, sample) == run(LUAU, result)
    sample.write_bytes(b'export type PrivateInterface = { value: number }')
    result = tmp / "interface.luau"
    run(VEIL, sample, "-o", result)
    assert b"PrivateInterface" not in result.read_bytes()
    entry = tmp / "interfaces.luau"
    entry.write_bytes(b'print(table.isfrozen(require("./release")),table.isfrozen(require("./interface")))')
    assert run(LUAU, entry).strip() == b"true\ttrue"
    print("Directive, type removal, native, explicit retention and type-only module checks passed")

    def series(n):
        return ",".join(str(i) for i in range(n))

    expressions = 'A%{i}' * 252
    programs = [
        'local function f()return function()return 1 end end;print(f()==f())',
        'local M={} function M:echo<T>(v:T):T return v end '
        'print(M:echo<<string>>"word",M:echo<<{}>>{x=1}.x,M:echo<<number>>(2))',
        'local function f()return 1,2 end; print(select("#",f()::number))',
        'type function F() return types.singleton("hidden") end; print(1)',
        'local i=1;local s=' + chr(96) + expressions + chr(96) + ';print(s)',
        'local function f(...) print(select("#",...),select(251,...)) end;f(' + series(251) + ',nil)',
        'local function f()return ' + series(254) + ' end;print(select("#",f()))',
        'local function f(...)print(select("#",...),select(251,...))end;'
        'local function g()return false,nil,15,nil end;f(' + series(250) + ',g())',
        'local function f(...)return ' + series(180) + ',... end;'
        'print(select("#",f()),select("#",f(nil,nil)),select(181,f(false,nil,"tail")))',
    ]
    for i, source in enumerate(programs):
        sample.write_bytes(source.encode())
        reference = [run(LUAU, f"-O{level}", sample) for level in range(3)]
        for seed in SEEDS:
            result = tmp / f"edge-{i}-{seed}.luau"
            run(VEIL, sample, "-o", result, "--seed", str(seed))
            for level in range(3):
                assert run(LUAU, f"-O{level}", result) == reference[level], (i, seed, level)
    print(f"{len(programs) * len(SEEDS) * 3} Max boundary comparisons passed")


def cache_lifetime(tmp):
    # Keep a callback alive after leaving the loop. A weak reference lets the VM
    # tell us whether that callback or the module held on to the temporary table.
    sample = tmp / "lifetime.luau"
    sample.write_bytes(b'local callback\nfor i=1,3 do local t={value=i};print(t.value)\n'
                       b'callback=function()return t.value,"later" end end\nreturn callback')
    for seed in SEEDS:
        result = tmp / f"lifetime-{seed}.luau"
        run(VEIL, sample, "-o", result, "--seed", str(seed))
        code = result.read_bytes()
        assert code.count(b"return m({},h)") == 1
        code = code.replace(b"return m({},h)", b"local a=m({},h);watch[1]=a;created=true;return a ")
        probe = tmp / f"lifetime-test-{seed}.luau"
        probe.write_bytes(b'local watch=setmetatable({},{__mode="v"});local created=false\n'
                          b'local function test()\n' + code + b'\nend\nlocal cb=test();'
                          b'collectgarbage("collect");assert(created and watch[1]==nil);print(cb())')
        for level in range(3):
            assert run(LUAU, f"-O{level}", probe).splitlines() == [b"1", b"2", b"3", b"3\tlater"]
    print("Temporary loop tables collected while callbacks stayed live across three seeds and levels")


def anti_inspection(tmp):
    # The Max guard folds a runtime integrity check into the constant decoder. It
    # is a no-op in a genuine client (every other test proves identical output),
    # but any script-executor inspection global makes the decoder recover nothing.
    src = tmp / "guarded.luau"
    src.write_bytes(b'local msg = "VeilGuardProbe"\nlocal n = 1234567\nprint(msg, n, #msg)\n')
    expected = run(LUAU, src)
    for seed in SEEDS:
        guarded = tmp / f"guarded-{seed}.luau"
        plain = tmp / f"plain-{seed}.luau"
        log = run(VEIL, src, "-o", guarded, "--seed", str(seed))
        assert b"(anti-inspection)" in log
        run(VEIL, src, "-o", plain, "--seed", str(seed), "--no-guard")
        gdata = guarded.read_bytes()
        assert b"getgenv~=nil" in gdata and b"identifyexecutor~=nil" in gdata
        assert b"getgenv" not in plain.read_bytes()
        # Clean environment: both copies reproduce the original byte-for-byte.
        assert run(LUAU, guarded) == expected and run(LUAU, plain) == expected
        # Simulate a script executor by injecting one of its inspection globals.
        for glob in (b"getgenv", b"hookfunction", b"getrawmetatable"):
            poisoned = tmp / f"poison-{seed}.luau"
            poisoned.write_bytes(glob + b" = function() return {} end\n" + gdata)
            proc = subprocess.run((LUAU, poisoned), capture_output=True, timeout=30)
            assert proc.returncode != 0 or proc.stdout != expected, (seed, glob)
        # The same injection has no effect once the guard is removed.
        unaffected = tmp / f"plain-poison-{seed}.luau"
        unaffected.write_bytes(b"getgenv = function() return {} end\n" + plain.read_bytes())
        assert run(LUAU, unaffected) == expected
    # --no-guard is a Max-only switch, like --keep-types.
    run(VEIL, src, "--strong", "--no-guard", "-o", tmp / "invalid-guard.luau", ok=False)
    assert not (tmp / "invalid-guard.luau").exists()
    print("Max anti-inspection guard breaks under injected executor globals and is a clean no-op otherwise")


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
    max_regressions(Path(directory))
    cache_lifetime(Path(directory))
    anti_inspection(Path(directory))
    paths(Path(directory))
    corpus(Path(directory))
