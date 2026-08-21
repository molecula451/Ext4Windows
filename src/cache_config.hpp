// Runtime configuration for the lwext4 block-cache capacity.
#pragma once

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>

extern "C" {
#include <ext4_blockdev.h>
}

namespace ext4w_cache {

constexpr uint32_t kDefaultBlocks = 16384;
constexpr uint64_t kDefaultBudgetBytes = 64ULL * 1024ULL * 1024ULL;

// Parse EXT4W_CACHE_BLOCKS and return a safe default when it is absent or
// malformed. An explicit override is honored; the production default is
// capped to approximately 64 MiB based on the filesystem block size.
inline uint32_t configured_blocks(uint32_t block_size,
                                  const char* environment_value)
{
    uint64_t requested = kDefaultBlocks;
    const bool has_override = environment_value && *environment_value != '\0';
    bool valid_override = false;

    if (has_override) {
        char* end = nullptr;
        errno = 0;
        const unsigned long long parsed =
            std::strtoull(environment_value, &end, 10);
        if (errno != 0 || end == environment_value || *end != '\0' ||
            parsed == 0 || parsed > std::numeric_limits<uint32_t>::max()) {
            requested = kDefaultBlocks;
        } else {
            requested = parsed;
            valid_override = true;
        }
    }

    if (!valid_override && block_size != 0) {
        uint64_t budget_blocks = kDefaultBudgetBytes / block_size;
        if (budget_blocks == 0)
            budget_blocks = 1;
        if (requested > budget_blocks)
            requested = budget_blocks;
    }

    return static_cast<uint32_t>(requested);
}

inline uint64_t capacity_bytes(uint32_t blocks, uint32_t block_size)
{
    return static_cast<uint64_t>(blocks) * block_size;
}

inline uint32_t apply_to_blockdev(struct ext4_blockdev* bdev,
                                  const char* environment_value)
{
    if (!bdev || !bdev->bc)
        return 0;

    const uint32_t blocks = configured_blocks(bdev->bc->itemsize,
                                              environment_value);
    bdev->bc->cnt = blocks;
    return blocks;
}

} // namespace ext4w_cache
