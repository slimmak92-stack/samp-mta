#include "launch.hpp"
#include "plugins.hpp"
#include "query.hpp"
#include "store.hpp"

#include <windows.h>

#include <algorithm>
#include <cwctype>

namespace fs = std::filesystem;

namespace {

class UniqueHandle {
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE h) : m_h(h) {}
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    ~UniqueHandle() { if (m_h) CloseHandle(m_h); }
    HANDLE get() const { return m_h; }
private:
    HANDLE m_h = nullptr;
};

bool HasBadArgChars(const std::wstring& s)
{
    return std::any_of(s.begin(), s.end(), [](wchar_t c) { return std::iswspace(c) || c == L'"'; });
}

bool InjectLibrary(HANDLE process, const fs::path& dll)
{
    const std::wstring path = dll.wstring();
    const SIZE_T bytes = (path.size() + 1) * sizeof(wchar_t);

    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) return false;

    bool ok = false;
    SIZE_T written = 0;
    if (WriteProcessMemory(process, remote, path.c_str(), bytes, &written) && written == bytes) {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        auto loadLibrary = k32 ? reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryW"))
                               : nullptr;
        if (loadLibrary) {
            UniqueHandle thread(CreateRemoteThread(process, nullptr, 0, loadLibrary, remote, 0, nullptr));
            if (thread.get() && WaitForSingleObject(thread.get(), 10000) == WAIT_OBJECT_0) {
                DWORD module = 0; // truncated HMODULE, valid because launcher and game are both x86
                ok = GetExitCodeThread(thread.get(), &module) && module != 0;
            }
        }
    }
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    return ok;
}

} // namespace

std::string ValidateRequest(const LaunchRequest& r)
{
    if (r.Host.empty() || HasBadArgChars(r.Host)) return "invalid host";
    if (r.Port.empty() || r.Port.size() > 5 ||
        !std::all_of(r.Port.begin(), r.Port.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
        return "invalid port";
    const int port = std::stoi(r.Port);
    if (port < 1 || port > 65535) return "port out of range";
    if (auto why = CheckNickname(r.Nickname); !why.empty()) return why;
    if (HasBadArgChars(r.Password)) return "invalid password (no spaces or quotes)";
    if (r.Plugins.empty()) return "no plugins configured";
    return {};
}

std::wstring BuildCommandLine(const LaunchRequest& r)
{
    // Argument order copied from the reference launcher (open.mp launcher 1.7.0, injector.rs):
    // -c -n <name> -h <ip> -p <port> [-z <password>]. The nickname must not be the last token.
    std::wstring cl = L"\"" + (r.GameDir / L"gta_sa.exe").wstring() + L"\" -c -n " + r.Nickname +
                      L" -h " + r.Host + L" -p " + r.Port;
    if (!r.Password.empty()) cl += L" -z " + r.Password;
    return cl;
}

std::string LaunchGame(const LaunchRequest& reqIn, const BuildConfig& cfg, std::wstring* usedCommandLine)
{
    if (auto why = ValidateRequest(reqIn); !why.empty()) return why;

    // The reference launcher passes the game an IPv4 address instead of a host name (its source says
    // the game truncates hyphenated hosts). Falls back to the typed host if resolution fails.
    LaunchRequest req = reqIn;
    {
        const int need = WideCharToMultiByte(CP_UTF8, 0, req.Host.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string narrow(need > 1 ? static_cast<size_t>(need - 1) : 0, '\0');
        if (need > 1) WideCharToMultiByte(CP_UTF8, 0, req.Host.c_str(), -1, narrow.data(), need, nullptr, nullptr);
        if (const auto ip = ResolveIpv4(narrow)) req.Host.assign(ip->begin(), ip->end());
    }
    if (usedCommandLine) {
        LaunchRequest shown = req;
        if (!shown.Password.empty()) shown.Password = L"***";
        *usedCommandLine = BuildCommandLine(shown);
    }

    std::error_code ec;
    const fs::path exe = req.GameDir / L"gta_sa.exe";
    if (!fs::exists(exe, ec)) return "gta_sa.exe not found in game directory";
    if (cfg.GtaExeFileSize) {
        auto size = fs::file_size(exe, ec);
        if (ec || size != *cfg.GtaExeFileSize) return "gta_sa.exe size does not match the configured build";
    }
    for (const auto& dll : req.Plugins) {
        if (!fs::exists(dll, ec)) return "plugin not found: " + dll.filename().string();
        // The game is 32-bit: a 64-bit or non-DLL file would fail inside the game process with no useful message.
        if (const auto why = ValidateDllFile(dll); !why.empty()) return "plugin " + dll.filename().string() + ": " + why;
    }
    if (cfg.SampDllFileSize) {
        auto size = fs::file_size(req.Plugins.front(), ec);
        if (ec || size != *cfg.SampDllFileSize) return "samp.dll size does not match the configured build";
    }

    std::wstring cmd = BuildCommandLine(req);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_SUSPENDED | (req.HighPriority ? HIGH_PRIORITY_CLASS : 0);
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, flags,
                        nullptr, req.GameDir.c_str(), &si, &pi))
    {
        const DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED || err == ERROR_ELEVATION_REQUIRED)
            return "Windows denied access to the game: run the launcher as administrator";
        return "CreateProcess failed: " + std::to_string(err);
    }

    UniqueHandle process(pi.hProcess), thread(pi.hThread);
    for (const auto& dll : req.Plugins) {
        if (!InjectLibrary(process.get(), dll)) {
            TerminateProcess(process.get(), 1); // never resume a half-set-up game
            return "injection failed: " + dll.filename().string() + " (try running the launcher as administrator)";
        }
    }
    if (ResumeThread(thread.get()) == static_cast<DWORD>(-1)) {
        TerminateProcess(process.get(), 1);
        return "ResumeThread failed";
    }
    return {};
}
