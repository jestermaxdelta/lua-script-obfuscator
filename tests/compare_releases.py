"""Compare source retention in released Max builds. No unknown Luau input is run."""
import argparse
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
SEEDS = (0, 1, 42, 99991, 2**64 - 1)
# One logical name or value per variant. Update references to the same key together.
PROBES = {
    "private fields": [
        [(b"amount = 4", b"score = 4"), (b"\\97mount", b"score"), (b"record.amount +", b"record.score +")],
        [(b"total", b"grandTotal")],
        [(b"x\\0y", b"x\\0z")],
        [(b'[""]', b'["nonempty"]')],
        [(b"record.read", b"record.fetch")],
        [(b"amount = 99", b"inner = 99"), (b"read(record.amount)", b"read(record.inner)")],
        [(b"count = 9", b"localScore = 9"), (b"captured, self.count", b"captured, self.localScore")],
    ],
    "redundant strings": [
        [(b"not needed", b"unused note")],
        [(b"AB\\0C", b"DE\\0F")],
        [(b"AB\\0X", b"GH\\0I")],
        [(b"\\255\\0", b"\\127\\0")],
        [(b'"foo"', b'"bar"')],
    ],
    "aliased, dynamic or returned fields": [
        [(b"name", b"title")],
        [(b"fee", b"rate")],
        [(b"answer", b"reply")],
    ],
}


def run(*args):
    return subprocess.check_output(args, timeout=20)


def measure(exe, luau, root):
    def build(data, seed):
        source.write_bytes(data)
        run(exe, source, "--max", "--seed", str(seed), "-o", target)
        result = target.read_bytes()
        target.unlink()
        return result

    source = root / "base.luau"
    target = root / "build.luau"
    sample = (ROOT / "tests/privacy.luau").read_bytes()
    hub = (ROOT / "tests/hub_v210.luau").read_bytes()
    known = sorted(set(re.findall(rb'"([^"]+)"', hub)))
    assert len(known) == 9
    groups = dict(PROBES)
    groups["original demo strings"] = [[(b'"' + s + b'"', b'"' + s + b'!"')] for s in known]
    print(run(exe, "--help").splitlines()[0].decode())
    for seed in SEEDS:
        anchors = {}
        for fixture in (sample, hub):
            result = build(fixture, seed)
            assert result == build(fixture, seed), "non-deterministic baseline"
            target.write_bytes(result)
            for level in ("-O0", "-O1", "-O2"):
                assert run(luau, level, source) == run(luau, level, target)
            target.unlink()
            anchors[fixture] = result
        for group, probes in groups.items():
            fixture = hub if group == "original demo strings" else sample
            same = 0
            for changes in probes:
                variant = fixture
                for old, new in changes:
                    assert old in variant, (group, old)
                    if fixture == hub:
                        variant = re.sub(rb'"[^"]*"', lambda m: new if m[0] == old else m[0], variant)
                    else:
                        variant = variant.replace(old, new)
                assert variant != fixture
                # Demo mutations deliberately alter UI text and may invalidate its own assertions.
                generated = build(variant, seed)
                if fixture == sample:
                    target.write_bytes(generated)
                    assert run(luau, source) == run(luau, target) == run(luau, ROOT / "tests/privacy.luau")
                    target.unlink()
                same += generated == anchors[fixture]
            print(f"seed {seed:20d}   {group:36s}  identical {same}/{len(probes)}")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without Python optimization flags")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("previous", type=Path)
    parser.add_argument("current", type=Path)
    parser.add_argument("--luau", type=Path, default=ROOT / "out/_deps/luau-build/Release/luau.exe")
    args = parser.parse_args()
    with TemporaryDirectory(prefix="veil-compare-") as tmp:
        for exe in (args.previous, args.current):
            measure(exe.resolve(strict=True), args.luau.resolve(strict=True), Path(tmp))
