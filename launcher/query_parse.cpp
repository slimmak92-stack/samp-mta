#include "query.hpp"

#include <cstddef>

namespace {

constexpr std::size_t kHeaderSize = 11;
constexpr std::uint32_t kMaxText = 1024;   // bounds every length field read from the network
constexpr std::uint16_t kMaxEntries = 2000; // bounds every count field read from the network

class Reader {
public:
    Reader(const std::vector<std::uint8_t>& data, std::size_t offset) : m_d(data), m_o(offset) {}

    bool U8(std::uint8_t& v) {
        const std::uint8_t* p = nullptr;
        if (!Take(1, p)) return false;
        v = p[0];
        return true;
    }
    bool U16(std::uint16_t& v) {
        const std::uint8_t* p = nullptr;
        if (!Take(2, p)) return false;
        v = static_cast<std::uint16_t>(p[0] | (p[1] << 8));
        return true;
    }
    bool U32(std::uint32_t& v) {
        const std::uint8_t* p = nullptr;
        if (!Take(4, p)) return false;
        v = static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
            (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
        return true;
    }
    bool I32(std::int32_t& v) {
        std::uint32_t u = 0;
        if (!U32(u)) return false;
        v = static_cast<std::int32_t>(u);
        return true;
    }
    // lengthBytes: 1 or 4
    bool Text(int lengthBytes, std::string& out) {
        std::uint32_t n = 0;
        if (lengthBytes == 1) {
            std::uint8_t b = 0;
            if (!U8(b)) return false;
            n = b;
        } else if (!U32(n)) {
            return false;
        }
        if (n > kMaxText) return false;
        const std::uint8_t* p = nullptr;
        if (!Take(n, p)) return false;
        out.assign(reinterpret_cast<const char*>(p), n);
        return true;
    }

private:
    bool Take(std::size_t n, const std::uint8_t*& p) {
        if (m_d.size() - m_o < n) return false; // m_o never exceeds size
        p = m_d.data() + m_o;
        m_o += n;
        return true;
    }
    const std::vector<std::uint8_t>& m_d;
    std::size_t m_o;
};

bool CheckHeader(const std::vector<std::uint8_t>& p, char opcode)
{
    return p.size() >= kHeaderSize && p[0] == 'S' && p[1] == 'A' && p[2] == 'M' && p[3] == 'P' &&
           p[10] == static_cast<std::uint8_t>(opcode);
}

} // namespace

std::vector<std::uint8_t> BuildQueryPacket(const std::array<std::uint8_t, 4>& ipv4, std::uint16_t port, char opcode)
{
    std::vector<std::uint8_t> p = { 'S', 'A', 'M', 'P', ipv4[0], ipv4[1], ipv4[2], ipv4[3],
                                    static_cast<std::uint8_t>(port & 0xFF),
                                    static_cast<std::uint8_t>((port >> 8) & 0xFF),
                                    static_cast<std::uint8_t>(opcode) };
    return p;
}

std::optional<ServerInfo> ParseInfoResponse(const std::vector<std::uint8_t>& packet)
{
    if (!CheckHeader(packet, 'i')) return std::nullopt;
    Reader r(packet, kHeaderSize);
    ServerInfo info;
    std::uint8_t pw = 0;
    if (!r.U8(pw) || !r.U16(info.Players) || !r.U16(info.MaxPlayers)) return std::nullopt;
    if (!r.Text(4, info.Hostname) || !r.Text(4, info.Gamemode) || !r.Text(4, info.Language)) return std::nullopt;
    info.Passworded = pw != 0;
    return info;
}

std::optional<std::vector<PlayerEntry>> ParsePlayersResponse(const std::vector<std::uint8_t>& packet)
{
    if (!CheckHeader(packet, 'c')) return std::nullopt;
    Reader r(packet, kHeaderSize);
    std::uint16_t count = 0;
    if (!r.U16(count) || count > kMaxEntries) return std::nullopt;
    std::vector<PlayerEntry> out;
    out.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        PlayerEntry e;
        if (!r.Text(1, e.Name) || !r.I32(e.Score)) return std::nullopt; // partial read = failure
        out.push_back(std::move(e));
    }
    return out;
}

std::optional<std::vector<RuleEntry>> ParseRulesResponse(const std::vector<std::uint8_t>& packet)
{
    if (!CheckHeader(packet, 'r')) return std::nullopt;
    Reader r(packet, kHeaderSize);
    std::uint16_t count = 0;
    if (!r.U16(count) || count > kMaxEntries) return std::nullopt;
    std::vector<RuleEntry> out;
    out.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        RuleEntry e;
        if (!r.Text(1, e.Name) || !r.Text(1, e.Value)) return std::nullopt;
        out.push_back(std::move(e));
    }
    return out;
}
