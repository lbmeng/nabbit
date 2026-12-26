#include "download.h"

#include <winhttp.h>

namespace launcher {
namespace {

struct Internet {
    HINTERNET handle;
    explicit Internet(HINTERNET h) : handle(h)
    {
        check_host(handle != nullptr);
    }
    ~Internet()
    {
        WinHttpCloseHandle(handle);
    }
    Internet(const Internet &) = delete;
};

} // namespace

void https_get(const std::string &url, uint64_t offset, const WriteBlock &write, const Check &check)
{
    if (!url.starts_with("https://"))
        fail("invalid_inventory");
    auto slash = url.find('/', 8);
    if (slash == url.npos)
        fail("invalid_inventory");
    auto host = path_of(url.substr(8, slash - 8)).wstring();
    auto path = path_of(url.substr(slash)).wstring();
    Internet session(WinHttpOpen(download_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    constexpr int connect_ms = connect_timeout_seconds * 1000;
    constexpr int transfer_ms = transfer_timeout_seconds * 1000;
    check_host(
        WinHttpSetTimeouts(session.handle, connect_ms, connect_ms, transfer_ms, transfer_ms));
    Internet server(WinHttpConnect(session.handle, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    Internet request(WinHttpOpenRequest(server.handle, L"GET", path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE));
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    check_host(
        WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy));
    std::wstring range;
    if (offset)
        range = L"Range: bytes=" + std::to_wstring(offset) + L"-\r\n";
    check();
    check_host(
        WinHttpSendRequest(request.handle, range.c_str(), DWORD(range.size()), nullptr, 0, 0, 0));
    check_host(WinHttpReceiveResponse(request.handle, nullptr));
    DWORD code, size = sizeof code;
    check_host(WinHttpQueryHeaders(request.handle,
                                   WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                   &code, &size, WINHTTP_NO_HEADER_INDEX));
    if (offset && (code == 200 || code == 416))
        throw RestartDownload{};
    if (code != (offset ? 206u : 200u))
        throw std::runtime_error(std::string(tr("download_failed")) + " HTTP "
                                 + std::to_string(code));
    char buffer[65536];
    for (;;) {
        check();
        DWORD length;
        check_host(WinHttpReadData(request.handle, buffer, sizeof buffer, &length));
        if (!length)
            return;
        write(buffer, length);
    }
}

} // namespace launcher
