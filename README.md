![Luau Veil makes a checked copy of a Roblox script on your PC](.github/banner.svg)

Luau Veil makes a copy of your Roblox script that is harder to read. Give it one file or a whole folder of scripts. You get ordinary Luau back, with the same file names and folders. Keep working on the originals and use the copies when you share a build.

You need a Windows PC with a 64-bit Intel or AMD processor. Veil runs locally. It reads and compiles the scripts without running them or uploading them.

**Version 1.0.0** has two modes. Both passed the [offline checks](GUIDE.md#what-we-tested) with Luau 0.751. We have not tried this version in a live Roblox game.

**Keep secrets on the server.** Anyone who gets your script can still inspect it and see the values it uses. [Roblox explains what the client can read](https://create.roblox.com/docs/scripting/security/access-control).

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
| Fewer changes at runtime | `.\veil.exe .\hub.luau --compact -o .\light.luau` |

Veil refuses to overwrite a file or folder. For a second run, choose a fresh path with `-o`. For a folder, choose a path outside the source tree. Only `.lua` and `.luau` scripts are included. Both extensions use Roblox's Luau language.

## Which mode to use

**Strong** is the default. It splits strings into pieces, shuffles them and puts them back together when the script starts. It also changes how some decisions and groups of statements are written. The extra work can matter in a loop that runs every frame.

**Compact** keeps the original control flow. Use it for busy loops, large files or scripts close to the compiler's limits. Both modes turn string bytes into escapes, so even a compact copy can be larger than the original.

## What you see while it runs

This is the example with `--seed 42`.

```text
seed 42 strong
hub.luau  1686 -> 3428 bytes, 25 locals, 9 pooled strings, 6 integers, 0 branches, 2 statement groups
```

The first two numbers are the sizes before and after. The remaining numbers tell you how much Veil changed. A zero means that step found nothing it could change.

The [guide](GUIDE.md) covers how the checks work, what can still be recovered, how to handle errors and how to build from source.
