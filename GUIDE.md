# Luau Veil guide

## How Veil checks a copy

Veil uses the [Luau 0.751 parser and compiler](https://github.com/luau-lang/luau/tree/658989e5a686c2983fc47bbf28c20a4733aef232). It keeps edits tied to the tokens that belong to each declaration. Two variables can have the same spelling and still get different names. Fields, globals, the implicit `self` in methods and exported names keep their spelling.

1. Veil reads the source, keeps header directives such as `--!strict` and drops other comments. It changes local names and writes string bytes as escapes. Literal parts of interpolated strings get escapes too.
2. It compiles the original and the compact copy with debug information disabled. It normalizes the line where each function starts for this comparison. If the bytecode differs, the build stops.
3. Strong mode takes that checked copy and runs the extra steps below. The final output in either mode must compile with the regular compiler settings. The strong transformations deliberately change the instructions, so the bytecode comparison covers the compact stage only.
4. Veil stages the result beside the requested destination. A failed script stops the entire folder build. It publishes the result only when all scripts have passed.

Compilation checks syntax and compiler limits. It cannot check your Roblox services, types, UI events or assumptions about timing. Test the copy in the same environment as your original.

## What strong mode changes

- **Strings.** Veil gives each distinct eligible string a table slot. It splits the bytes across a second, shuffled table and assembles the strings once at startup. Repeated uses share a slot. Empty strings, direct string arguments to global `require` and literal segments of interpolated expressions stay out of the pool. No external loader is needed.
- **Numbers.** Small unsigned integer literals through `4294967295` become differences of exactly representable integers. Fractions and larger values keep their spelling.
- **Branches.** For a simple `if` with an `else`, Veil can negate the condition and exchange the two bodies. The condition still runs once. It leaves conditional bindings and chains of `elseif` alone.
- **Groups of statements.** Veil takes runs of three to six calls or assignments. It writes the statements in a different order and uses a local number to select the next one at runtime. It leaves declarations, returns and loop transfers outside those groups.

## What a reader can recover

A [pretty-printer](https://github.com/luau-lang/luau/blob/658989e5a686c2983fc47bbf28c20a4733aef232/Ast/include/Luau/PrettyPrinter.h) can restore indentation and line breaks. It cannot recover deleted comments from the copy. A reader can often infer a variable's purpose from the methods called on it.

[Static simplification](https://darklua.com/docs/rules/compute_expression/) evaluates expressions with known inputs. [Luau itself folds constants](https://luau.org/performance/). Escapes and integer rewrites are easy to simplify. A reader can follow table indices to rebuild strings, trace branch choices and reconstruct the order of statements. Changing the seed changes the layout. The seed is not a password.

A running client sees the strings after assembly. Keep credentials and decisions that require trust in server-only code. See [Roblox access control](https://create.roblox.com/docs/scripting/security/access-control) and [validation at the client-server boundary](https://create.roblox.com/docs/scripting/security/client-server-boundary).

## Limits and common problems

| What happened | What to check |
|---|---|
| Destination exists | Use a new path with `-o`. Veil never merges two output folders. |
| Unexpected syntax | Check the first reported line and column. Use Luau source up to 16 MiB per file. Raw NUL bytes, bytecode, experimental classes and Lua dialect extensions are unsupported. |
| A large script fails in strong mode | Try `--compact`. The string table adds a local and can add an upvalue to nested functions. Statement groups use temporary locals. [Luau limits](https://luau.org/compatibility/) apply to the generated code. |
| A module is missing | Supply the common parent of the modules. Copy any non-script assets separately. Folder builds reject symlinks and junctions. |
| A stack trace changed | Line numbers, local function names and debug output can change. Reproduce the problem in your original and save its revision and seed. |
| A typed project reports new warnings | Run the type checker on your originals. Inferred table types and control-flow narrowing can change. Keep your original types and test exported interfaces. |
| A script runs slower | Compare both modes with your real input. Strong mode adds startup allocations, lookups and branches. |

To repeat a build use the same Veil version, source bytes, mode and seed from `0` through `18446744073709551615`. For directories keep relative file names unchanged. Veil mixes the relative path into each file's seed.

## What we tested

The Windows x64 release was built with MSVC 19.44, CMake 3.31.6 and the pinned Luau source. The tests use Python 3.12 with the standard library.

- **72 runtime comparisons.** Four inputs, two modes, three seeds and three interpreter optimization settings. We compared standard output and checked exit codes. The inputs cover a mock button hub, language semantics, statement order with coroutine yields and metatables, and 80 generated cases with binary strings and integer values. Source directives can override optimization settings.
- **56 of 58 upstream fixtures** compiled in both modes. The remaining two, `classes.luau` and `jit_inliner.luau`, use experimental classes. The stock interpreter rejected the same inputs at lines 19 and 143. This part of the suite checks compilation only.
- **Folder and failure checks** cover a relative module import, a UTF-8 byte order mark, repeatable seeds, type references, existing files, invalid input and cleanup after a failed batch.

A live Roblox game has not been tested. For a first in-game check, use a private test place and the same Luau module in two separate runs. Compare module exports, callbacks, results and errors. Measure startup and per-frame time before distributing a build.

## Build from source

Install Visual Studio 2022 Build Tools with Desktop development with C++, the Windows SDK and CMake 3.24 or newer. GitHub access is needed for the first build. CMake verifies the downloaded Luau archive against the SHA-256 in [CMakeLists.txt](CMakeLists.txt).

From the repository root, run this in PowerShell.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

The program is `out\Release\veil.exe`. Omit `-Test` to skip the interpreter build and Python tests. Include [Luau's license](LUAU-LICENSE.txt) when distributing the binary.
