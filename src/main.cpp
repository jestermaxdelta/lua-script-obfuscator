#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "transform.h"
#include <algorithm>
#include <charconv>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {
constexpr auto usage = R"(Lua Script Obfuscator 2.2.1  |  Luau 0.751
obfuscator.exe INPUT [-o OUTPUT] [--seed UINT64] [--max | --strong | --compact] [--keep-types]
INPUT is one Luau .lua or .luau file, or a directory of scripts.
Default output is build/NAME next to the input. Choose a fresh destination.
--max (default) transforms control flow, field accesses and literal data.
--keep-types retains type declarations and annotations in Max output.
--strong retains the v1 layout for scripts that require it.
--compact uses only the bytecode-compared source transformations.
The tool compiles input scripts locally without running them.
)";

std::uint64_t randomSeed()
{
    std::random_device device;
    return (std::uint64_t(device()) << 32) | device();
}

std::uint64_t parseSeed(const fs::path& value)
{
    auto str = value.string();
    std::uint64_t number = 0;
    auto end = str.data() + str.size();
    auto r = std::from_chars(str.data(), end, number);
    if (r.ec != std::errc{} || r.ptr != end)
        throw std::runtime_error("Expected an unsigned 64-bit decimal seed");
    return number;
}

bool script(const fs::path& path)
{
    auto ext = path.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return std::towlower(c); });
    return ext == L".lua" || ext == L".luau";
}

std::string readSource(const fs::path& path)
{
    auto length = fs::file_size(path);
    if (length > 16 * 1024 * 1024)
        throw std::runtime_error("Input exceeds 16 MiB per script");
    std::ifstream in(path, std::ios::binary);
    std::string source(static_cast<size_t>(length), 0);
    if (!in.read(source.data(), static_cast<std::streamsize>(length)) || in.peek() != EOF)
        throw std::runtime_error("Read failed or input changed length");
    if (source.starts_with("\xef\xbb\xbf"))
        source.erase(0, 3);
    if (source.find('\0') != std::string::npos)
        throw std::runtime_error("NUL in source. Use UTF-8 text and escape binary bytes");
    return source;
}

void writeSource(const fs::path& path, const std::string& data)
{
    fs::create_directories(path.parent_path());
    if (fs::exists(path))
        throw std::runtime_error("Duplicate output path");
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out)
        throw std::runtime_error("Output write failed");
}

struct Staging {
    fs::path root;
    explicit Staging(const fs::path& parent) : root(parent / (L".veil-" + std::to_wstring(randomSeed())))
    {
        fs::create_directories(parent);
        if (!fs::create_directory(root))
            throw std::runtime_error("Temporary directory already exists");
    }
    ~Staging()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

int run(int argc, wchar_t** argv)
{
    fs::path input, output;
    VeilMode mode = VeilMode::Max;
    bool choseMode = false;
    bool keepTypes = false;
    auto seed = randomSeed();
    for (int i = 1; i < argc; ++i) {
        std::wstring_view arg = argv[i];
        if (arg == L"--help" || arg == L"-h") {
            std::cout << usage;
            return 0;
        }
        if (arg == L"--max" || arg == L"--compact" || arg == L"--strong") {
            if (choseMode)
                throw std::runtime_error("Choose one mode");
            mode = arg == L"--compact" ? VeilMode::Compact : arg == L"--strong" ? VeilMode::Strong : VeilMode::Max;
            choseMode = true;
        }
        else if (arg == L"--keep-types")
            keepTypes = true;
        else if (arg == L"--seed" && i + 1 < argc)
            seed = parseSeed(argv[++i]);
        else if (arg == L"-o" && i + 1 < argc)
            output = argv[++i];
        else if (arg.starts_with(L"-") || !input.empty())
            throw std::runtime_error(usage);
        else
            input = argv[i];
    }
    if (keepTypes && mode != VeilMode::Max)
        throw std::runtime_error("--keep-types is only needed with --max");
    if (input.empty())
        throw std::runtime_error(usage);
    input = fs::canonical(input);
    bool folder = fs::is_directory(input);
    if (output.empty())
        output = input.parent_path() / "build" / input.filename();
    output = fs::weakly_canonical(fs::absolute(output));
    if (output.filename().empty())
        output = output.parent_path();
    if (fs::exists(output))
        throw std::runtime_error("Destination exists. Choose a fresh -o path");
    if (folder) {
        for (auto p = output.parent_path(); !p.empty(); p = p.parent_path()) {
            if (fs::exists(p) && fs::equivalent(input, p))
                throw std::runtime_error("Choose a destination outside the source directory");
            if (p == p.root_path())
                break;
        }
    }
    std::vector<fs::path> files;
    if (folder) {
        for (auto& entry : fs::recursive_directory_iterator(input)) {
            auto attr = GetFileAttributesW(entry.path().c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
                throw std::runtime_error("Remove symlinks and junctions from the source tree first");
            if (entry.is_regular_file() && script(entry.path()))
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
    }
    else if (fs::is_regular_file(input) && script(input))
        files.push_back(input);
    if (files.empty())
        throw std::runtime_error("No .lua or .luau scripts found");

    initializeLuau();
    Staging staging(output.parent_path());
    auto staged = staging.root / L"result";
    std::cout << "seed " << seed << (mode == VeilMode::Max ? " max" : mode == VeilMode::Compact ? " compact" : " strong") << "\n";
    for (const auto& file : files) {
        auto relative = folder ? file.lexically_relative(input) : file.filename();
        auto fileSeed = seed;
        if (folder)
            for (auto c : relative.generic_u8string())
                fileSeed = (fileSeed ^ c) * 1099511628211ULL;
        try {
            auto source = readSource(file);
            auto result = transform(source, fileSeed, mode, keepTypes);
            writeSource(folder ? staged / relative : staged, result.source);
            std::wcout << relative.wstring() << L"  ";
            std::cout << source.size() << " -> " << result.source.size() << " bytes, "
                      << result.bindings << " locals, " << result.strings << " pooled strings, "
                      << result.numbers << " numbers, " << result.branches << " branches, "
                      << result.groups << " statement groups";
            if (mode == VeilMode::Max)
                std::cout << ", " << result.states << " states, " << result.fields << " field references, "
                          << result.typeEdits << " type edits" << (result.nativeTypes ? " (native types retained)" : "")
                          << ", " << result.privateKeys << (result.privateKeys == 1 ? " private key, " : " private keys, ")
                          << result.removedStrings << (result.removedStrings == 1 ? " removed string literal, " : " removed string literals, ")
                          << result.receivers << (result.receivers == 1 ? " renamed receiver, " : " renamed receivers, ")
                          << result.templates << (result.templates == 1 ? " format template" : " format templates");
            std::cout << "\n";
        }
        catch (...) {
            std::wcerr << file.wstring() << L"\n";
            throw;
        }
    }
    // MoveFileW refuses an existing destination even if one appeared during the build.
    if (!MoveFileW(staged.c_str(), output.c_str()))
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Publish output");
    std::wcout << L"Wrote " << files.size() << L" script(s) to " << output.wstring() << L"\n";
    return 0;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    try {
        return run(argc, argv);
    }
    catch (const std::exception& error) {
        std::cerr << "obfuscator: " << error.what() << "\n";
        return 1;
    }
}
