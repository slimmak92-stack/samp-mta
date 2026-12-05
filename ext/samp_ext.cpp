#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

struct SampBuildConfig {
    // Provenance: user states 0.3.7 DL R1. No size or image data supplied yet.
    // nullopt = not checked, which is not the same as 0. SizeOfImage is a runtime value from the PE header.
    std::optional<std::uint32_t> SizeOfImage;
};
constexpr SampBuildConfig kSampDlR1{ std::nullopt };

std::optional<std::uint32_t> ReadSizeOfImage(const std::uint8_t* base, std::size_t mappedLimit)
{
    if (!base || mappedLimit < sizeof(IMAGE_DOS_HEADER)) return std::nullopt;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return std::nullopt;
    if (dos->e_lfanew < 0 ||
        static_cast<std::size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > mappedLimit)
        return std::nullopt;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return std::nullopt;
    return nt->OptionalHeader.SizeOfImage;
}

struct SampModule {
    std::uintptr_t Base = 0;
    std::uint32_t Size = 0;
    bool Contains(std::uintptr_t va) const { return Base && va >= Base && va - Base < Size; }
};

enum class SampStatus { Ok, NotLoaded, BadHeaders, BuildMismatch };

namespace {

HMODULE g_self = nullptr;

void Log(const char* line)
{
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(g_self, path, MAX_PATH)) return;
    std::wstring p = path;
    p += L".log";
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), L"a") == 0 && f) {
        std::fprintf(f, "%s\n", line);
        std::fclose(f);
    }
}

SampStatus FindSamp(SampModule& out)
{
    HMODULE mod = GetModuleHandleW(L"samp.dll");
    if (!mod) return SampStatus::NotLoaded;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(mod, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return SampStatus::BadHeaders;
    auto size = ReadSizeOfImage(reinterpret_cast<const std::uint8_t*>(mod), 0x1000);
    if (!size) return SampStatus::BadHeaders;
    if (kSampDlR1.SizeOfImage && *size != *kSampDlR1.SizeOfImage) return SampStatus::BuildMismatch;
    out = { reinterpret_cast<std::uintptr_t>(mod), *size };
    return SampStatus::Ok;
}

DWORD WINAPI InitThread(LPVOID)
{
    SampModule samp;
    SampStatus st = SampStatus::NotLoaded;
    for (int i = 0; i < 200 && (st = FindSamp(samp)) == SampStatus::NotLoaded; ++i) Sleep(50); // bounded, 10 s
    if (st != SampStatus::Ok) {
        Log("samp_ext: samp.dll check failed, all features disabled");
        return 0;
    }
    if (!kSampDlR1.SizeOfImage) Log("samp_ext: SizeOfImage not configured, build identity NOT verified");
    Log("samp_ext: samp.dll found");
    // Features register here. Each stays disabled until its build values exist. None do yet.
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = self;
        DisableThreadLibraryCalls(self);
        if (HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
