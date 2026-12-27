#include "constants.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <utility>

using std::string;
namespace {
void appendWord(string& bytes, std::uint32_t x)
{
    for (int shift = 0; shift < 32; shift += 8)
        bytes += static_cast<char>((x >> shift) & 255);
}

std::uint32_t readWord(const char* bytes)
{
    std::uint32_t word = 0;
    for (int i = 0; i < 4; ++i)
        word |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
    return word;
}

template<typename T>
void shuffle(T& items, std::mt19937_64& random)
{
    for (size_t i = items.size(); i > 1; --i)
        std::swap(items[i - 1], items[random() % i]);
}
} // namespace

Constants::Constants(string poolName, std::mt19937_64& rng) : name(std::move(poolName)), random(rng) {}

// A runtime integrity gate evaluated once, in the decoder's own scope, where the
// standard primitives have already been captured into locals (c,d,e,f,g). Every
// term is exactly zero in a genuine client and in the pinned command-line VM, so
// a clean build decodes byte-for-byte as before. A replaced or behaviour-altered
// primitive, or the presence of a script executor's inspection globals, makes the
// sum non-zero; that sum is folded into the decoder's data pointer and key, so no
// string or number can be recovered under inspection. The checks read globals that
// do not exist outside such tools, so they never fire for ordinary scripts.
string Constants::guardExpression() const
{
    // Nameless behavioural checks on the captured primitives. Each is 0 when the
    // primitive is genuine. Locals defeat constant folding, so they run at load.
    string expr = "local " + guardName + "=(c(\"A\")~=65 and 11 or 0)"
        "+(c(\"\\255\")~=255 and 13 or 0)+(g(\"veilcheck\",2,4)~=\"eil\" and 17 or 0)"
        "+(f({\"x\",\"y\",\"z\"})~=\"xyz\" and 19 or 0)"
        "+(e(\"<I4\",d(\"<I4\",305419896))~=305419896 and 23 or 0)"
        "+(select(\"#\",nil,nil,nil,nil)~=4 and 29 or 0)+(type(c)~=\"function\" and 31 or 0)";
    // Inspection and script-executor globals. Absent (nil) in genuine clients and
    // in the stock interpreter; present only where a tool is reading the script.
    static constexpr const char* probes[] = {
        "getgenv", "getrenv", "getrawmetatable", "setrawmetatable", "hookfunction",
        "hookmetamethod", "newcclosure", "islclosure", "iscclosure", "checkcaller",
        "getscriptbytecode", "getscriptclosure", "decompile", "saveinstance",
        "getnilinstances", "firetouchinterest", "fireclickdetector", "getconnections",
        "setreadonly", "getsenv", "getreg", "getgc", "setclipboard", "identifyexecutor",
    };
    unsigned weight = 37;
    for (const char* probe : probes) {
        expr += "+(";
        expr += probe;
        expr += "~=nil and " + std::to_string(weight) + " or 0)";
        weight += 2;
    }
    expr += ";";
    return expr;
}

string Constants::intern(string record)
{
    auto entry = records.try_emplace(std::move(record), static_cast<std::uint32_t>(records.size())).first;
    // Source cannot contain a raw NUL. These markers never reach the Luau compiler.
    string marker(1, '\0');
    appendWord(marker, static_cast<std::uint32_t>(references.size()));
    references.push_back({entry->second, {}, 0});
    return marker;
}

void Constants::bind(std::string_view tokens, const string& state, std::int32_t label)
{
    for (size_t i = tokens.find('\0'); i != string::npos; i = tokens.find('\0', i + 5)) {
        if (tokens.size() - i < 5)
            throw std::runtime_error("Truncated constant marker");
        auto& ref = references.at(readWord(tokens.data() + i + 1));
        ref.state = state;
        ref.label = label;
    }
}

string Constants::text(std::string_view value)
{
    if (value.size() > 0x3fffffff)
        throw std::runtime_error("String exceeds the constant record size");
    string record;
    appendWord(record, static_cast<std::uint32_t>(value.size()) << 2);
    record.append(value);
    record.resize((record.size() + 3) & ~size_t(3), '\0');
    auto marker = intern(std::move(record));
    references.back().isText = true;
    return marker;
}

bool Constants::cacheText(std::string_view token, const string& cache)
{
    bool used = false;
    for (auto i = token.find('\0'); i != string::npos; i = token.find('\0', i + 5)) {
        if (token.size() - i < 5)
            throw std::runtime_error("Truncated constant marker");
        auto id = readWord(token.data() + i + 1);
        if (references.at(id).isText) {
            loopCaches.emplace(id, cache);
            used = true;
        }
    }
    return used;
}

string Constants::number(double value)
{
    string record;
    if (value >= -2147483648.0 && value <= 2147483647.0 && value == std::floor(value)
        && !(value == 0 && std::signbit(value))) {
        appendWord(record, 1);
        appendWord(record, static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));
    }
    else {
        auto bits = std::bit_cast<std::uint64_t>(value);
        appendWord(record, 2);
        appendWord(record, static_cast<std::uint32_t>(bits));
        appendWord(record, static_cast<std::uint32_t>(bits >> 32));
    }
    return intern(std::move(record));
}

string Constants::unpack(bool tail)
{
    wide = true;
    wideTail |= tail;
    return name + (tail ? ".w" : ".u");
}

string Constants::finish(const string& header, const string& body)
{
    if (records.empty() && !wide) return header + body;

    // A single immutable binding lets Luau share otherwise constant closures.
    string out = header + "local " + name + "={};";
    if (wide)
        out += name + ".u=table.unpack;";
    if (wideTail) {
        out += name + ".p=table.pack;do local u=table.unpack;" + name +
            ".w=function(a,n)local t=a[n+1];a[n+1]=nil;for i=1,t.n do a[n+i]=t[i] end;"
            "return u(a,1,n+t.n) end end;";
    }
    if (records.empty()) return out + body;
    string alphabet;
    for (char c = '#'; c <= 'x'; ++c)
        if (c != '\\') alphabet += c;
    shuffle(alphabet, random);

    std::vector<const string*> order(records.size());
    for (const auto& [record, i] : records)
        order[i] = &record;
    shuffle(order, random);
    std::vector<std::int64_t> slots(records.size());
    // The record reference carries its layout as well as its position. Keep
    // both it and all state-relative offsets within Luau's exact integer range.
    constexpr std::uint64_t layouts = 85 * 79 * 85 * 2;
    const auto salt = random() % 85;
    string data;
    for (auto* record : order) {
        if (data.size() >= (1ULL << 53) / layouts)
            throw std::runtime_error("Constant data exceeds exact address range");
        const auto layout = random() % layouts;
        const auto slot = data.size() * layouts + layout;
        slots.at(records.at(*record)) = static_cast<std::int64_t>(slot);
        auto carry = (layout + salt) % 85;
        const auto factor = 2 + layout / 85 % 79;
        const auto increment = layout / (85 * 79) % 85;
        const bool lowFirst = layout >= layouts / 2;
        for (size_t i = 0; i < record->size(); i += 4) {
            auto word = readWord(record->data() + i);
            unsigned digits[5];
            for (unsigned j = 0; j < 5; ++j) {
                digits[lowFirst ? j : 4 - j] = word % 85;
                word /= 85;
            }
            for (unsigned d : digits) {
                char c = alphabet[(d + carry) % 85];
                data += c;
                carry = (carry * factor + c + increment) % 85;
            }
        }
    }

    // Only data is reconstructed. The original program stays in native Luau source.
    // Bind primitives once, before a script can shadow the library names.
    out += "do local a=\"" + alphabet + "\"";
    out += ";local b=\"" + data + "\";local c,d,e,f,g=string.byte,string.pack,string.unpack,table.concat,string.sub;"
        "local h={};for i=1,85 do h[c(a,i)]=i-1 end;";
    // Fold the anti-inspection guard into the data pointer and the key. It is 0 in
    // a clean environment, so the arithmetic below is unchanged there.
    const string fold = guardName.empty() ? string{} : "+" + guardName;
    if (!guardName.empty())
        out += guardExpression();
    out += "setmetatable(" + name + ",";
    out += "{__index=function(t,k)local p=k//" + std::to_string(layouts)
        + "+1" + fold + ";local l=k%" + std::to_string(layouts) + ";local r=(l+" + std::to_string(salt)
        + fold + ")%85;local y=2+l//85%79;local o=l//6715%85;local s=l>=" + std::to_string(layouts / 2) + ";"
        "local function w()local v=0;local m=1;for j=1,5 do local q=c(b,p);p+=1;local z=(h[q]-r)%85;"
        "if s then v+=z*m;m*=85 else v=v*85+z end;r=(r*y+q+o)%85 end;return v end;"
        "local n=w();local numeric=n==1 or n==2;local x;if n==1 then x=w();if x>=2147483648 then x-=4294967296 end "
        "elseif n==2 then x=e('<d',d('<I4I4',w(),w())) else n/=4;"
        "local u,v={},{};for i=1,n,4 do u[#u+1]=d('<I4',w());"
        "if #u==1024 then v[#v+1]=f(u);u={} end end;v[#v+1]=f(u);x=g(f(v),1,n) end;"
        "if numeric then t[k]=x end;return x end});end;";

    if (!loopCaches.empty()) {
        out += "do local m=setmetatable;local h={__index=function(t,k)local v=" + name +
            "[k];t[k]=v;return v end};" + name + ".c=function()return m({},h)end end;";
    }

    for (size_t i = 0; i < body.size();) {
        auto stop = body.find('\0', i);
        out.append(body, i, stop - i);
        if (stop == string::npos) break;
        if (body.size() - stop < 5)
            throw std::runtime_error("Incomplete constant reference");
        auto id = readWord(body.data() + stop + 1);
        const auto& ref = references.at(id);
        auto displacement = slots.at(ref.record) - ref.label;
        auto cache = loopCaches.find(id);
        out += (cache == loopCaches.end() ? name : cache->second) + "[" + ref.state;
        if (!ref.state.empty() && displacement >= 0) out += '+';
        out += std::to_string(displacement) + "]";
        i = stop + 5;
    }
    return out;
}
