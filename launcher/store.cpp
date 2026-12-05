#include "store.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>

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
