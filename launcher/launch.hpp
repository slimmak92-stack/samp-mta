#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct BuildConfig {
    // Provenance: none supplied yet. nullopt = not checked, which is not the same as 0.
    std::optional<std::uintmax_t> GtaExeFileSize;
    std::optional<std::uintmax_t> SampDllFileSize; // samp.dll 0.3.7 DL R1, size unknown
};
inline constexpr BuildConfig kBuild{};

struct LaunchRequest {
    std::filesystem::path GameDir;
    std::vector<std::filesystem::path> Plugins; // order matters: samp.dll, samp_ext.dll, then MoonLoader / ModLoader when the launcher injects them
    std::wstring Host;
    std::wstring Port;
    std::wstring Nickname;
    std::wstring Password; // empty = none
    bool HighPriority = false;
};

// Pure, checkable without the game. Returns empty string when valid, otherwise the reason.
std::string ValidateRequest(const LaunchRequest& req);
std::wstring BuildCommandLine(const LaunchRequest& req);

// Returns empty string on success, otherwise the failure reason.
// usedCommandLine (optional) receives the exact command line that was used, with the password hidden.
std::string LaunchGame(const LaunchRequest& req, const BuildConfig& cfg, std::wstring* usedCommandLine = nullptr);
