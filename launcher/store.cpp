#include "store.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;

namespace {

std::string Trim(const std::string& s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string Lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool ValidHost(const std::string& h)
{
    if (h.empty() || h.size() > 253) return false;
    return std::all_of(h.begin(), h.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '.' || c == '-' || c == '_';
    });
}

} // namespace

std::optional<SavedServer> ParseAddress(const std::string& text)
{
    const std::string t = Trim(text);
    std::string host = t;
    unsigned long port = 7777;
    const auto colon = t.rfind(':');
    if (colon != std::string::npos) {
        host = t.substr(0, colon);
        const std::string ps = t.substr(colon + 1);
        if (ps.empty() || ps.size() > 5 ||
            !std::all_of(ps.begin(), ps.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
            return std::nullopt;
        port = std::stoul(ps);
    }
    if (!ValidHost(host) || port < 1 || port > 65535) return std::nullopt;
    SavedServer s;
    s.Host = host;
    s.Port = static_cast<std::uint16_t>(port);
    return s;
}

bool WideToAscii(const std::wstring& w, std::string& out)
{
    std::string tmp;
    tmp.reserve(w.size());
    for (const wchar_t c : w) {
        if (c < 1 || c > 127) return false;
        tmp.push_back(static_cast<char>(c));
    }
    out = std::move(tmp);
    return true;
}

std::string FormatAddress(const SavedServer& s) { return s.Host + ":" + std::to_string(s.Port); }

bool SameServer(const SavedServer& a, const SavedServer& b)
{
    return a.Port == b.Port && Lower(a.Host) == Lower(b.Host);
}

std::vector<SavedServer> ParseServerFile(const std::string& contents)
{
    std::vector<SavedServer> out;
    std::istringstream in(contents);
    std::string line;
    while (std::getline(in, line)) {
        const auto tab = line.find('\t');
        auto parsed = ParseAddress(tab == std::string::npos ? line : line.substr(0, tab));
        if (!parsed) continue; // skip malformed lines instead of guessing
        parsed->Favorite = tab != std::string::npos && Trim(line.substr(tab + 1)) == "1";
        const bool dup = std::any_of(out.begin(), out.end(), [&](const SavedServer& s) { return SameServer(s, *parsed); });
        if (!dup) out.push_back(*parsed);
    }
    return out;
}

std::string SerializeServerFile(const std::vector<SavedServer>& servers)
{
    std::string s;
    for (const auto& v : servers) s += FormatAddress(v) + "\t" + (v.Favorite ? "1" : "0") + "\n";
    return s;
}

bool LoadTextFile(const fs::path& path, std::string& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool SaveTextFile(const fs::path& path, const std::string& contents)
{
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    return !ec;
}

namespace {
constexpr std::size_t kNickMin = 3;
constexpr std::size_t kNickMax = 20;
const wchar_t* const kNickPunctuation = L"_[]$=()@.";
} // namespace

std::string CheckNickname(const std::wstring& nick)
{
    if (nick.empty()) return "Enter a nickname (3 to 20 characters)";
    if (nick.size() < kNickMin) return "Nickname is too short (minimum 3 characters)";
    if (nick.size() > kNickMax) return "Nickname is too long (maximum 20 characters)";
    const std::wstring punct = kNickPunctuation;
    for (std::size_t i = 0; i < nick.size(); ++i) {
        const wchar_t c = nick[i];
        const bool ok = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                        punct.find(c) != std::wstring::npos;
        if (ok) continue;
        char buf[112];
        if (c == L' ')
            std::snprintf(buf, sizeof(buf), "Nickname contains a space at position %zu", i + 1);
        else
            std::snprintf(buf, sizeof(buf), "Nickname has an invalid character (U+%04X) at position %zu",
                          static_cast<unsigned>(c), i + 1);
        return buf;
    }
    return {};
}
