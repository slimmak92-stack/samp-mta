#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct SavedServer {
    std::string Host;
    std::uint16_t Port = 7777;
    bool Favorite = false;
};

// "host" or "host:port". Port defaults to 7777 when omitted. IPv4 or DNS names only.
std::optional<SavedServer> ParseAddress(const std::string& text);
std::string FormatAddress(const SavedServer& s);
bool SameServer(const SavedServer& a, const SavedServer& b);

// File format: one server per line, "host:port<TAB>0|1" (last field = favorite).
std::vector<SavedServer> ParseServerFile(const std::string& contents);
std::string SerializeServerFile(const std::vector<SavedServer>& servers);

bool LoadTextFile(const std::filesystem::path& path, std::string& out); // false if missing/unreadable
bool SaveTextFile(const std::filesystem::path& path, const std::string& contents);
