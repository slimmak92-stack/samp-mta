#include "plugins.hpp"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace {

// Names (see the provenance note in plugins.hpp).
const char* const kMoonAsi = "moonloader.asi";
const char* const kMoonDir = "moonloader";
const char* const kModAsi = "modloader.asi";
const char* const kModDir = "modloader";
// DLL names an ASI loader is commonly renamed to. A name match alone is not enough: some of these are also
// used by graphics wrappers, so the file contents are checked too.
const char* const kProxyDlls[] = { "dinput8.dll", "vorbisfile.dll", "d3d9.dll", "dsound.dll", "ddraw.dll", "winmm.dll",
                                   "wininet.dll", "msacm32.dll" };
constexpr std::uintmax_t kMaxLoaderBytes = 16u * 1024u * 1024u; // refuse to read absurdly large "proxy" files

std::string LowerAscii(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::uint16_t U16(const std::vector<std::uint8_t>& b, std::size_t at) { return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8)); }
std::uint32_t U32(const std::vector<std::uint8_t>& b, std::size_t at)
{
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

bool LoaderCheckFile(const fs::path& p)
{
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec || size == 0 || size > kMaxLoaderBytes) return false;
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return LooksLikeAsiLoader(bytes);
}

} // namespace

bool EqualsNoCase(const std::string& a, const std::string& b) { return a.size() == b.size() && LowerAscii(a) == LowerAscii(b); }

PluginInventory ClassifyEntries(const std::vector<DirEntryInfo>& entries, const fs::path& gameDir,
                                bool (*loaderCheck)(const fs::path&))
{
    PluginInventory inv;
    for (const auto& e : entries) {
        const std::string n = LowerAscii(e.Name);
        if (e.IsDir) {
            if (n == kMoonDir) inv.MoonDir = true;
            else if (n == kModDir) inv.ModDir = true;
            continue;
        }
        if (n == kMoonAsi) inv.MoonAsi = gameDir / e.Name;
        else if (n == kModAsi) inv.ModAsi = gameDir / e.Name;
        else if (inv.AsiLoaderDll.empty() &&
                 std::any_of(std::begin(kProxyDlls), std::end(kProxyDlls), [&](const char* d) { return n == d; })) {
            if (!loaderCheck || loaderCheck(gameDir / e.Name)) inv.AsiLoaderDll = e.Name;
            else if (inv.RejectedProxyDll.empty()) inv.RejectedProxyDll = e.Name;
        }
    }
    return inv;
}

PluginInventory ScanGameDir(const fs::path& gameDir)
{
    std::vector<DirEntryInfo> entries;
    std::error_code ec;
    for (fs::directory_iterator it(gameDir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const bool dir = it->is_directory(e2);
        if (e2) continue;
        entries.push_back({ it->path().filename().string(), dir }); // a non-ASCII name cannot match any wanted name anyway
    }
    PluginInventory inv = ClassifyEntries(entries, gameDir, &LoaderCheckFile);

    auto endsWithNoCase = [](const std::wstring& s, const std::wstring& suffix) {
        if (s.size() < suffix.size()) return false;
        const size_t off = s.size() - suffix.size();
        for (size_t i = 0; i < suffix.size(); ++i) {
            if (std::towlower(s[off + i]) != std::towlower(suffix[i])) return false;
        }
        return true;
    };

    if (inv.MoonDir) {
        auto scanMoon = [&](const fs::path& dir, bool enabled) {
            std::error_code mec;
            for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, mec), end; !mec && it != end; it.increment(mec)) {
                if (it->is_directory(mec)) continue;
                std::wstring fn = it->path().filename().wstring();
                if (endsWithNoCase(fn, L".lua.disabled") || endsWithNoCase(fn, L".luac.disabled")) {
                    inv.MoonFiles.push_back({ fn.substr(0, fn.size() - 9), it->path(), false });
                } else if (endsWithNoCase(fn, L".lua") || endsWithNoCase(fn, L".luac")) {
                    inv.MoonFiles.push_back({ fn, it->path(), enabled });
                }
            }
        };
        scanMoon(gameDir / "moonloader", true);
        scanMoon(gameDir / "moonloader_disabled", false);
        std::sort(inv.MoonFiles.begin(), inv.MoonFiles.end(), [](const PluginFileItem& a, const PluginFileItem& b) { return a.Name < b.Name; });
    }

    if (inv.ModDir) {
        auto scanMod = [&](const fs::path& dir, bool enabled) {
            std::error_code mec;
            for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, mec), end; !mec && it != end; it.increment(mec)) {
                std::wstring fn = it->path().filename().wstring();
                if (fn == L"." || fn == L".." || fn == L".data" || fn == L".profiles" || endsWithNoCase(fn, L".log") || endsWithNoCase(fn, L".ini")) continue;
                if (endsWithNoCase(fn, L".disabled")) {
                    inv.ModFiles.push_back({ fn.substr(0, fn.size() - 9), it->path(), false });
                } else {
                    inv.ModFiles.push_back({ fn, it->path(), enabled });
                }
            }
        };
        scanMod(gameDir / "modloader", true);
        scanMod(gameDir / "modloader_disabled", false);
        std::sort(inv.ModFiles.begin(), inv.ModFiles.end(), [](const PluginFileItem& a, const PluginFileItem& b) { return a.Name < b.Name; });
    }

    return inv;
}

bool TogglePluginFile(const PluginFileItem& item)
{
    std::error_code ec;
    const fs::path parent = item.Path.parent_path();
    const std::wstring parentName = parent.filename().wstring();
    const fs::path gameDir = parent.parent_path();
    const bool isMoon = (parentName == L"moonloader" || parentName == L"moonloader_disabled");
    const fs::path activeDir = gameDir / (isMoon ? L"moonloader" : L"modloader");
    const fs::path disabledDir = gameDir / (isMoon ? L"moonloader_disabled" : L"modloader_disabled");

    fs::path target;
    if (item.Enabled) {
        fs::create_directories(disabledDir, ec);
        target = disabledDir / item.Path.filename();
    } else {
        fs::create_directories(activeDir, ec);
        std::wstring fn = item.Path.filename().wstring();
        if (fn.size() > 9 && fn.substr(fn.size() - 9) == L".disabled") fn = fn.substr(0, fn.size() - 9);
        target = activeDir / fn;
    }
    fs::rename(item.Path, target, ec);
    return !ec;
}

bool LooksLikeAsiLoader(const std::vector<std::uint8_t>& b)
{
    static const std::uint8_t ascii[] = { '.', 'a', 's', 'i' };
    static const std::uint8_t wide[] = { '.', 0, 'a', 0, 's', 0, 'i', 0 };
    const auto ci = [](std::uint8_t x, std::uint8_t y) { return std::tolower(x) == std::tolower(y); };
    return std::search(b.begin(), b.end(), std::begin(ascii), std::end(ascii), ci) != b.end() ||
           std::search(b.begin(), b.end(), std::begin(wide), std::end(wide), ci) != b.end();
}

std::string CheckPe32Dll(const std::vector<std::uint8_t>& h)
{
    if (h.size() < 0x40 || h[0] != 'M' || h[1] != 'Z') return "not a Windows executable file";
    const std::uint32_t pe = U32(h, 0x3C);
    if (pe > h.size() || h.size() - pe < 28) return "PE header not found";
    if (h[pe] != 'P' || h[pe + 1] != 'E' || h[pe + 2] != 0 || h[pe + 3] != 0) return "PE signature missing";
    if (U16(h, pe + 4) != 0x014C) return "not a 32-bit (x86) module";
    if ((U16(h, pe + 22) & 0x2000) == 0) return "not a DLL";
    if (U16(h, pe + 24) != 0x010B) return "not a PE32 image";
    return {};
}

std::string ValidateDllFile(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return "cannot be opened";
    std::vector<std::uint8_t> head(4096);
    f.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(f.gcount()));
    return CheckPe32Dll(head);
}

InjectPlan PlanAsiInjection(const PluginInventory& inv, const PluginOptions& opt)
{
    InjectPlan plan;
    if (opt.Mode == LoadMode::Off) {
        plan.Notes.push_back("plugins: launcher injection is off");
        return plan;
    }
    if (opt.Mode == LoadMode::Auto && !inv.AsiLoaderDll.empty()) {
        plan.Notes.push_back("plugins: " + inv.AsiLoaderDll + " is an ASI loader, it loads the plugins; the launcher injects none");
        return plan;
    }
    if (opt.Mode == LoadMode::Auto)
        plan.Notes.push_back(inv.RejectedProxyDll.empty() ? "plugins: no ASI loader found, the launcher injects the plugins"
                                                          : "plugins: " + inv.RejectedProxyDll + " does not look like an ASI loader, the launcher injects the plugins");
    const struct { bool On; const fs::path& Path; const char* Name; } wanted[] = {
        { opt.MoonLoader, inv.MoonAsi, kMoonAsi }, { opt.ModLoader, inv.ModAsi, kModAsi } };
    for (const auto& w : wanted) {
        if (!w.On) {
            plan.Notes.push_back(std::string("plugins: ") + w.Name + " disabled in the launcher");
        } else if (w.Path.empty()) {
            plan.Notes.push_back(std::string("plugins: ") + w.Name + " enabled but not found in the game folder");
        } else {
            plan.Asi.push_back(w.Path);
            plan.Notes.push_back(std::string("plugins: injecting ") + w.Name);
        }
    }
    return plan;
}

const char* LoadModeName(LoadMode m)
{
    return m == LoadMode::Inject ? "inject" : m == LoadMode::Off ? "off" : "auto";
}

LoadMode ParseLoadMode(const std::string& s, LoadMode fallback)
{
    const std::string v = LowerAscii(s);
    if (v == "auto") return LoadMode::Auto;
    if (v == "inject") return LoadMode::Inject;
    if (v == "off") return LoadMode::Off;
    return fallback;
}
