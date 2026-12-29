# Lua Script Obfuscator

Turns a Roblox Luau script, or a folder of them, into a copy that does the same job but is hard to read. It runs offline on your Windows PC and leaves your originals alone.

**It slows people down. It does not make a script secret.** Anyone who has the copy can run it and watch the values it uses. Keep passwords, keys and trust checks in [server scripts](https://create.roblox.com/docs/scripting/security/client-server-boundary).

**[Download for Windows x64](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip)** · [Guide](GUIDE.md) · [All releases](https://github.com/jestermaxdelta/lua-script-obfuscator/releases)

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/hero-dark.svg">
    <img src=".github/hero-light.svg" width="560" alt="Before: greet.luau, five readable lines that print a welcome message, 109 bytes. After: the start of the 1,731-byte copy, a dense run of scrambled names and encoded text.">
  </picture><br>
  <sub>A real run in the default mode with <code>--seed 42</code>. Both versions print the same line.</sub>
</p>

## Set it up

You need 64-bit Windows. There is nothing to install.

1. **[Download the ZIP](https://github.com/jestermaxdelta/lua-script-obfuscator/releases/latest/download/lua-script-obfuscator-windows-x64.zip)**, right-click it and choose **Extract All**.
2. **Open PowerShell there.** In the extracted folder, type `powershell` in File Explorer's address bar and press Enter.
3. **Try the bundled example.** The program is unsigned, so Windows may show a warning.

   ```powershell
   .\obfuscator.exe .\examples\hub.luau
   ```

   The last line starts with `Wrote 1 script(s) to`. Your copy is `examples\build\hub.luau`.
4. **Run it on your own script** with `.\obfuscator.exe .\MyScript.luau`. The copy goes into a `build` folder next to the original, under the same name.
5. **Test the copy in a private Roblox place** before you share it. The project's own tests use the standalone Luau interpreter, not a live game.

## Everyday use

| To | Do this |
|---|---|
| Choose where the copy goes | `.\obfuscator.exe .\MyScript.luau -o .\copy.luau` |
| Do a whole folder | `.\obfuscator.exe .\src -o .\release` |
| Get the same copy every time | Add `--seed 42`, or any other whole number from 0 up |
| Keep exported types | Add `--keep-types` |

A folder build copies only `.lua` and `.luau` files. Its output must go outside the source folder.

## Choose a mode

- **Max** is the default and hides the most. It encodes strings and numbers and breaks up the order of the code. `hub.luau` grows from 1.5 to 7.0 KB.
- **Strong** (`--strong`) splits strings into shuffled pieces and disguises some numbers and branches. The same file becomes 2.1 KB.
- **Compact** (`--compact`) renames local variables and escapes strings. The file stays at 1.5 KB.

Max also runs slower. In v2.2.1, 100,000 calls to a small function took 53 ms, against 6 ms for the original and for the other two modes. Use `--compact` for code that runs every frame.

## When something goes wrong

- **`Destination exists`**: the tool never overwrites. Delete the old copy or pick a new path with `-o`.
- **`obfuscator: 2:11 Expected ...`**: your script has a syntax error, here on line 2, column 11.
- **A large script fails in Max or Strong**: try `--compact`.
- **Errors point to the wrong line**: line numbers change in the copy. Repeat the problem in your original.

The [guide](GUIDE.md) explains what each mode changes, what a reader can still recover and how to [build from source](GUIDE.md#build-from-source). The parser and compiler come from [Luau](https://github.com/luau-lang/luau), under [its own license](LUAU-LICENSE.txt).
