#include "global_mount.hpp"
#include "debug_log.hpp"

#include <cstdio>
#include <cwchar>
#include <cstring>
#include <iterator>

namespace {

std::wstring quote_arg(const std::wstring& value)
{
    std::wstring result = L"\"";
    for (wchar_t c : value) {
        if (c == L'\"') result += L'\\';
        result += c;
    }
    result += L'\"';
    return result;
}

bool run_elevated_schtasks(const std::wstring& args)
{
    SHELLEXECUTEINFOW sei = {};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = L"schtasks.exe";
    sei.lpParameters = args.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        dbg("GlobalMount: elevated helper launch failed err=%lu", GetLastError());
        return false;
    }
    WaitForSingleObject(sei.hProcess, 15000);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    return code == 0;
}

std::wstring make_pipe_name()
{
    static volatile LONG sequence = 0;
    wchar_t name[128] = {};
    swprintf_s(name, L"\\\\.\\pipe\\ext4windows-global-%lu-%ld",
               GetCurrentProcessId(), InterlockedIncrement(&sequence));
    return name;
}

std::wstring make_task_name()
{
    wchar_t name[128] = {};
    swprintf_s(name, L"Ext4WindowsGlobal-%lu-%lu",
               GetCurrentProcessId(), GetTickCount());
    return name;
}

bool invoke_helper(const wchar_t* operation, wchar_t drive,
                   const std::wstring& target)
{
    const std::wstring pipe_name = make_pipe_name();
    const std::wstring task_name = make_task_name();
    HANDLE pipe = CreateNamedPipeW(
        pipe_name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 256, 256,
        0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        dbg("GlobalMount: CreateNamedPipe failed err=%lu", GetLastError());
        return false;
    }

    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    st.wMinute = static_cast<WORD>((st.wMinute + 1) % 60);
    wchar_t start_time[16] = {};
    swprintf_s(start_time, L"%02u:%02u", st.wHour, st.wMinute);

    std::wstring helper_command = quote_arg(exe) + L" --global-helper " +
        operation + L" " + quote_arg(std::wstring(1, drive) + L":") + L" " +
        quote_arg(target) + L" " + quote_arg(pipe_name);
    std::wstring create_args = L"/Create /TN " + quote_arg(task_name) +
        L" /TR " + quote_arg(helper_command) +
        L" /SC ONCE /ST " + start_time + L" /RU SYSTEM /RL HIGHEST /F";
    const bool task_created = run_elevated_schtasks(create_args);
    bool started = task_created;
    if (started) {
        started = run_elevated_schtasks(L"/Run /TN " + quote_arg(task_name));
    }

    bool ok = false;
    if (started) {
        OVERLAPPED overlapped = {};
        overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        BOOL connected = ConnectNamedPipe(pipe, &overlapped);
        if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) {
            connected = TRUE;
        }
        if (!connected && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(overlapped.hEvent, 15000) == WAIT_OBJECT_0) {
                char response[16] = {};
                DWORD bytes = 0;
                ok = ReadFile(pipe, response, sizeof(response) - 1,
                              &bytes, nullptr) && bytes >= 2 &&
                     response[0] == 'O' && response[1] == 'K';
            }
        } else if (connected) {
            char response[16] = {};
            DWORD bytes = 0;
            ok = ReadFile(pipe, response, sizeof(response) - 1,
                          &bytes, nullptr) && bytes >= 2 &&
                 response[0] == 'O' && response[1] == 'K';
        }
        CloseHandle(overlapped.hEvent);
    }
    CloseHandle(pipe);

    if (task_created)
        run_elevated_schtasks(L"/Delete /TN " + quote_arg(task_name) + L" /F");
    return ok;
}

} // namespace

bool query_winfsp_target(wchar_t drive_letter, std::wstring* target)
{
    if (!target) return false;
    wchar_t buffer[512] = {};
    DWORD length = QueryDosDeviceW(
        (std::wstring(1, drive_letter) + L":").c_str(), buffer,
        static_cast<DWORD>(std::size(buffer)));
    if (length == 0) {
        dbg("GlobalMount: QueryDosDevice failed err=%lu", GetLastError());
        return false;
    }
    *target = buffer;
    return target->rfind(L"\\Device\\", 0) == 0;
}

bool publish_global_mount(wchar_t drive_letter, const std::wstring& target)
{
    dbg("GlobalMount: %c: -> %ls", static_cast<char>(drive_letter), target.c_str());
    bool ok = invoke_helper(L"publish", drive_letter, target);
    dbg("GlobalMount: publish %s", ok ? "OK" : "failed");
    return ok;
}

bool remove_global_mount(wchar_t drive_letter, const std::wstring& target)
{
    bool ok = invoke_helper(L"remove", drive_letter, target);
    dbg("GlobalMount: remove %s", ok ? "OK" : "failed");
    return ok;
}

int run_global_mount_helper(const wchar_t* operation,
                            const wchar_t* drive,
                            const wchar_t* target,
                            const wchar_t* pipe_name)
{
    if (!operation || !drive || !target || !pipe_name || !drive[0]) return 1;
    DWORD flags = DDD_RAW_TARGET_PATH;
    BOOL result;
    if (wcscmp(operation, L"remove") == 0)
        flags |= DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE;
    else if (wcscmp(operation, L"publish") != 0)
        return 1;

    result = DefineDosDeviceW(flags, drive, target);
    HANDLE pipe = CreateFileW(pipe_name, GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
        const char* response = result ? "OK" : "ERROR";
        DWORD written = 0;
        WriteFile(pipe, response, static_cast<DWORD>(std::strlen(response)),
                  &written, nullptr);
        CloseHandle(pipe);
    }
    return result ? 0 : 1;
}
