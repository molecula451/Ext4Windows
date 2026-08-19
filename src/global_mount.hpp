#pragma once

#include <windows.h>
#include <string>

struct GlobalMountState {
    wchar_t drive_letter = 0;
    std::wstring nt_target;
    bool published = false;
};

constexpr DWORD kGlobalRemoveFlags =
    DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_RAW_TARGET_PATH;

inline bool is_nt_device_target(const std::wstring& target)
{
    return target.rfind(L"\\Device\\", 0) == 0;
}

bool query_winfsp_target(wchar_t drive_letter, std::wstring* target);
bool publish_global_mount(wchar_t drive_letter, const std::wstring& target);
bool remove_global_mount(wchar_t drive_letter, const std::wstring& target);
int run_global_mount_helper(const wchar_t* operation,
                            const wchar_t* drive,
                            const wchar_t* target,
                            const wchar_t* pipe_name);
