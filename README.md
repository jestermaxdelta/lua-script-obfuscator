# Lua Script Obfuscator

Rewrite a Roblox Luau script, or a whole folder of modules, into a copy that runs the same but is hard to read. It runs on your own Windows PC, compiles your scripts to check them without running them, and never sends them anywhere. Your originals stay untouched, and file names and folder layout stay the same.

[**Download for Windows x64**](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip) · [Guide](GUIDE.md) · [Releases](https://github.com/jestermaxdelta/lua-script-obfuscator/releases)

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/hero-dark.svg">
    <img width="820" alt="A five-line script, greet.luau at 109 bytes, becomes 1,731 bytes of encoded data and a runtime decoder after obfuscator.exe --max. Same result, about 16 times larger, still not secret." src=".github/hero-light.svg">
  </picture>
</p>

It will not make your script secret. The copy carries its own decoder, and a running game can still read every value it produces. See [what a reader can recover](#what-it-does-not-do).

## Three modes

Every mode keeps your global names and `require` paths, and checks its own work by compiling the result before saving it. More scrambling means a larger file and a slower script, so pick the lightest mode that hides what you need to hide.

| Mode | Flag | What it changes | Output |
|---|---|---|---:|
| **Max** | default | Control flow, value reads, field access. Drops types unless `--keep-types`. | 6,995 B |
| **Strong** | `--strong` | Strings split across two shuffled tables; some number and branch rewrites. | 2,117 B |
| **Compact** | `--compact` | Renames locals and escapes strings. Keeps control flow and bytecode. | 1,498 B |

Output is the size of the bundled `examples/hub.luau` (1,513 bytes) built with `--seed 42`. Both `.lua` and `.luau` files are read as Roblox Luau.

## Set it up

You need a 64-bit Windows PC. The download is a 502 KB ZIP with no installer.

1. **[Download the ZIP](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip)**, right-click it, choose **Extract All**, and put the folder somewhere it can stay.
2. **Open a PowerShell window in that folder.** One way: open the folder in File Explorer, type `powershell` in the address bar, and press Enter.
3. **Run it on the bundled example:**

   ```powershell
   .\obfuscator.exe .\examples\hub.luau
   ```

   You should see a line like `seed 12345 max`, a line of counts for the file, and `Wrote 1 script(s) to ...\examples\build\hub.luau`.
4. **Open `examples\build\hub.luau`** to read the copy.

![obfuscator.exe reads hub.luau and writes build/hub.luau next to it](.github/how-it-works.svg)

The copy goes to `build\NAME` next to the input unless you choose a path with `-o`. Existing files and folders are never overwritten, so each run needs a fresh destination.

## Everyday use

| Task | Command |
|---|---|
| One script | `.\obfuscator.exe .\MyScript.luau` |
| A whole folder | `.\obfuscator.exe .\src -o .\release` |
| Choose the output path | `.\obfuscator.exe .\MyScript.luau -o .\out\MyScript.luau` |
| Repeat a build exactly | `.\obfuscator.exe .\MyScript.luau --seed 42 -o .\copy.luau` |
| Keep exported types | `.\obfuscator.exe .\MyScript.luau --keep-types -o .\typed.luau` |

A seed from `0` to `18446744073709551615` sets the layout. The same version, source, mode, and seed give the same bytes every time; leave the seed out and the tool picks a random one. For a folder, give the common parent of your modules and keep the output folder outside it. Copy any non-script assets yourself. Run `.\obfuscator.exe --help` for the full list.

## How big, how slow

I measured these on the v2.2.1 release on one Windows PC, Max mode, seed 42.

- **Size.** The five-line `greet.luau` above went from 109 to 1,731 bytes, about 16 times larger. The 55-line `examples/hub.luau` went from 1,513 to 6,995 bytes, about 4.6 times larger. Every Max copy carries about 1 KB of decoder and encoded data at the top, so small scripts grow the most and larger ones spread that cost out.
- **Speed.** Obfuscating the 1,513-byte, 55-line `examples/hub.luau` took a median of 83 ms across nine runs (fastest 33 ms, slowest 164 ms). Most of that is process start and compiling the result to check it. This is build time on your PC, not how long the script takes to run in a game.

Obfuscation also slows the script itself. The project's own measurement: 100,000 calls to a small function took about 6 ms before and 65 ms in Max, roughly ten times slower ([details and method](GUIDE.md#what-we-tested)). Time your busiest callbacks before and after, and try `--compact` for code that runs every frame.

## What it does not do

Obfuscation makes a script harder to read and slower to run. It is not encryption and gives no access control.

- **The decoder ships inside the file.** A reader can run the copy, print the values it builds, and recover your strings. In the project's tests, every demo string was still visible while the script ran ([what a reader can recover](GUIDE.md#what-a-reader-can-recover)).
- **Keep secrets on the server.** Anything a client can run, a player can inspect. Put passwords, keys, and trust decisions in server-only scripts and validate at the [client-server boundary](https://create.roblox.com/docs/scripting/security/client-server-boundary). See [Roblox access control](https://create.roblox.com/docs/scripting/security/access-control).
- **A copy can behave differently.** Line numbers, stack traces, and type inference can change. Test the copy in the same place as your original before you ship it.

### When something goes wrong

| What happened | What to do |
|---|---|
| `Destination exists` | Pick a fresh path with `-o`. The tool never overwrites or merges output. |
| `Unexpected syntax` | Check the reported line and column. Input must be Luau text under 16 MiB, with no raw NUL bytes or bytecode. |
| A large script fails in Max or Strong | Try `--compact`. Max adds locals and upvalues that can hit [Luau limits](https://luau.org/compatibility/). |
| The copy runs slower than you want | Time the slow callbacks and try `--compact` for those modules. |
| A typed project reports new warnings | Build with `--keep-types` to keep exported interfaces. |

More in the [guide](GUIDE.md#limits-and-common-problems).

## Build from source

You need Visual Studio 2022 Build Tools with the C++ workload, the Windows SDK, and CMake 3.24 or newer. The first build downloads the pinned Luau source and checks it against a SHA-256 in [CMakeLists.txt](CMakeLists.txt).

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

The result is `out\Release\obfuscator.exe`. Add `-Test` to run the offline test suite from a full Git clone. Full steps are in the [guide](GUIDE.md#build-from-source).

This tool bundles the [Luau](https://github.com/luau-lang/luau) parser and compiler; include [its license](LUAU-LICENSE.txt) when you distribute the program.
