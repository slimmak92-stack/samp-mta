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
// Narrowing without loss: false (and `out` untouched) if any character is outside ASCII. Plain std::string(w.begin(), w.end())
// keeps only the low byte, so a typed U+0141 would silently become 'A'.
bool WideToAscii(const std::wstring& w, std::string& out);
bool SameServer(const SavedServer& a, const SavedServer& b);

// File format: one server per line, "host:port<TAB>0|1" (last field = favorite).
std::vector<SavedServer> ParseServerFile(const std::string& contents);
std::string SerializeServerFile(const std::vector<SavedServer>& servers);

// SA-MP nickname rule. Provenance: general knowledge of the SA-MP rules (3 to 20 characters from
// 0-9 a-z A-Z and _ [ ] $ = ( ) @ .), NOT read from your samp.dll build. Edit the constants in store.cpp if
// your client differs. Returns empty when valid, otherwise a message naming the first offending character.
std::string CheckNickname(const std::wstring& nick);

bool LoadTextFile(const std::filesystem::path& path, std::string& out); // false if missing/unreadable
bool SaveTextFile(const std::filesystem::path& path, const std::string& contents);
