// Lightweight, opt-in latency tracing for the WinFsp/lwext4 hot path.
#pragma once

#include "debug_log.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>

extern "C" {
#include <ext4.h>
#include <ext4_blockdev.h>
}

namespace latency_trace {

using clock = std::chrono::steady_clock;

inline bool enabled()
{
    static const bool environment_enabled = [] {
        const char* value = std::getenv("EXT4W_LATENCY_TRACE");
        return value && value[0] != '\0' && value[0] != '0';
    }();
    return environment_enabled && g_debug;
}

inline uint64_t elapsed_us(clock::time_point start)
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - start).count());
}

inline void log_line(const char* format, ...)
{
    if (!enabled())
        return;

    char message[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    static std::mutex output_mutex;
    std::lock_guard<std::mutex> lock(output_mutex);
    dbg("[LATENCY] %s", message);
}

struct CallbackScope;
inline thread_local CallbackScope* current_callback = nullptr;

struct CallbackScope {
    const char* name;
    ext4_blockdev* bdev;
    clock::time_point start;
    CallbackScope* previous = nullptr;
    uint64_t mutex_wait_us = 0;
    uint64_t fopen_us = 0;
    uint64_t fclose_us = 0;
    uint64_t fread_us = 0;
    uint32_t fopen_count = 0;
    uint32_t fclose_count = 0;
    uint32_t fread_count = 0;
    uint64_t raw_read_us = 0;
    uint64_t raw_read_blocks = 0;
    uint32_t raw_read_calls = 0;
    uint32_t dir_cursor_fast_path = 0;
    uint32_t dir_entries_scanned = 0;
    uint32_t dir_marker_rescan_entries = 0;
    uint32_t dir_reopen_count = 0;
    bool active = false;

    CallbackScope(const char* operation_name, ext4_blockdev* device)
        : name(operation_name), bdev(device)
    {
        if (!enabled())
            return;

        active = true;
        start = clock::now();
        previous = current_callback;
        current_callback = this;
    }

    ~CallbackScope()
    {
        if (!active)
            return;

        uint32_t cache_capacity = 0;
        uint32_t cache_block_size = 0;
        if (bdev && bdev->bc)
        {
            cache_capacity = bdev->bc->cnt;
            cache_block_size = bdev->bc->itemsize;
        }

        log_line(
            "callback=%s duration_us=%llu mutex_wait_us=%llu "
            "ext4_fopen_us=%llu ext4_fopen_calls=%u "
            "ext4_fclose_us=%llu ext4_fclose_calls=%u "
            "ext4_fread_us=%llu ext4_fread_calls=%u "
            "raw_read_us=%llu raw_read_calls=%u raw_read_blocks=%llu "
            "dir_cursor_fast_path=%u dir_entries_scanned=%u "
            "dir_marker_rescan_entries=%u dir_reopen_count=%u "
            "lwext4_bread_calls=%u cache_capacity_blocks=%u "
            "cache_block_size_bytes=%u cache_capacity_bytes=%llu "
            "cache_hits=unavailable cache_misses=unavailable",
            name,
            static_cast<unsigned long long>(elapsed_us(start)),
            static_cast<unsigned long long>(mutex_wait_us),
            static_cast<unsigned long long>(fopen_us), fopen_count,
            static_cast<unsigned long long>(fclose_us), fclose_count,
            static_cast<unsigned long long>(fread_us), fread_count,
            static_cast<unsigned long long>(raw_read_us), raw_read_calls,
            static_cast<unsigned long long>(raw_read_blocks),
            dir_cursor_fast_path, dir_entries_scanned,
            dir_marker_rescan_entries, dir_reopen_count,
            raw_read_calls, cache_capacity, cache_block_size,
            static_cast<unsigned long long>(cache_capacity) * cache_block_size);

        current_callback = previous;
    }
};

class TimedMutexLock {
public:
    explicit TimedMutexLock(std::mutex& mutex) : mutex_(mutex)
    {
        if (!enabled()) {
            mutex_.lock();
            return;
        }

        const auto wait_start = clock::now();
        mutex_.lock();
        if (current_callback)
            current_callback->mutex_wait_us += elapsed_us(wait_start);
    }

    ~TimedMutexLock()
    {
        mutex_.unlock();
    }

    TimedMutexLock(const TimedMutexLock&) = delete;
    TimedMutexLock& operator=(const TimedMutexLock&) = delete;

private:
    std::mutex& mutex_;
};

inline void record_raw_read(const char* backend, uint64_t duration_us,
                            uint32_t blocks, uint64_t bytes, bool success)
{
    if (!enabled())
        return;

    if (current_callback) {
        current_callback->raw_read_us += duration_us;
        current_callback->raw_read_calls++;
        current_callback->raw_read_blocks += blocks;
        return;
    }

    log_line("raw_read=%s duration_us=%llu blocks=%u bytes=%llu success=%d",
        backend, static_cast<unsigned long long>(duration_us), blocks,
        static_cast<unsigned long long>(bytes), success ? 1 : 0);
}

inline int ext4_fopen_timed(ext4_file* file, const char* path, const char* flags)
{
    if (!enabled())
        return ext4_fopen(file, path, flags);

    const auto start = clock::now();
    const int result = ext4_fopen(file, path, flags);
    const uint64_t duration = elapsed_us(start);
    if (current_callback) {
        current_callback->fopen_us += duration;
        current_callback->fopen_count++;
    } else {
        log_line("lwext4=ext4_fopen duration_us=%llu result=%d",
            static_cast<unsigned long long>(duration), result);
    }
    return result;
}

inline int ext4_fclose_timed(ext4_file* file)
{
    if (!enabled())
        return ext4_fclose(file);

    const auto start = clock::now();
    const int result = ext4_fclose(file);
    const uint64_t duration = elapsed_us(start);
    if (current_callback) {
        current_callback->fclose_us += duration;
        current_callback->fclose_count++;
    } else {
        log_line("lwext4=ext4_fclose duration_us=%llu result=%d",
            static_cast<unsigned long long>(duration), result);
    }
    return result;
}

inline int ext4_fread_timed(ext4_file* file, void* buffer, size_t size,
                            size_t* bytes_read)
{
    if (!enabled())
        return ext4_fread(file, buffer, size, bytes_read);

    const auto start = clock::now();
    const int result = ext4_fread(file, buffer, size, bytes_read);
    const uint64_t duration = elapsed_us(start);
    if (current_callback) {
        current_callback->fread_us += duration;
        current_callback->fread_count++;
    } else {
        log_line("lwext4=ext4_fread duration_us=%llu result=%d requested=%llu read=%llu",
            static_cast<unsigned long long>(duration), result,
            static_cast<unsigned long long>(size),
            static_cast<unsigned long long>(bytes_read ? *bytes_read : 0));
    }
    return result;
}

} // namespace latency_trace
