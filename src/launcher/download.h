#pragma once

#include "files.h"

namespace launcher {

inline constexpr HostChar download_agent[] = HOST_PATH("NabbitLauncher");
inline constexpr long connect_timeout_seconds = 15;
inline constexpr long transfer_timeout_seconds = 30;

using WriteBlock = std::function<void(const char *, size_t)>;
using Transfer =
    std::function<void(const std::string &, uint64_t, const WriteBlock &, const Check &)>;

struct RestartDownload {};
void https_get(const std::string &url, uint64_t offset, const WriteBlock &write,
               const Check &check);

void fetch_inputs(const Json &inputs, const Path &directory, const Path &offline,
                  const Notify &notify, const Check &check, const Transfer &transfer = https_get);

} // namespace launcher
