![Lua Script Obfuscator for Roblox Luau on Windows x64](.github/banner.svg)

[**Download for Windows x64**](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip) · [Guide](GUIDE.md) · [Releases](https://github.com/jestermaxdelta/lua-script-obfuscator/releases)

Turn a Roblox script or a folder of modules into a harder-to-read copy. Your originals stay untouched. File names and folder layout stay the same.

Runs locally. No uploads. The tool compiles your scripts without running them.

## First run

![Run obfuscator.exe on hub.luau to create build/hub.luau](.github/how-it-works.svg)

Extract the Windows ZIP, open PowerShell in that folder and try the bundled example.

```powershell
.\obfuscator.exe .\examples\hub.luau
```

Find the copy in `examples\build\hub.luau`. For another run, choose a fresh path with `-o`. Existing files and folders are never overwritten.

| Task | Command |
|---|---|
| One script | `.\obfuscator.exe .\hub.luau` |
| A whole folder | `.\obfuscator.exe .\src -o .\release` |
| Repeat a build | `.\obfuscator.exe .\hub.luau --seed 42 -o .\copy.luau` |
| Keep exported types | `.\obfuscator.exe .\hub.luau --keep-types -o .\typed.luau` |

Both `.lua` and `.luau` files are parsed as Roblox Luau. Keep the output folder outside the input folder.

## Pick a mode

- **Max** is the default. It changes control flow and how the script reads values. It removes types unless you use `--keep-types` or the file uses native compilation.
- **Compact** keeps the original control flow. Try `--compact` for code that runs every frame.
- **Strong** keeps the version 1 behavior. Use `--strong` for older builds.

## What survives?

**12 edits. Zero changed bytes.** We changed seven private field names and five redundant string values one at a time. Across five seeds, all 60 Max builds in 2.2.0 matched their respective baselines byte for byte. Every edit changed the output in 2.1.1.

All nine demo strings were still observable at runtime in both versions. **Keep secrets on the server.** [See the comparison and its limits](GUIDE.md#release-comparison).

[Build from source](GUIDE.md#build-from-source) · [Troubleshooting](GUIDE.md#limits-and-common-problems) · [Offline checks](GUIDE.md#what-we-tested)
