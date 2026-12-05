// Winsock must come before windows.h
#include <winsock2.h>
#include <ws2tcpip.h>

#include "query.hpp"

#include <array>
#include <chrono>
#include <cstring>

namespace {

class UdpSocket {
public:
    UdpSocket() : m_s(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) {}
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    ~UdpSocket() { if (m_s != INVALID_SOCKET) closesocket(m_s); }
    bool Valid() const { return m_s != INVALID_SOCKET; }
    SOCKET get() const { return m_s; }
private:
    SOCKET m_s;
};

bool Resolve(const std::string& host, std::uint16_t port, sockaddr_in& out)
{
    addrinfo hints{};
    hints.ai_family = AF_INET; // IPv4 only: the query packet carries 4 address bytes
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return false;
    bool ok = false;
    if (res->ai_addrlen >= sizeof(sockaddr_in)) {
        std::memcpy(&out, res->ai_addr, sizeof(sockaddr_in));
        out.sin_port = htons(port);
        ok = true;
    }
    freeaddrinfo(res);
    return ok;
}

bool Exchange(SOCKET s, const sockaddr_in& to, char opcode, int timeoutMs,
              std::vector<std::uint8_t>& reply, std::uint32_t& rttMs)
{
    std::array<std::uint8_t, 4> ip{};
    std::memcpy(ip.data(), &to.sin_addr, 4); // network order bytes == dotted order
    const auto packet = BuildQueryPacket(ip, ntohs(to.sin_port), opcode);

    const auto start = std::chrono::steady_clock::now();
    if (sendto(s, reinterpret_cast<const char*>(packet.data()), static_cast<int>(packet.size()), 0,
               reinterpret_cast<const sockaddr*>(&to), sizeof(to)) != static_cast<int>(packet.size()))
        return false;

    for (;;) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutMs) return false;
        DWORD remaining = static_cast<DWORD>(timeoutMs - elapsed);
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&remaining), sizeof(remaining));

        std::vector<std::uint8_t> buf(8192);
        sockaddr_in from{};
        int fromLen = sizeof(from);
        const int n = recvfrom(s, reinterpret_cast<char*>(buf.data()), static_cast<int>(buf.size()), 0,
                               reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) return false; // timeout or error: failure, never a zero-filled result
        buf.resize(static_cast<std::size_t>(n));
        if (from.sin_addr.s_addr != to.sin_addr.s_addr || from.sin_port != to.sin_port) continue;
        if (buf.size() < 11 || buf[10] != static_cast<std::uint8_t>(opcode)) continue;

        rttMs = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start).count());
        reply = std::move(buf);
        return true;
    }
}

} // namespace

std::optional<std::string> ResolveIpv4(const std::string& host)
{
    sockaddr_in a{};
    if (!Resolve(host, 0, a)) return std::nullopt;
    char buf[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &a.sin_addr, buf, sizeof(buf))) return std::nullopt;
    return std::string(buf);
}

bool NetStartup()
{
    WSADATA d{};
    return WSAStartup(MAKEWORD(2, 2), &d) == 0;
}

void NetShutdown() { WSACleanup(); }

QueryOutcome QueryServer(const std::string& host, std::uint16_t port, bool detailed)
{
    QueryOutcome out;
    sockaddr_in to{};
    if (!Resolve(host, port, to)) return out;
    UdpSocket sock;
    if (!sock.Valid()) return out;

    constexpr int kTimeoutMs = 1500;
    std::vector<std::uint8_t> reply;
    std::uint32_t rtt = 0;
    if (!Exchange(sock.get(), to, 'i', kTimeoutMs, reply, rtt)) return out;
    out.Info = ParseInfoResponse(reply);
    if (!out.Info) return out; // not a valid info reply: treat the server as not answering
    out.PingMs = rtt;

    if (detailed) {
        std::uint32_t ignored = 0;
        if (Exchange(sock.get(), to, 'c', kTimeoutMs, reply, ignored)) out.Players = ParsePlayersResponse(reply);
        if (Exchange(sock.get(), to, 'r', kTimeoutMs, reply, ignored)) out.Rules = ParseRulesResponse(reply);
    }
    return out;
}
