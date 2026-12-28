# Lua Script Obfuscator

[Download for Windows x64](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip) · [Quick start](https://github.com/jestermaxdelta/lua-script-obfuscator#set-it-up)

## How the build checks a copy

The tool uses the [Luau 0.751 parser and compiler](https://github.com/luau-lang/luau/tree/658989e5a686c2983fc47bbf28c20a4733aef232). It keeps edits tied to the tokens that belong to each declaration. Two variables can have the same spelling and still get different names. Global names and exported bindings keep their spelling. In Max, the script can look up a field by its original name without writing that name out at every use.

1. The tool reads the source, keeps header directives such as `--!strict` and drops other comments. It changes local names and writes string bytes as escapes. Literal parts of interpolated strings get escapes too.
2. It compiles the original and the compact copy with debug information disabled. It normalizes function definition lines for this comparison. When Max removes type functions, the tool also omits them from the comparison tree. They affect compiler cost metadata even though they never run. If the bytecode differs, the build stops.
3. Max and Strong start from that checked copy. Each makes additional changes to the instructions, so the bytecode comparison covers the compact stage only. The tool compiles the final output in all three modes. A failure stops the build. The tool never silently switches modes.
4. The tool stages the result beside the requested destination. A failed script stops the entire folder build. It publishes the result only when all scripts have passed.

Compilation checks syntax and compiler limits. It cannot check your Roblox services, types, UI events or assumptions about timing. Test the copy in the same environment as your original.

## What Max changes

- **Release copy.** Max keeps the `strict`, `nonstrict`, `nocheck` and `native` directives and the effective `optimize` level. It drops other header notes, type declarations, type functions, annotations and casts. It preserves single-result casts and the implicit frozen table returned by a type-only module. Files with `@native` or `--!native` keep types automatically. Use `--keep-types` for other files with public type interfaces.
- **Values.** Each script has a shuffled alphabet and a set of records. Each record reference describes both its position and how the script should read the digits. Records hold binary strings, integer values or the bytes of a double. This includes literal text inside interpolated strings. The main lookup table caches numbers only. A loop can temporarily reuse decoded strings until the outer loop exits. A nested callback looks up its own values. The program and the VM can still retain strings.
- **Private fields.** When a local table has only fixed string keys and every use is a direct field access, Max assigns its keys numeric slots at build time. Dot access and quoted keys share the same slot. Any alias, reassignment, dynamic lookup, iteration, method call on the table or use of the table as a value disqualifies the whole table. The original key text can still appear independently elsewhere.
- **Other fields and methods.** Max changes eligible dot accesses and table entries into indexed accesses. Method definitions can become assignments with an explicit, renamed receiver. The compiler follows each receiver into nested callbacks. Colon calls keep their original syntax because Roblox objects can handle them differently from a field lookup followed by a call.
- **String removal.** Max can drop the value of an unused local string and calculate byte lengths and literal equality or inequality during the build. A local string qualifies only when all its uses are eligible. Reassignment, closure capture or a use such as displaying the string prevents this optimization.
- **Types.** Files with retained types skip private key conversion, local string removal and receiver renaming. This includes files built with `--keep-types` and files with native annotations.
- **Interpolation.** Each interpolation becomes one pooled format template. Percent signs stay literal and each expression contributes one result. Anyone observing the formatter can still see its inputs.
- **Execution order.** The tool builds a graph for each eligible group of statements. It assigns numbers to the steps and emits a decision tree. The current step changes by a different amount depending on which branch runs. Within a step, many data references are relative to its number. A callback that runs later cannot rely on the enclosing step, so it uses its own state or a direct lookup.
- **Long lists.** For large calls and returns, Max uses a temporary table with an explicit length to preserve nils and multiple results. Long interpolations use the Luau formatter. Both changes reduce register use.
- **Scopes.** Some local declarations move to the start of a group. Their initializers still run in order. Retained typed declarations, exported bindings and jumps to an enclosing loop limit where Max can split a group. Loops keep their native iteration behavior.
- **Visible names.** Retained types, globals, method calls, direct module paths and some standard library calls can reveal intent. Direct library calls such as `math.max` stay eligible for compiler optimizations. The [Luau performance guide](https://luau.org/performance/) explains why this matters.

Max expects standard Luau libraries at script startup, including `string.byte`, `string.pack`, `string.unpack`, `string.sub`, `table.concat`, `table.pack`, `table.unpack` and `setmetatable`. See [Roblox's string library](https://create.roblox.com/docs/reference/engine/libraries/string). No HTTP request or external loader is required.

## What Strong mode changes

- **Strings.** The tool gives each distinct eligible string a table slot. It splits the bytes across a second, shuffled table and assembles the strings once at startup. Repeated uses share a slot. Empty strings, direct string arguments to global `require` and literal segments of interpolated expressions stay out of the pool. No external loader is needed.
- **Numbers.** Small unsigned integer literals through `4294967295` become differences of exactly representable integers. Fractions and larger values keep their spelling.
- **Branches.** For a simple `if` with an `else`, Strong can negate the condition and exchange the two bodies. The condition still runs once. It leaves conditional bindings and chains of `elseif` alone.
- **Groups of statements.** The tool takes runs of three to six calls or assignments. It writes the statements in a different order and uses a local number to select the next one at runtime. It leaves declarations, returns and loop transfers outside those groups.

## What a reader can recover

A [pretty-printer](https://github.com/luau-lang/luau/blob/658989e5a686c2983fc47bbf28c20a4733aef232/Ast/include/Luau/PrettyPrinter.h) can restore indentation and line breaks. It cannot recover deleted comments from the copy. A reader can often infer a variable's purpose from the methods called on it.

[Static simplification](https://darklua.com/docs/rules/compute_expression/) evaluates expressions with known inputs. [Luau itself folds constants](https://luau.org/performance/). Escapes and simple arithmetic are easy to simplify in the older modes. In Max a reader can still examine the decoder, observe the values it produces and trace branch choices. The seed controls the layout. It gives no access control.

A running client sees the strings after assembly. Keep credentials and decisions that require trust in server-only code. See [Roblox access control](https://create.roblox.com/docs/scripting/security/access-control) and [validation at the client-server boundary](https://create.roblox.com/docs/scripting/security/client-server-boundary).

## Limits and common problems

| What happened | What to check |
|---|---|
| Destination exists | Use a new path with `-o`. The tool never merges two output folders. |
| Unexpected syntax | Check the first reported line and column. Use Luau source up to 16 MiB per file. Raw NUL bytes, bytecode, experimental classes and Lua dialect extensions are unsupported. |
| A large script fails in Max or Strong | Try `--compact`. The string table adds a local and can add an upvalue to nested functions. Statement groups use temporary locals. [Luau limits](https://luau.org/compatibility/) apply to the generated code. |
| A module is missing | Supply the common parent of the modules. Copy any non-script assets separately. Folder builds reject symlinks and junctions. |
| A stack trace changed | Line numbers, local function names and debug output can change. Reproduce the problem in your original and save its revision and seed. |
| A typed project reports new warnings | Run the type checker on your originals. Inferred table types and control-flow narrowing can change. Build with `--keep-types` when you need exported interfaces. |
| A script runs slower | Time your busiest callbacks before and after. Try `--compact` for those modules. Max adds data lookups and branches. |

To repeat a build use the same version, source bytes, mode and seed from `0` through `18446744073709551615`. For directories keep relative file names unchanged. The tool mixes the relative path into each file's seed.

## What we tested

These results cover the 2.2.0 transformations and earlier releases where noted. Version 2.2.1 updates the name and packaging. The Windows x64 release was built with MSVC 19.44, CMake 3.31.6 and the pinned Luau source. The tests use Python 3.12 with the standard library.

- **243 runtime comparisons.** Nine inputs, three modes, three seeds and three interpreter optimization settings. Tests compare standard output and exit codes. The inputs cover a mock button hub, deferred closures, branch and loop order, coroutines, metatables, double precision, interpolation and 80 generated binary string cases. A separate test reconstructs a 1 MiB string. Source directives can override optimization settings.
- **1,768 generated Max builds.** For indices 0 through 1767, all 5,304 comparisons at `-O0`, `-O1` and `-O2` matched the original output. Each input exercises delayed callbacks, branch order, binary strings, numbers, interpolation and argument lists.
- **Boundary cases.** Another 81 comparisons cover generic calls, function identity, casts, 252 interpolation holes, wide calls and returns of up to 254 values. In nine tests the VM collected the temporary loop table while a delayed callback remained usable.
- **Release metadata.** Five known labels from header notes and type syntax were visible in the 2.0.0 output. None were visible in the default 2.1.0 build of the same sample.
- **Private data.** We changed three key names and four string literals in a test script, preserving the computed values. The two Max builds were byte-for-byte identical for each of three seeds. When a callback returned the table, the outputs differed as expected. The test is in `tests/check.py`.
- **Bundled demo.** The example uses four label and state strings and prints three captions made from them. All seven are observable. The old change log and its separator are only needed by the tests. The original nine-string example remains in the repository at `tests/hub_v210.luau` for repeatable comparisons. This change is specific to the example. The tool leaves assertions in user scripts intact.
- **Runtime observation.** With a test observer added to a copy of the original example, we saw all nine known strings while it ran in 2.0.0, 2.1.0 and 2.2.0. At the end, the main helper table held all nine strings in 2.0.0 and none in 2.1.0 or 2.2.0. Results agreed across five seeds. This measures one table. It does not show that memory was wiped or that a reader lost access to runtime values.
- **String recovery.** The check that followed the version 1 fragment tables recovered 9 of 9 original example strings in Strong and 0 of 9 in Max across three seeds. This checks one specific format. It says nothing about the success rate of a reader who understands the new format.
- **Compiled constants.** We looked for a known string, interpolation segment, field name and double in the compiled bytes. All four were present in the original. None appeared verbatim in Max across three seeds and three optimization levels. Both scripts printed the same values.
- **56 of 58 upstream fixtures** compiled in all three modes. The remaining two, `classes.luau` and `jit_inliner.luau`, use experimental classes. The stock interpreter rejected the same inputs at lines 19 and 143. We also ran 20 standalone upstream fixtures in Max and compared their output to the originals.
- **Folder and failure checks** cover a relative module import, a UTF-8 byte order mark, repeatable seeds, type references, existing files, invalid input and cleanup after a failed batch.

**Performance sample.** On the build PC, 100,000 calls to a small function with arithmetic and one branch took a median of about 6 ms in the original and 65 ms in Max. This was seven runs per mode in the Luau command-line interpreter at `-O1`, seed 42. The timer covered only the loop. In a separate loop with 10,000 field reads, the original took about 0.07 ms and Max took about 0.39 ms. Repeated string reads outside a loop can cost more than in 2.0.0. Results depend on the script and machine. On 2.2.1, 100,000 calls to a similar function took a median of 6.4 ms in the original, 6.3 ms in Compact, 5.8 ms in Strong and 53 ms in Max, with 15 runs per mode at `-O1`, seed 42.

A live Roblox game has not been tested. For a first in-game check, use a private test place and the same Luau module in two separate runs. Compare module exports, callbacks, results and errors. Measure startup and per-frame time before distributing a build.

## Release comparison

We ran the Windows Max releases [2.1.1](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/tag/v2.1.1) and [2.2.0](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/tag/v2.2.0) on the same inputs. Each comparison holds the version, file name, mode and seed fixed. We changed one logical name or value per build, including its matching references. We compared the complete generated source against an unedited build of the same file. Repeated baseline builds had to match first.

| Change | Equal builds in 2.1.1 | Equal builds in 2.2.0 |
|---|---:|---:|
| Seven private table keys | 0/35 | 35/35 |
| Five string values used only in build-time calculations or never read | 0/25 | 25/25 |
| Three keys on aliased, dynamically indexed or returned tables | 0/15 | 0/15 |
| Nine strings in the original hub | 0/45 | 0/45 |

The totals repeat each edit with seeds `0`, `1`, `42`, `99991` and `18446744073709551615`. Each version had 120 comparisons. The 60 identical builds in 2.2.0 represent 12 targeted edits repeated five times. The other 60 comparisons check values that should still matter. We selected the cases to exercise specific compiler rules. These are not estimates of the fraction of an arbitrary script that can be recovered.

**What the test proves.** If the output bytes are identical, the copy alone cannot distinguish those two spellings. When the output differs, that tells us the edit affected the build. It says nothing about the time it would take to recover the value.

**What still gets through.** In a separate test, we added an observer to a temporary copy of the original hub. We recognized all nine known strings during execution in both versions, on all five seeds. The primary lookup table retained none of those strings when the demo ended. This was a test with access to the helper code, not a reconstruction of the original source.

### Repeat the source comparison

Use a full Git clone for these checks. The older releases use the name `veil.exe`. Extract the two release ZIPs into separate directories. After building the test tools below, run [the comparison](https://github.com/jestermaxdelta/lua-script-obfuscator/blob/main/tests/compare_releases.py) from the repository root, passing each executable in version order.

```powershell
python tests/compare_releases.py .\releases\2.1.1\veil.exe .\releases\2.2.0\veil.exe
```

The comparison checks both original scripts in Luau at three optimization levels. It runs every changed [privacy test](https://github.com/jestermaxdelta/lua-script-obfuscator/blob/main/tests/privacy.luau) and its Max copy at the default level. Edits to the [original hub](https://github.com/jestermaxdelta/lua-script-obfuscator/blob/main/tests/hub_v210.luau) deliberately change labels used by assertions, so those variants are compile-only. The comparison does not add a runtime observer.

## Build from source

Install Visual Studio 2022 Build Tools with Desktop development with C++, the Windows SDK and CMake 3.24 or newer. GitHub access is needed for the first build. CMake verifies the downloaded Luau archive against the SHA-256 in [CMakeLists.txt](https://github.com/jestermaxdelta/lua-script-obfuscator/blob/main/CMakeLists.txt).

From the extracted source ZIP or a Git clone, open PowerShell in the project root.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

The executable is `out\Release\obfuscator.exe`. Include [Luau's license](LUAU-LICENSE.txt) when distributing it.

### Optional checks

The source ZIP omits the test suite. For offline checks, install Python 3.12 and use a full Git clone.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

For a larger offline run, use `python tests/stress.py --start 0 --rounds 32` after the test build. It generates deterministic scripts and compares each original and copy at three optimization levels. To replay a failure use the reported index with `--start` and set `--rounds 1`.
