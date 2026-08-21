#include <catch_amalgamated.hpp>
#include <windows.h>

#include "global_mount.hpp"

TEST_CASE("global mount validates WinFsp NT targets", "[global-mount]")
{
    CHECK(is_nt_device_target(L"\\Device\\Volume{abc}"));
    CHECK(is_nt_device_target(L"\\Device\\NamedPipe\\x"));
    CHECK_FALSE(is_nt_device_target(L"Z:"));
    CHECK_FALSE(is_nt_device_target(L"\\DosDevices\\Z:"));
}

TEST_CASE("global mount removal uses exact raw target flags", "[global-mount]")
{
    CHECK((kGlobalRemoveFlags & DDD_REMOVE_DEFINITION) != 0);
    CHECK((kGlobalRemoveFlags & DDD_EXACT_MATCH_ON_REMOVE) != 0);
    CHECK((kGlobalRemoveFlags & DDD_RAW_TARGET_PATH) != 0);
}
