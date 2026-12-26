#include "download.h"

#if __has_include(<curl/curl.h>)
#include <curl/curl.h>
#include <dlfcn.h>
#include <exception>

namespace launcher {
namespace {

// Keep opening the launcher and playing offline independent of libcurl
struct Curl {
    void *library = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
    template <class T> T symbol(const char *name)
    {
        auto address = library ? dlsym(library, name) : nullptr;
        if (!address)
            fail("missing_curl");
        return reinterpret_cast<T>(address);
    }
    decltype(&curl_easy_init) init = symbol<decltype(init)>("curl_easy_init");
    decltype(&curl_easy_cleanup) cleanup = symbol<decltype(cleanup)>("curl_easy_cleanup");
    decltype(&curl_easy_setopt) option = symbol<decltype(option)>("curl_easy_setopt");
    decltype(&curl_easy_perform) perform = symbol<decltype(perform)>("curl_easy_perform");
    decltype(&curl_easy_strerror) error = symbol<decltype(error)>("curl_easy_strerror");
};

struct Request {
    const WriteBlock &write;
    const Check &check;
    std::exception_ptr exception;

    static size_t receive(char *data, size_t size, size_t count, void *context) noexcept
    {
        auto &self = *static_cast<Request *>(context);
        try {
            self.write(data, size * count);
            return size * count;
        } catch (...) {
            self.exception = std::current_exception();
            return 0;
        }
    }

    static int poll(void *context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept
    {
        auto &self = *static_cast<Request *>(context);
        try {
            self.check();
            return 0;
        } catch (...) {
            self.exception = std::current_exception();
            return 1;
        }
    }
};

} // namespace

void https_get(const std::string &url, uint64_t offset, const WriteBlock &write, const Check &check)
{
    static Curl api;
    std::unique_ptr<CURL, decltype(api.cleanup)> curl(api.init(), api.cleanup);
    if (!curl)
        fail("download_failed");
    Request request{write, check, {}};
    auto set = [&](CURLoption key, auto value) {
        if (api.option(curl.get(), key, value) != CURLE_OK)
            fail("download_failed");
    };
    set(CURLOPT_URL, url.c_str());
    set(CURLOPT_PROTOCOLS_STR, "https");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "https");
    set(CURLOPT_FOLLOWLOCATION, 1L);
    set(CURLOPT_MAXREDIRS, 8L);
    set(CURLOPT_FAILONERROR, 1L);
    set(CURLOPT_USERAGENT, download_agent);
    set(CURLOPT_CONNECTTIMEOUT, connect_timeout_seconds);
    set(CURLOPT_LOW_SPEED_LIMIT, 1L);
    set(CURLOPT_LOW_SPEED_TIME, transfer_timeout_seconds);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_WRITEFUNCTION, &Request::receive);
    set(CURLOPT_WRITEDATA, &request);
    set(CURLOPT_NOPROGRESS, 0L);
    set(CURLOPT_XFERINFOFUNCTION, &Request::poll);
    set(CURLOPT_XFERINFODATA, &request);
    if (offset)
        set(CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(offset));
    auto status = api.perform(curl.get());
    if (request.exception)
        std::rethrow_exception(request.exception);
    if (offset && (status == CURLE_RANGE_ERROR || status == CURLE_HTTP_RETURNED_ERROR))
        throw RestartDownload{};
    if (status != CURLE_OK)
        throw std::runtime_error(api.error(status));
}

} // namespace launcher
#else
namespace launcher {
void https_get(const std::string &, uint64_t, const WriteBlock &, const Check &)
{
    fail("missing_curl");
}
} // namespace launcher
#endif
