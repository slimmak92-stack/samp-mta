// Checks for the pure plugin logic, WideToAscii and the PE check. The file names tested are the ones ASSUMED in
// plugins.hpp, so these tests prove the code matches that assumption, not that your install uses those names.
// Build: g++ -std=c++20 -I launcher tests/plugin_tests.cpp launcher/plugins.cpp launcher/store.cpp -o plugin_tests
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "plugins.hpp"
#include "store.hpp"

namespace fs = std::filesystem;
static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_failed; } } while (0)

static bool AlwaysLoader(const fs::path&) { return true; }
static bool NeverLoader(const fs::path&) { return false; }

static std::vector<std::uint8_t> FakePe(std::uint16_t machine, std::uint16_t characteristics, std::uint16_t optMagic)
{
    std::vector<std::uint8_t> b(0x200, 0);
    b[0] = 'M'; b[1] = 'Z';
    b[0x3C] = 0x80;
    b[0x80] = 'P'; b[0x81] = 'E';
    b[0x84] = machine & 0xFF; b[0x85] = machine >> 8;
    b[0x80 + 22] = characteristics & 0xFF; b[0x80 + 23] = characteristics >> 8;
    b[0x80 + 24] = optMagic & 0xFF; b[0x80 + 25] = optMagic >> 8;
    return b;
}

int main()
{
    // ---- WideToAscii
    std::string out = "keep";
    CHECK(WideToAscii(L"play.example.com", out) && out == "play.example.com");
    CHECK(!WideToAscii(L"host\u0141", out) && out == "play.example.com"); // U+0141 would narrow to 'A'
    CHECK(!WideToAscii(std::wstring(L"a\0b", 3), out));
    CHECK(WideToAscii(L"", out) && out.empty());

    // ---- classification (case-insensitive, files vs folders)
    const fs::path dir = "game";
    std::vector<DirEntryInfo> e = { { "gta_sa.exe", false }, { "MoonLoader.asi", false }, { "MODLOADER", true },
                                    { "ModLoader.ASI", false }, { "moonloader", true }, { "vorbisFile.dll", false } };
    auto inv = ClassifyEntries(e, dir, &AlwaysLoader);
    CHECK(inv.MoonAsi == dir / "MoonLoader.asi" && inv.ModAsi == dir / "ModLoader.ASI");
    CHECK(inv.MoonDir && inv.ModDir && inv.AsiLoaderDll == "vorbisFile.dll" && inv.RejectedProxyDll.empty());
    inv = ClassifyEntries(e, dir, &NeverLoader);
    CHECK(inv.AsiLoaderDll.empty() && inv.RejectedProxyDll == "vorbisFile.dll");
    inv = ClassifyEntries({ { "moonloader.asi", true } }, dir, nullptr); // a folder named like the file is not the file
    CHECK(inv.MoonAsi.empty() && !inv.MoonDir);
    CHECK(ClassifyEntries({}, dir, nullptr).MoonAsi.empty());

    // ---- loader heuristic
    const std::string a = "xx .ASI yy", w = std::string(".\0a\0s\0i\0", 8);
    CHECK(LooksLikeAsiLoader(std::vector<std::uint8_t>(a.begin(), a.end())));
    CHECK(LooksLikeAsiLoader(std::vector<std::uint8_t>(w.begin(), w.end())));
    const std::string n = "d3d9 wrapper without the marker";
    CHECK(!LooksLikeAsiLoader(std::vector<std::uint8_t>(n.begin(), n.end())));
    CHECK(!LooksLikeAsiLoader({}));

    // ---- PE check
    CHECK(CheckPe32Dll(FakePe(0x014C, 0x2102, 0x010B)).empty());
    CHECK(!CheckPe32Dll(FakePe(0x8664, 0x2022, 0x020B)).empty()); // x64 DLL
    CHECK(!CheckPe32Dll(FakePe(0x014C, 0x0102, 0x010B)).empty()); // exe, not a DLL
    CHECK(!CheckPe32Dll(FakePe(0x014C, 0x2102, 0x020B)).empty()); // wrong optional header magic
    CHECK(!CheckPe32Dll({ 'M', 'Z' }).empty());
    auto bad = FakePe(0x014C, 0x2102, 0x010B); bad[0x3C] = 0xFF; bad[0x3D] = 0xFF; // e_lfanew beyond the buffer
    CHECK(!CheckPe32Dll(bad).empty());
    bad = FakePe(0x014C, 0x2102, 0x010B); bad[0] = 'Z';
    CHECK(!CheckPe32Dll(bad).empty());

    // ---- policy
    PluginInventory full;
    full.MoonAsi = dir / "moonloader.asi";
    full.ModAsi = dir / "modloader.asi";
    PluginOptions opt;
    auto plan = PlanAsiInjection(full, opt); // Auto, no loader: inject both, moonloader first
    CHECK(plan.Asi.size() == 2 && plan.Asi[0] == full.MoonAsi && plan.Asi[1] == full.ModAsi);
    full.AsiLoaderDll = "dinput8.dll";
    CHECK(PlanAsiInjection(full, opt).Asi.empty());               // Auto + loader: the loader does it
    opt.Mode = LoadMode::Inject;
    CHECK(PlanAsiInjection(full, opt).Asi.size() == 2);           // Inject ignores the loader
    opt.Mode = LoadMode::Off;
    CHECK(PlanAsiInjection(full, opt).Asi.empty());
    opt.Mode = LoadMode::Inject; opt.MoonLoader = false;
    plan = PlanAsiInjection(full, opt);
    CHECK(plan.Asi.size() == 1 && plan.Asi[0] == full.ModAsi);
    PluginInventory none;
    opt = {};
    plan = PlanAsiInjection(none, opt);                           // enabled but missing: nothing injected, noted
    CHECK(plan.Asi.empty() && plan.Notes.size() >= 2);

    // ---- modes
    CHECK(ParseLoadMode("INJECT", LoadMode::Auto) == LoadMode::Inject);
    CHECK(ParseLoadMode("bogus", LoadMode::Off) == LoadMode::Off);
    CHECK(std::string(LoadModeName(LoadMode::Auto)) == "auto" && std::string(LoadModeName(LoadMode::Off)) == "off");

    // ---- real directory scan with case-mixed names
    const fs::path tmp = fs::temp_directory_path() / "plugin_tests_scan";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "MoonLoader", ec);
    fs::create_directories(tmp / "modloader", ec);
    { std::ofstream(tmp / "MOONLOADER.ASI") << "x"; }
    { std::ofstream(tmp / "dinput8.dll") << "...asi..."; }
    { std::ofstream(tmp / "d3d9.dll") << "a wrapper"; }
    auto scanned = ScanGameDir(tmp);
    CHECK(!scanned.MoonAsi.empty() && scanned.MoonDir && scanned.ModDir && scanned.ModAsi.empty());
    CHECK(scanned.AsiLoaderDll == "dinput8.dll" || scanned.RejectedProxyDll == "d3d9.dll"); // directory order differs by OS
    CHECK(ScanGameDir(tmp / "does_not_exist").MoonAsi.empty());
    fs::remove_all(tmp, ec);

    std::printf(g_failed ? "%d FAILED\n" : "all plugin checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
