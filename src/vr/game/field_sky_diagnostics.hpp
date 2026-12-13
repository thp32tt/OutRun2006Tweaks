#pragma once
#include "field_sky_budget.hpp"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cwchar>

namespace OutRunVR::FieldSky
{
    inline const wchar_t* LogPath() noexcept
    {
        struct Target
        {
            wchar_t path[4096]{};
            Target() noexcept
            {
                wchar_t enabled[2]{};
                if (GetEnvironmentVariableW(L"OUTRUN_VR_FIELD_DIAG", enabled,
                            2) != 1 || enabled[0] != L'1')
                    return;
                constexpr wchar_t suffix[] = L"\\field-game.log";
                wchar_t dir[4096]{};
                const DWORD n = GetEnvironmentVariableW(
                    L"OUTRUN_VR_FIELD_DIAG_DIR", dir, 4096);
                if (n < 3 || n >= 4096 || n + _countof(suffix) > _countof(path))
                    return;
                if (!(dir[1] == L':' && (dir[2] == L'\\' || dir[2] == L'/')) &&
                    !(dir[0] == L'\\' && dir[1] == L'\\'))
                    return;
                const DWORD attrs = GetFileAttributesW(dir);
                if (attrs == INVALID_FILE_ATTRIBUTES ||
                    !(attrs & FILE_ATTRIBUTE_DIRECTORY))
                    return;
                std::wmemcpy(path, dir, n);
                std::wmemcpy(path + n, suffix, _countof(suffix));
            }
        };
        static const Target target{};
        return target.path[0] ? target.path : nullptr;
    }

    inline bool Enabled() noexcept { return LogPath() != nullptr; }

    // Flush a bounded group of eight sky receipts together. Never open a
    // file per draw; logging failures must not change the renderer's result.
    inline void AppendBatch(const char* data,std::size_t count) noexcept
    {
        const auto* path=LogPath();
        if(!path || !data || count==0 || count>4096)return;
        const HANDLE file=CreateFileW(path,FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;
        DWORD written=0;
        WriteFile(file,data,static_cast<DWORD>(count),&written,nullptr);
        CloseHandle(file);
    }

    // Independent of the spdlog FileLogging/Release preference. Single append
    // WriteFile per row; no persistent handle, allocation, or renderer calls.
    inline void Write(const char* format, ...) noexcept
    {
        const wchar_t* path = LogPath();
        if (!path)
            return;
        char line[512]{};
        const int prefix = std::snprintf(line, sizeof(line), "tick=%llu ",
            static_cast<unsigned long long>(GetTickCount64()));
        if (prefix < 0 || static_cast<std::size_t>(prefix) >= sizeof(line) - 2)
            return;
        const auto pos = static_cast<std::size_t>(prefix);
        va_list args;
        va_start(args, format);
        const int body = std::vsnprintf(line + pos, sizeof(line) - pos - 2,
            format, args);
        va_end(args);
        if (body < 0 || static_cast<std::size_t>(body) >= sizeof(line) - pos - 2)
            return;
        const auto end = pos + static_cast<std::size_t>(body);
        line[end] = '\r';
        line[end + 1] = '\n';
        const HANDLE file = CreateFileW(path, FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file, line, static_cast<DWORD>(end + 2), &written, nullptr);
            CloseHandle(file);
        }
    }
}
