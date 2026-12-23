#include "process.h"

#include <algorithm>
#include <utility>
#include <cwchar>
#include <psapi.h>
#include <shellapi.h>

namespace launcher {

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    explicit Handle(HANDLE h) : value(h)
    {
    }
    ~Handle()
    {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    Handle(Handle &&other) noexcept : value(std::exchange(other.value, nullptr))
    {
    }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
};

struct Child::State {
    Handle process;
    Handle output;
    Handle job;

    // A zero active count can precede the release of directory handles.
    // Retain handles to the current members before terminating the job.
    void stop()
    {
        if (!job.value)
            return;
        std::vector<ULONG_PTR> storage(32);
        auto list = [&] {
            return reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(storage.data());
        };
        while (!QueryInformationJobObject(job.value, JobObjectBasicProcessIdList, storage.data(),
                                          DWORD(storage.size() * sizeof(ULONG_PTR)), nullptr)) {
            if (GetLastError() != ERROR_MORE_DATA || storage.size() > 65536)
                check_host(false);
            storage.resize(storage.size() * 2);
        }
        std::vector<Handle> members;
        for (DWORD i = 0; i < list()->NumberOfProcessIdsInList; ++i) {
            auto id = static_cast<DWORD>(list()->ProcessIdList[i]);
            Handle member(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, id));
            BOOL inside = FALSE;
            if (member.value && IsProcessInJob(member.value, job.value, &inside) && inside)
                members.emplace_back(std::move(member));
        }
        if (list()->NumberOfProcessIdsInList)
            check_host(TerminateJobObject(job.value, 1));
        auto deadline = GetTickCount64() + 10000;
        for (auto &member : members) {
            auto now = GetTickCount64();
            DWORD timeout = now < deadline ? static_cast<DWORD>(deadline - now) : 0;
            if (WaitForSingleObject(member.value, timeout) != WAIT_OBJECT_0)
                fail("time_limit");
        }
        CloseHandle(std::exchange(job.value, nullptr));
    }

    ~State()
    {
        // Kill-on-close remains the fallback if an error interrupted cleanup
        if (job.value) {
            try {
                stop();
            } catch (...) {
                CloseHandle(std::exchange(job.value, nullptr));
                if (process.value)
                    WaitForSingleObject(process.value, 10000);
            }
        }
    }
};

// Quote for the Windows C runtime, including trailing backslashes
static std::wstring quote(std::wstring_view arg)
{
    std::wstring text = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        text.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        text += c;
        slashes = 0;
    }
    text.append(2 * slashes, L'\\');
    return text + L'"';
}

static std::wstring environment(const Path &user)
{
    auto strings = GetEnvironmentStringsW();
    check_host(strings != nullptr);
    std::vector<std::wstring> variables;
    for (auto p = strings; *p; p += wcslen(p) + 1) {
        auto matches = [p](std::wstring_view key) { return !_wcsnicmp(p, key.data(), key.size()); };
        if (replaced_variable(!user.empty(), matches))
            continue;
        variables.emplace_back(p);
    }
    FreeEnvironmentStringsW(strings);
    if (!user.empty())
        variables.push_back(user_prefix + user.native());
    variables.emplace_back(no_site);
    variables.emplace_back(no_bytecode);
    std::sort(variables.begin(), variables.end(),
              [](auto &a, auto &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::wstring result;
    for (auto &variable : variables) {
        result += variable;
        result += L'\0';
    }
    return result;
}

Child::Child(const Command &cmd, bool supervised) : state(std::make_unique<State>())
{
    std::wstring line = quote(cmd.program.native());
    for (const auto &arg : cmd.args)
        line += L" " + quote(path_of(arg).native());
    auto env = environment(cmd.user);
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT;
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    Handle writer, input;
    if (supervised) {
        state->job.value = CreateJobObjectW(nullptr, nullptr);
        check_host(state->job.value != nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        check_host(SetInformationJobObject(state->job.value, JobObjectExtendedLimitInformation,
                                           &limits, sizeof limits));
        SECURITY_ATTRIBUTES security{sizeof security, nullptr, TRUE};
        check_host(CreatePipe(&state->output.value, &writer.value, &security, 0));
        check_host(SetHandleInformation(state->output.value, HANDLE_FLAG_INHERIT, 0));
        input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check_host(input.value != INVALID_HANDLE_VALUE);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = input.value;
        startup.hStdOutput = startup.hStdError = writer.value;
        flags |= CREATE_SUSPENDED;
    }
    PROCESS_INFORMATION info{};
    check_host(CreateProcessW(cmd.program.c_str(), line.data(), nullptr, nullptr, supervised, flags,
                              env.data(), cmd.directory.c_str(), &startup, &info));
    state->process.value = info.hProcess;
    Handle thread(info.hThread);
    if (supervised) {
        // Attach before executing any worker code, so no descendant can escape
        if (!AssignProcessToJobObject(state->job.value, info.hProcess)
            || ResumeThread(info.hThread) == DWORD(-1)) {
            auto code = GetLastError();
            TerminateProcess(info.hProcess, 1);
            WaitForSingleObject(info.hProcess, 10000);
            throw std::system_error(code, std::system_category());
        }
    }
}

Child::Child(Child &&) noexcept = default;
Child &Child::operator=(Child &&) noexcept = default;
Child::~Child() = default;

std::optional<int> Child::poll()
{
    auto status = WaitForSingleObject(state->process.value, 0);
    if (status == WAIT_TIMEOUT)
        return std::nullopt;
    check_host(status == WAIT_OBJECT_0);
    DWORD code;
    check_host(GetExitCodeProcess(state->process.value, &code));
    state->stop();
    return static_cast<int>(code);
}

size_t Child::read(char *buffer, size_t capacity)
{
    DWORD available = 0, copied = 0;
    if (!PeekNamedPipe(state->output.value, nullptr, 0, nullptr, &available, nullptr)) {
        if (GetLastError() == ERROR_BROKEN_PIPE)
            return 0;
        check_host(false);
    }
    if (available)
        check_host(ReadFile(state->output.value, buffer, std::min<DWORD>(available, capacity),
                            &copied, nullptr));
    return copied;
}

Path executable_path()
{
    std::vector<wchar_t> buffer(32768);
    DWORD n = GetModuleFileNameW(nullptr, buffer.data(), buffer.size());
    check_host(n != 0 && n < buffer.size());
    return Path(buffer.data());
}

bool running_in(const Path &directory)
{
    std::vector<DWORD> ids(1024);
    DWORD bytes = 0;
    while (true) {
        check_host(K32EnumProcesses(ids.data(), ids.size() * sizeof(DWORD), &bytes));
        if (bytes < ids.size() * sizeof(DWORD))
            break;
        if (ids.size() >= 65536)
            fail("too_many_processes");
        ids.resize(ids.size() * 2);
    }
    std::vector<wchar_t> buffer(32768);
    ids.resize(bytes / sizeof(DWORD));
    for (auto pid : ids) {
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        DWORD length = buffer.size();
        if (process.value && QueryFullProcessImageNameW(process.value, 0, buffer.data(), &length)
            && within(Path(buffer.data()), directory))
            return true;
    }
    return false;
}

bool executable(const Path &path)
{
    return fs::is_regular_file(path);
}

void open_directory(const Path &path)
{
    make_dirs(path);
    if (reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL))
        <= 32)
        io_error(path);
}

std::string platform_version()
{
    wchar_t build[32]{};
    DWORD size = sizeof build;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                     L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &size)
        != ERROR_SUCCESS)
        return "unknown";
    return utf8(Path(build));
}

} // namespace launcher
