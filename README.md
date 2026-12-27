![Luau Veil makes a checked copy of a Roblox script on your PC](.github/banner.svg)

Luau Veil makes a copy of your Roblox script that is harder to read. Give it one file or a whole folder of scripts. You get ordinary Luau back, with the same file names and folders. Keep working on the originals and use the copies when you share a build.

You need a Windows PC with a 64-bit Intel or AMD processor. Veil runs locally. It reads and compiles the scripts without running them or uploading them.

**Version 2.2.0** adds source changes to Max. Veil replaces eligible private table keys with numbers, removes strings it can resolve during the build and renames method receivers. The [offline checks](GUIDE.md#what-we-tested) use Luau 0.751. A live Roblox check is still needed.

**Keep secrets on the server.** Anyone who gets your script can still inspect it and see the values it uses. [Roblox explains what the client can read](https://create.roblox.com/docs/scripting/security/access-control).

## What survived the build?

**12 edits. Zero changed bytes.** In Max 2.2.0, we changed seven private field names and five redundant string values one at a time. Every copy matched its unedited build byte for byte across five seeds. In 2.1.1, all 12 edits changed the output.

| Test | 2.1.1 | 2.2.0 |
|---|---:|---:|
| Private field edits that left identical output | 0 of 7 | **7 of 7** |
| Redundant string edits that left identical output | 0 of 5 | **5 of 5** |
| Original demo strings observed during execution | 9 of 9 | 9 of 9 |

These results apply to the two test scripts. [See exactly what we changed and rerun the comparison.](GUIDE.md#release-comparison)

## What it is good for

- **Share a script.** Leave out your comments and replace local names, including names used inside callbacks.
- **Build a hub.** Process the modules together. The output keeps their relative paths, public fields and method names.
- **Repeat a build.** Save the seed printed at the start. It is the number Veil uses to make its choices.

## Use it in three steps

![Start with hub.luau, run veil.exe and find the copy in build](.github/how-it-works.svg)

1. **Download [Luau Veil for Windows](https://github.com/jestermaxdelta/luau-veil/releases/latest/download/luau-veil-windows-x64.zip).** Extract the ZIP. Open the folder with `veil.exe`.
2. **Try the example.** Open PowerShell in that folder and run the command below. It makes `examples\build\hub.luau`.
3. **Check the copy.** Try the same buttons and callbacks you use in the original. Keep the original file for fixes.

```powershell
.\veil.exe .\examples\hub.luau
```

For your own project, put `veil.exe` beside your script or the folder that contains your modules. Run one of these commands.

| When you want | Run |
|---|---|
| One copy in `build\hub.luau` | `.\veil.exe .\hub.luau` |
| A whole folder in `release` | `.\veil.exe .\src -o .\release` |
| A repeatable build | `.\veil.exe .\hub.luau --seed 42 -o .\copy.luau` |
| Keep type declarations in Max | `.\veil.exe .\hub.luau --keep-types -o .\typed.luau` |
| The same mode as version 1 | `.\veil.exe .\hub.luau --strong -o .\v1.luau` |
| Fewer changes at runtime | `.\veil.exe .\hub.luau --compact -o .\light.luau` |

Veil refuses to overwrite a file or folder. For a second run, choose a fresh path with `-o`. For a folder, choose a path outside the source tree. Only `.lua` and `.luau` scripts are included. Both extensions use Roblox's Luau language.

## Which mode to use

**Max** packs text, numbers and many field names together. A script reads values when needed. A loop can reuse strings until it exits. In parts of the script, the current step also determines where to find a value. The extra work can slow down code that runs every frame.

Max removes type declarations and annotations by default, including exported types. Use `--keep-types` when another module needs the type names. Files with `@native` or `--!native` retain their types automatically.

**Strong** keeps the version 1 behavior. It splits strings into pieces and reassembles them at startup. It changes shorter groups of statements. Use `--strong` to keep that behavior when upgrading.

**Compact** keeps the original control flow. Use it for busy loops, large files or scripts close to the compiler's limits. A compact copy can still be larger than the original.

## What you see while it runs

This is the example with `--seed 42`.

```text
seed 42 max
hub.luau  1513 -> 6995 bytes, 25 locals, 6 pooled strings, 4 numbers, 0 branches, 7 statement groups, 31 states, 7 field references, 13 type edits, 0 private keys, 0 removed string literals, 1 renamed receiver, 2 format templates
```

The first two numbers on the file line are the sizes before and after. In this example Veil split seven groups of statements into 31 steps, called states. It also removed 13 pieces of type syntax, renamed the button method?s receiver and converted two interpolations into format calls. The button is returned to callers, so Veil keeps its public field names. These counts describe the changes. They cannot tell you how long it would take someone to understand the script.

The [guide](GUIDE.md) covers how the checks work, what can still be recovered, how to handle errors and how to build from source.
