#pragma once
// MoonLoader / ModLoader support. Pure logic (std only): checkable without Windows or the game.
//
// Provenance of the file names used by plugins.cpp: general knowledge of how these ASI plugins are usually
// installed (moonloader.asi + moonloader\ folder, modloader.asi + modloader\ folder, an ASI loader proxy DLL next
// to gta_sa.exe). NOT read from your install. Edit the constants at the top of plugins.cpp if yours differ.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

enum class LoadMode {
    Auto,   // an ASI loader next to the game loads the plugins; the launcher injects them only when none is found
    Inject, // the launcher always injects the enabled plugins itself
    Off     // the launcher injects nothing (an ASI loader may still load them)
};

struct PluginOptions {
    LoadMode Mode = LoadMode::Auto;
    bool MoonLoader = true; // use MoonLoader when the launcher injects
    bool ModLoader = true;  // use ModLoader when the launcher injects
};

struct PluginFileItem {
    std::wstring Name;
    std::filesystem::path Path;
    bool Enabled = true;
};

struct PluginInventory {
    std::string AsiLoaderDll;     // file name of the recognised ASI loader proxy, empty if none
    std::string RejectedProxyDll; // a proxy-named DLL that did not look like an ASI loader (could be something else)
    std::filesystem::path MoonAsi, ModAsi; // empty = file not found
    bool MoonDir = false, ModDir = false;  // the plugin's folder exists next to the game
    std::vector<PluginFileItem> MoonFiles;
    std::vector<PluginFileItem> ModFiles;
};

struct DirEntryInfo {
    std::string Name; // file or folder name only
    bool IsDir = false;
};

struct InjectPlan {
    std::vector<std::filesystem::path> Asi; // injected after samp.dll and samp_ext.dll, in this order
    std::vector<std::string> Notes;         // one line each, for the log
};

// Case-insensitive ASCII compare, for Windows file names.
bool EqualsNoCase(const std::string& a, const std::string& b);

// Pure: classify a directory listing. `loaderCheck(path)` says whether a proxy DLL looks like an ASI loader;
// pass nullptr to accept every proxy-named DLL.
PluginInventory ClassifyEntries(const std::vector<DirEntryInfo>& entries, const std::filesystem::path& gameDir,
                                bool (*loaderCheck)(const std::filesystem::path&));

// Reads the game folder (non-recursive). Proxy DLLs are opened and checked with LooksLikeAsiLoader.
PluginInventory ScanGameDir(const std::filesystem::path& gameDir);
bool TogglePluginFile(const PluginFileItem& item);

// Heuristic: an ASI loader contains the extension string ".asi" (ASCII or UTF-16LE). Not proof, and a build that
// stores the string differently would be missed, which is why Inject mode exists.
bool LooksLikeAsiLoader(const std::vector<std::uint8_t>& fileBytes);

// Empty when `head` (the first bytes of a file) is a 32-bit (x86) PE DLL, otherwise the reason.
std::string CheckPe32Dll(const std::vector<std::uint8_t>& head);
std::string ValidateDllFile(const std::filesystem::path& path); // reads the head, then CheckPe32Dll

InjectPlan PlanAsiInjection(const PluginInventory& inv, const PluginOptions& opt);

const char* LoadModeName(LoadMode m); // "auto" | "inject" | "off"
LoadMode ParseLoadMode(const std::string& s, LoadMode fallback);
