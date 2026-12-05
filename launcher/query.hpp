#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// SA-MP query protocol. Provenance: written from general knowledge of the public UDP query
// format, NOT from a capture of your server. Verify once in Wireshark against a real server.
//   request : "SAMP" + 4 IPv4 bytes (dotted order) + port (u16 LE) + opcode
//   response: the same 11-byte header echoed back, then the payload
//   'i' info   : u8 password, u16 players, u16 maxPlayers, 3 x (u32 length + text): hostname, gamemode, language
//   'c' players: u16 count, count x (u8 nameLength + name, i32 score)
//   'r' rules  : u16 count, count x (u8 nameLength + name, u8 valueLength + value)

struct ServerInfo {
    bool Passworded = false;
    std::uint16_t Players = 0;
    std::uint16_t MaxPlayers = 0;
    std::string Hostname, Gamemode, Language;
};
struct PlayerEntry { std::string Name; std::int32_t Score = 0; };
struct RuleEntry { std::string Name, Value; };

// Pure functions (no sockets), checkable without the game or a server.
std::vector<std::uint8_t> BuildQueryPacket(const std::array<std::uint8_t, 4>& ipv4, std::uint16_t port, char opcode);
std::optional<ServerInfo> ParseInfoResponse(const std::vector<std::uint8_t>& packet);
std::optional<std::vector<PlayerEntry>> ParsePlayersResponse(const std::vector<std::uint8_t>& packet);
std::optional<std::vector<RuleEntry>> ParseRulesResponse(const std::vector<std::uint8_t>& packet);

// Network part (Winsock, blocking, call from a worker thread).
struct QueryOutcome {
    std::optional<ServerInfo> Info;      // empty = no valid reply (offline or not a SA-MP server)
    std::optional<std::uint32_t> PingMs; // round trip of the info query, not an in-game ping
    std::optional<std::vector<PlayerEntry>> Players; // only when detailed
    std::optional<std::vector<RuleEntry>> Rules;     // only when detailed
};
// Resolves a host name or literal to a dotted IPv4 string (needs NetStartup first).
std::optional<std::string> ResolveIpv4(const std::string& host);
bool NetStartup();
void NetShutdown();
QueryOutcome QueryServer(const std::string& host, std::uint16_t port, bool detailed);
