// Self-consistency checks for the pure parsers. The synthetic packets follow the format
// ASSUMED in query.hpp, so these tests prove the code matches that assumption, not that
// real servers send it. Build: g++ -std=c++20 -I launcher tests/parse_tests.cpp launcher/query_parse.cpp launcher/store.cpp -o parse_tests
#include <cstdio>
#include <cstdlib>
#include <string>

#include "query.hpp"
#include "store.hpp"

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_failed; } } while (0)

static void Header(std::vector<std::uint8_t>& p, char op)
{
    const std::uint8_t h[] = { 'S', 'A', 'M', 'P', 127, 0, 0, 1, 0x61, 0x1E, static_cast<std::uint8_t>(op) }; // port 7777
    p.assign(h, h + sizeof(h));
}
static void U32(std::vector<std::uint8_t>& p, std::uint32_t v) { for (int i = 0; i < 4; ++i) p.push_back((v >> (8 * i)) & 0xFF); }
static void Str4(std::vector<std::uint8_t>& p, const std::string& s) { U32(p, (std::uint32_t)s.size()); p.insert(p.end(), s.begin(), s.end()); }
static void Str1(std::vector<std::uint8_t>& p, const std::string& s) { p.push_back((std::uint8_t)s.size()); p.insert(p.end(), s.begin(), s.end()); }

int main()
{
    // request packet
    auto req = BuildQueryPacket({ 127, 0, 0, 1 }, 7777, 'i');
    CHECK(req.size() == 11 && req[8] == 0x61 && req[9] == 0x1E && req[10] == 'i');

    // info
    std::vector<std::uint8_t> p;
    Header(p, 'i');
    p.push_back(1); p.push_back(12); p.push_back(0); p.push_back(0x00); p.push_back(0x04); // pw, 12 players, max 1024
    Str4(p, "Host"); Str4(p, "GM"); Str4(p, "Eng");
    auto info = ParseInfoResponse(p);
    CHECK(info && info->Passworded && info->Players == 12 && info->MaxPlayers == 1024);
    CHECK(info && info->Hostname == "Host" && info->Gamemode == "GM" && info->Language == "Eng");
    auto cut = p; cut.pop_back();
    CHECK(!ParseInfoResponse(cut));                       // truncated = failure
    auto wrongOp = p; wrongOp[10] = 'c';
    CHECK(!ParseInfoResponse(wrongOp));                   // wrong opcode
    std::vector<std::uint8_t> huge; Header(huge, 'i');
    huge.push_back(0); huge.push_back(1); huge.push_back(0); huge.push_back(2); huge.push_back(0); U32(huge, 0xFFFFFFFFu);
    CHECK(!ParseInfoResponse(huge));                      // absurd length rejected

    // players
    std::vector<std::uint8_t> pl; Header(pl, 'c');
    pl.push_back(2); pl.push_back(0);
    Str1(pl, "alice"); U32(pl, 5);
    Str1(pl, "bob"); U32(pl, (std::uint32_t)-3);
    auto players = ParsePlayersResponse(pl);
    CHECK(players && players->size() == 2 && (*players)[0].Name == "alice" && (*players)[1].Score == -3);
    pl.pop_back();
    CHECK(!ParsePlayersResponse(pl));

    // rules
    std::vector<std::uint8_t> ru; Header(ru, 'r');
    ru.push_back(1); ru.push_back(0);
    Str1(ru, "version"); Str1(ru, "0.3.7-R1");
    auto rules = ParseRulesResponse(ru);
    CHECK(rules && rules->size() == 1 && (*rules)[0].Name == "version" && (*rules)[0].Value == "0.3.7-R1");

    // addresses
    CHECK(ParseAddress("127.0.0.1:7777") && ParseAddress("127.0.0.1:7777")->Port == 7777);
    CHECK(ParseAddress("example.com") && ParseAddress("example.com")->Port == 7777);
    CHECK(!ParseAddress("bad host:7777"));
    CHECK(!ParseAddress("host:0"));
    CHECK(!ParseAddress("host:70000"));
    CHECK(!ParseAddress("host:"));
    CHECK(!ParseAddress(":7777"));

    // file round trip, duplicates and junk
    const std::string file = "a.com:7777\t1\nA.com:7777\t0\ngarbage line\nb.com:7778\t0\n";
    auto list = ParseServerFile(file);
    CHECK(list.size() == 2 && list[0].Favorite && list[1].Port == 7778);
    CHECK(ParseServerFile(SerializeServerFile(list)).size() == 2);

    // nickname rule (assumed SA-MP rule, see store.hpp)
    CHECK(CheckNickname(L"Tayvon_Morris").empty());
    CHECK(CheckNickname(L"[CL]Name_1").empty());
    CHECK(!CheckNickname(L"Tayvon_Morris ").empty());                 // trailing space
    CHECK(CheckNickname(L"Tayvon_Morris\u00A0").find("U+00A0") != std::string::npos); // non-breaking space is named
    CHECK(CheckNickname(L"Tayvon_Morris\u00A0").find("position 14") != std::string::npos);
    CHECK(CheckNickname(L"Tay Von").find("space at position 4") != std::string::npos);
    CHECK(!CheckNickname(L"ab").empty() && !CheckNickname(L"").empty());
    CHECK(!CheckNickname(L"abcdefghijklmnopqrstu").empty());          // 21 characters

    std::printf(g_failed ? "%d check(s) failed\n" : "all checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
