// Runtime configuration for WinFsp metadata cache timeouts.
#pragma once

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace ext4w_fileinfo {

constexpr uint32_t kDefaultTimeoutMs = 10000;

// Parse EXT4W_FILEINFO_TIMEOUT_MS. Invalid, empty, or zero values use the
// production default rather than disabling metadata caching accidentally.
inline uint32_t configured_timeout_ms(const char* environment_value)
{
    if (!environment_value || *environment_value == '\0')
        return kDefaultTimeoutMs;

    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed =
        std::strtoull(environment_value, &end, 10);
    if (errno != 0 || end == environment_value || *end != '\0' ||
        parsed == 0 || parsed > std::numeric_limits<uint32_t>::max())
        return kDefaultTimeoutMs;

    return static_cast<uint32_t>(parsed);
}

} // namespace ext4w_fileinfo
