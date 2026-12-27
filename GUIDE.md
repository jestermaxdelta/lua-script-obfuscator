# Luau Veil guide

## How Veil checks a copy

Veil uses the [Luau 0.751 parser and compiler](https://github.com/luau-lang/luau/tree/658989e5a686c2983fc47bbf28c20a4733aef232). It keeps edits tied to the tokens that belong to each declaration. Two variables can have the same spelling and still get different names. Global names and exported bindings keep their spelling. In Max, the script can look up a field by its original name without writing that name out at every use.

1. Veil reads the source, keeps header directives such as `--!strict` and drops other comments. It changes local names and writes string bytes as escapes. Literal parts of interpolated strings get escapes too.
2. It compiles the original and the compact copy with debug information disabled. It normalizes function definition lines for this comparison. When Max removes type functions, Veil also omits them from the comparison tree. They affect compiler cost metadata even though they never run. If the bytecode differs, the build stops.
3. Max and Strong start from that checked copy. Each makes additional changes to the instructions, so the bytecode comparison covers the compact stage only. Veil compiles the final output in all three modes. A failure stops the build. Veil never silently switches modes.
4. Veil stages the result beside the requested destination. A failed script stops the entire folder build. It publishes the result only when all scripts have passed.

Compilation checks syntax and compiler limits. It cannot check your Roblox services, types, UI events or assumptions about timing. Test the copy in the same environment as your original.

## What Max changes

- **Release copy.** Max keeps the `strict`, `nonstrict`, `nocheck` and `native` directives and the effective `optimize` level. It drops other header notes, type declarations, type functions, annotations and casts. It preserves single-result casts and the implicit frozen table returned by a type-only module. Files with `@native` or `--!native` keep types automatically. Use `--keep-types` for other files with public type interfaces.
- **Values.** Each script has a shuffled alphabet and a set of records. Each record reference describes both its position and how the script should read the digits. Records hold binary strings, integer values or the bytes of a double. This includes literal text inside interpolated strings. The main lookup table caches numbers only. A loop can temporarily reuse decoded strings until the outer loop exits. A nested callback looks up its own values. The program and the VM can still retain strings.
- **Fields.** Max changes eligible dot accesses and table entries into indexed accesses. A method definition can become an assignment with an explicit receiver. Colon calls keep their original syntax because Roblox objects can handle them differently from a field lookup followed by a call.
- **Execution order.** Veil builds a graph for each eligible group of statements. It assigns numbers to the steps and emits a decision tree. The current step changes by a different amount depending on which branch runs. Within a step, many data references are relative to its number. A callback that runs later cannot rely on the enclosing step, so it uses its own state or a direct lookup.
- **Long lists.** For large calls and returns, Max uses a temporary table with an explicit length to preserve nils and multiple results. Long interpolations use the Luau formatter. Both changes reduce register use.
- **Scopes.** Some local declarations move to the start of a group. Their initializers still run in order. Retained typed declarations, exported bindings and jumps to an enclosing loop limit where Veil can split a group. Loops keep their native iteration behavior.
- **Visible names.** Retained types, globals, method calls, direct module paths and some standard library calls can reveal intent. Direct library calls such as `math.max` stay eligible for compiler optimizations. The [Luau performance guide](https://luau.org/performance/) explains why this matters.
- **Anti-inspection guard.** On by default, Max evaluates a small integrity check once at startup, in the value decoder's own scope. It confirms that the captured standard functions (`string.byte`, `string.pack`, `string.unpack`, `table.concat`, `string.sub`) still behave correctly on fixed inputs, and it looks for globals that only a script executor or inspection tool injects (for example `getgenv`, `hookfunction`, `getrawmetatable`, `decompile`). Each check contributes zero in a genuine client and in the pinned command-line interpreter, so a clean copy decodes byte-for-byte as before. The combined result is folded into the decoder's data pointer and key: if any check fails, every string and number decodes to the wrong value and the script stops working, with no separate branch to delete. The guard only appears when the script has pooled values to protect. Pass `--no-guard` to omit it; the switch is Max-only.

Max expects standard Luau libraries at script startup, including `string.byte`, `string.pack`, `string.unpack`, `string.sub`, `table.concat`, `table.pack`, `table.unpack` and `setmetatable`. See [Roblox's string library](https://create.roblox.com/docs/reference/engine/libraries/string). No HTTP request or external loader is required.

## What Strong mode changes

- **Strings.** Veil gives each distinct eligible string a table slot. It splits the bytes across a second, shuffled table and assembles the strings once at startup. Repeated uses share a slot. Empty strings, direct string arguments to global `require` and literal segments of interpolated expressions stay out of the pool. No external loader is needed.
- **Numbers.** Small unsigned integer literals through `4294967295` become differences of exactly representable integers. Fractions and larger values keep their spelling.
- **Branches.** For a simple `if` with an `else`, Veil can negate the condition and exchange the two bodies. The condition still runs once. It leaves conditional bindings and chains of `elseif` alone.
- **Groups of statements.** Veil takes runs of three to six calls or assignments. It writes the statements in a different order and uses a local number to select the next one at runtime. It leaves declarations, returns and loop transfers outside those groups.

## What a reader can recover

A [pretty-printer](https://github.com/luau-lang/luau/blob/658989e5a686c2983fc47bbf28c20a4733aef232/Ast/include/Luau/PrettyPrinter.h) can restore indentation and line breaks. It cannot recover deleted comments from the copy. A reader can often infer a variable's purpose from the methods called on it.

[Static simplification](https://darklua.com/docs/rules/compute_expression/) evaluates expressions with known inputs. [Luau itself folds constants](https://luau.org/performance/). Escapes and simple arithmetic are easy to simplify in the older modes. In Max a reader can still examine the decoder, observe the values it produces and trace branch choices. The seed controls the layout. It gives no access control.

A running client sees the strings after assembly. Keep credentials and decisions that require trust in server-only code. See [Roblox access control](https://create.roblox.com/docs/scripting/security/access-control) and [validation at the client-server boundary](https://create.roblox.com/docs/scripting/security/client-server-boundary).

The Max anti-inspection guard raises the cost of automated reading rather than preventing it. It breaks a copy that runs under a script executor or a tampered standard library, so a dump or a hook that replaces those functions recovers nothing. It does not stop a reader who studies the copy offline: the checks are ordinary Luau in the output, and someone who understands them can edit the guard out and restore decoding, just as they can with the rest of the transform. A behaviour-preserving hook that leaves the standard functions intact and defines none of the probed globals is not detected. Treat the guard as a deterrent against casual and automated inspection, not as access control.

## Limits and common problems

| What happened | What to check |
|---|---|
| Destination exists | Use a new path with `-o`. Veil never merges two output folders. |
| Unexpected syntax | Check the first reported line and column. Use Luau source up to 16 MiB per file. Raw NUL bytes, bytecode, experimental classes and Lua dialect extensions are unsupported. |
| A large script fails in Max or Strong | Try `--compact`. The string table adds a local and can add an upvalue to nested functions. Statement groups use temporary locals. [Luau limits](https://luau.org/compatibility/) apply to the generated code. |
| A module is missing | Supply the common parent of the modules. Copy any non-script assets separately. Folder builds reject symlinks and junctions. |
| A stack trace changed | Line numbers, local function names and debug output can change. Reproduce the problem in your original and save its revision and seed. |
| A typed project reports new warnings | Run the type checker on your originals. Inferred table types and control-flow narrowing can change. Build with `--keep-types` when you need exported interfaces. |
| A script runs slower | Time your busiest callbacks before and after. Try `--compact` for those modules. Max adds data lookups and branches. |

To repeat a build use the same Veil version, source bytes, mode and seed from `0` through `18446744073709551615`. For directories keep relative file names unchanged. Veil mixes the relative path into each file's seed.

## What we tested

The Windows x64 release was built with MSVC 19.44, CMake 3.31.6 and the pinned Luau source. The tests use Python 3.12 with the standard library.

- **216 runtime comparisons.** Eight inputs, three modes, three seeds and three interpreter optimization settings. Tests compare standard output and exit codes. The inputs cover a mock button hub, deferred closures, branch and loop order, coroutines, metatables, double precision, interpolation and 80 generated binary string cases. A separate test reconstructs a 1 MiB string. Source directives can override optimization settings.
- **1,768 generated Max builds.** For indices 0 through 1767, all 5,304 comparisons at `-O0`, `-O1` and `-O2` matched the original output. Each input exercises delayed callbacks, branch order, binary strings, numbers, interpolation and argument lists.
- **Boundary cases.** Another 81 comparisons cover generic calls, function identity, casts, 252 interpolation holes, wide calls and returns of up to 254 values. In nine tests the VM collected the temporary loop table while a delayed callback remained usable.
- **Release metadata.** Five known labels from header notes and type syntax were visible in the 2.0.0 output. None were visible in the default 2.1.0 build of the same sample.
- **Bundled demo.** In 2.1.1 the example uses four label and state strings and prints three captions made from them. All seven are observable. The old change log and its separator are only needed by the tests. The original nine-string example remains in the repository at `tests/hub_v210.luau` for repeatable comparisons. This change is specific to the example. Veil leaves assertions in user scripts intact.
- **Runtime observation.** With a test observer added to a copy of the original example, we saw all nine known strings while it ran in 2.0.0 and 2.1.0. At the end, the main helper table held all nine strings in 2.0.0 and none in 2.1.0. Results agreed across five seeds. This measures one table. It does not show that memory was wiped or that a reader lost access to runtime values.
- **String recovery.** The check that followed the version 1 fragment tables recovered 9 of 9 original example strings in Strong and 0 of 9 in Max across three seeds. This checks one specific format. It says nothing about the success rate of a reader who understands the new format.
- **Compiled constants.** We looked for a known string, interpolation segment, field name and double in the compiled bytes. All four were present in the original. None appeared verbatim in Max across three seeds and three optimization levels. Both scripts printed the same values.
- **56 of 58 upstream fixtures** compiled in all three modes. The remaining two, `classes.luau` and `jit_inliner.luau`, use experimental classes. The stock interpreter rejected the same inputs at lines 19 and 143. We also ran 20 standalone upstream fixtures in Max and compared their output to the originals.
- **Folder and failure checks** cover a relative module import, a UTF-8 byte order mark, repeatable seeds, type references, existing files, invalid input and cleanup after a failed batch.

**Performance sample.** On the build PC, 100,000 calls to a small function with arithmetic and one branch took a median of about 5 ms in the original and 60 ms in Max. This was seven runs per mode in the Luau command-line interpreter at `-O1`, seed 42. The timer covered only the loop. In a separate loop with 10,000 field reads, the original took about 0.07 ms and Max took about 0.41 ms. Repeated string reads outside a loop can cost more than in 2.0.0. Results depend on the script and machine.

A live Roblox game has not been tested. For a first in-game check, use a private test place and the same Luau module in two separate runs. Compare module exports, callbacks, results and errors. Measure startup and per-frame time before distributing a build.

## Build from source

Install Visual Studio 2022 Build Tools with Desktop development with C++, the Windows SDK and CMake 3.24 or newer. GitHub access is needed for the first build. CMake verifies the downloaded Luau archive against the SHA-256 in [CMakeLists.txt](CMakeLists.txt).

From the repository root, run this in PowerShell.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

For a larger offline run, use `python tests/stress.py --start 0 --rounds 32` after the test build. It generates deterministic scripts and compares each original and copy at three optimization levels. To replay a failure use the reported index with `--start` and set `--rounds 1`.

The program is `out\Release\veil.exe`. Omit `-Test` to skip the Luau command-line tools and Python tests. Include [Luau's license](LUAU-LICENSE.txt) when distributing the binary.
