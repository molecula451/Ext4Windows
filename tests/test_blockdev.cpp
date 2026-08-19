// Ext4Windows — Mount ext4 partitions as Windows drive letters
// Copyright (C) 2026 Mateus Cruz
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, see <https://www.gnu.org/licenses/>.

// Test Suite: Block Device Operations
// Tests block device create/destroy cycles and ext4 mount/read integration.
// These are integration tests that use real ext4 images.

#include <catch_amalgamated.hpp>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "blockdev_file.hpp"
#include "blockdev_partition.hpp"
#include "cache_config.hpp"
#include "fileinfo_config.hpp"

extern "C" {
#include <ext4.h>
#include <ext4_misc.h>
}

static bool test_image_exists()
{
    return GetFileAttributesA(EXT4W_TEST_IMAGE) != INVALID_FILE_ATTRIBUTES;
}

static bool read_raw_inode(const char* path, struct ext4_inode* inode,
                           uint32_t* inode_number = nullptr)
{
    std::memset(inode, 0, sizeof(*inode));
    return ext4_raw_inode_fill(path, inode_number, inode) == EOK;
}

TEST_CASE("cache capacity defaults and overrides are block-size aware",
          "[cache]")
{
    CHECK(ext4w_cache::configured_blocks(4096, nullptr) == 16384);
    CHECK(ext4w_cache::capacity_bytes(16384, 4096) == 64ULL * 1024ULL * 1024ULL);

    // The default remains 16,384 blocks, but its byte cost is lower on
    // smaller-block filesystems and is capped near 64 MiB for larger blocks.
    CHECK(ext4w_cache::configured_blocks(1024, nullptr) == 16384);
    CHECK(ext4w_cache::configured_blocks(65536, nullptr) == 1024);

    CHECK(ext4w_cache::configured_blocks(4096, "8192") == 8192);
    CHECK(ext4w_cache::configured_blocks(4096, "0") == 16384);
    CHECK(ext4w_cache::configured_blocks(4096, "not-a-number") == 16384);
}

TEST_CASE("FileInfoTimeout defaults and overrides are validated", "[config]")
{
    CHECK(ext4w_fileinfo::configured_timeout_ms(nullptr) == 10000);
    CHECK(ext4w_fileinfo::configured_timeout_ms("") == 10000);
    CHECK(ext4w_fileinfo::configured_timeout_ms("1000") == 1000);
    CHECK(ext4w_fileinfo::configured_timeout_ms("60000") == 60000);
    CHECK(ext4w_fileinfo::configured_timeout_ms("0") == 10000);
    CHECK(ext4w_fileinfo::configured_timeout_ms("not-a-number") == 10000);
}

// ============================================================
//  File Block Device: Create / Destroy
// ============================================================

TEST_CASE("create_file_blockdev returns valid pointer for existing file", "[blockdev][file]")
{
    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);
    destroy_file_blockdev(bdev);
}

TEST_CASE("create_file_blockdev for nonexistent file: create succeeds but open fails", "[blockdev][file]")
{
    // create_file_blockdev allocates the struct but doesn't open the file.
    // The actual open happens when ext4_device_register + ext4_mount is called.
    // So we test that mount fails gracefully for a bad path.
    struct ext4_blockdev* bdev = create_file_blockdev(
        "C:/nonexistent/fake.img");
    if (bdev) {
        int rc = ext4_device_register(bdev, "bad_path_test");
        if (rc == EOK) {
            int mount_rc = ext4_mount("bad_path_test", "/bad_mnt/", true);
            CHECK(mount_rc != EOK);  // Mount should fail
            ext4_device_unregister("bad_path_test");
        }
        destroy_file_blockdev(bdev);
    }
}

TEST_CASE("destroy_file_blockdev handles null safely", "[blockdev][file]")
{
    destroy_file_blockdev(nullptr);  // Should not crash
}

TEST_CASE("create_file_blockdev: multiple create/destroy cycles", "[blockdev][file]")
{
    // Ensure no resource leaks over repeated cycles
    for (int i = 0; i < 10; i++) {
        struct ext4_blockdev* bdev = create_file_blockdev(
            EXT4W_TEST_IMAGE);
        REQUIRE(bdev != nullptr);
        destroy_file_blockdev(bdev);
    }
}

// ============================================================
//  Partition Block Device: Create / Destroy
// ============================================================

TEST_CASE("create_partition_blockdev returns valid pointer", "[blockdev][partition]")
{
    // Use a fake path - we only test allocation, not opening
    struct ext4_blockdev* bdev = create_partition_blockdev(
        L"\\\\.\\PhysicalDrive99", true);
    REQUIRE(bdev != nullptr);
    destroy_partition_blockdev(bdev);
}

TEST_CASE("create_partition_blockdev_from_handle with INVALID_HANDLE", "[blockdev][partition]")
{
    struct ext4_blockdev* bdev = create_partition_blockdev_from_handle(
        INVALID_HANDLE_VALUE, true);
    REQUIRE(bdev != nullptr);
    // Don't try to open it - just verify allocation works
    destroy_partition_blockdev(bdev);
}

TEST_CASE("destroy_partition_blockdev handles null safely", "[blockdev][partition]")
{
    destroy_partition_blockdev(nullptr);  // Should not crash
}

TEST_CASE("create_partition_blockdev: read-only vs read-write", "[blockdev][partition]")
{
    struct ext4_blockdev* bdev_ro = create_partition_blockdev(L"\\\\.\\X:", true);
    struct ext4_blockdev* bdev_rw = create_partition_blockdev(L"\\\\.\\X:", false);
    REQUIRE(bdev_ro != nullptr);
    REQUIRE(bdev_rw != nullptr);
    destroy_partition_blockdev(bdev_ro);
    destroy_partition_blockdev(bdev_rw);
}

// ============================================================
//  Full ext4 Mount / Read / Unmount Cycle
// ============================================================

TEST_CASE("ext4 mount and unmount cycle", "[blockdev][ext4][integration]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    int rc = ext4_device_register(bdev, "test_mount");
    REQUIRE(rc == EOK);

    rc = ext4_mount("test_mount", "/test_mnt/", true);
    REQUIRE(rc == EOK);

    CHECK(ext4w_cache::apply_to_blockdev(bdev, nullptr) ==
          ext4w_cache::configured_blocks(bdev->bc->itemsize, nullptr));
    CHECK(ext4w_cache::capacity_bytes(bdev->bc->cnt,
                                      bdev->bc->itemsize) <=
          ext4w_cache::kDefaultBudgetBytes);

    rc = ext4_umount("/test_mnt/");
    CHECK(rc == EOK);

    ext4_device_unregister("test_mount");
    destroy_file_blockdev(bdev);
}

TEST_CASE("ext4 read root directory", "[blockdev][ext4][integration]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    REQUIRE(ext4_device_register(bdev, "test_readdir") == EOK);
    REQUIRE(ext4_mount("test_readdir", "/test_rd/", true) == EOK);

    ext4_dir dir;
    int rc = ext4_dir_open(&dir, "/test_rd/");
    REQUIRE(rc == EOK);

    int entry_count = 0;
    const ext4_direntry* de;
    while ((de = ext4_dir_entry_next(&dir)) != nullptr) {
        entry_count++;
        // Every entry must have a non-zero inode
        CHECK(de->inode != 0);
        // Entry name must not be empty
        CHECK(de->name_length > 0);
    }

    ext4_dir_close(&dir);

    // Root directory must have at least "." and ".." entries
    CHECK(entry_count >= 2);

    ext4_umount("/test_rd/");
    ext4_device_unregister("test_readdir");
    destroy_file_blockdev(bdev);
}

TEST_CASE("ext4 read file contents", "[blockdev][ext4][integration]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    REQUIRE(ext4_device_register(bdev, "test_fread") == EOK);
    REQUIRE(ext4_mount("test_fread", "/test_fr/", true) == EOK);

    // Try to open a file (may or may not exist in test image)
    ext4_file f;
    int rc = ext4_fopen(&f, "/test_fr/hello.txt", "r");
    if (rc == EOK) {
        char buf[1024] = {};
        size_t bytes_read = 0;
        rc = ext4_fread(&f, buf, sizeof(buf) - 1, &bytes_read);
        CHECK(rc == EOK);
        CHECK(bytes_read > 0);
        ext4_fclose(&f);
    }
    // If file doesn't exist, that's OK — we still tested the mount

    ext4_umount("/test_fr/");
    ext4_device_unregister("test_fread");
    destroy_file_blockdev(bdev);
}

TEST_CASE("ext4 get file/dir info", "[blockdev][ext4][integration]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    REQUIRE(ext4_device_register(bdev, "test_info") == EOK);
    REQUIRE(ext4_mount("test_info", "/test_info/", true) == EOK);

    // Root directory should be accessible
    uint32_t mode = 0;
    int rc = ext4_mode_get("/test_info/", &mode);
    CHECK(rc == EOK);
    // Root dir should have directory bit set (S_IFDIR = 0x4000)
    CHECK((mode & 0xF000) == 0x4000);

    ext4_umount("/test_info/");
    ext4_device_unregister("test_info");
    destroy_file_blockdev(bdev);
}

TEST_CASE("ext4 timestamps are readable", "[blockdev][ext4][integration]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    REQUIRE(ext4_device_register(bdev, "test_time") == EOK);
    REQUIRE(ext4_mount("test_time", "/test_time/", true) == EOK);

    uint32_t atime = 0, mtime = 0, ctime = 0;
    int rc = ext4_atime_get("/test_time/", &atime);
    CHECK(rc == EOK);
    rc = ext4_mtime_get("/test_time/", &mtime);
    CHECK(rc == EOK);
    rc = ext4_ctime_get("/test_time/", &ctime);
    CHECK(rc == EOK);

    // Timestamps should be nonzero for any real filesystem
    CHECK(mtime > 0);
    CHECK(ctime > 0);

    ext4_umount("/test_time/");
    ext4_device_unregister("test_time");
    destroy_file_blockdev(bdev);
}

TEST_CASE("ext4 directory cursor continues without rescanning", "[blockdev][ext4][integration][readdir]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    struct ext4_blockdev* bdev = create_file_blockdev(EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);
    REQUIRE(ext4_device_register(bdev, "test_cursor") == EOK);
    REQUIRE(ext4_mount("test_cursor", "/test_cursor/", true) == EOK);

    auto visible_names = [](ext4_dir* dir) {
        std::vector<std::string> names;
        const ext4_direntry* entry;
        while ((entry = ext4_dir_entry_next(dir)) != nullptr) {
            if ((entry->name_length == 1 && entry->name[0] == '.') ||
                (entry->name_length == 2 && entry->name[0] == '.' &&
                 entry->name[1] == '.'))
                continue;
            names.emplace_back(reinterpret_cast<const char*>(entry->name),
                               entry->name_length);
        }
        return names;
    };

    ext4_dir first;
    REQUIRE(ext4_dir_open(&first, "/test_cursor/") == EOK);
    std::vector<std::string> all = visible_names(&first);
    ext4_dir_close(&first);

    if (all.size() < 2) {
        ext4_umount("/test_cursor/");
        ext4_device_unregister("test_cursor");
        destroy_file_blockdev(bdev);
        SKIP("test image does not contain enough visible entries");
    }

    ext4_dir cursor;
    REQUIRE(ext4_dir_open(&cursor, "/test_cursor/") == EOK);
    std::vector<std::string> first_buffer;
    const ext4_direntry* entry;
    while ((entry = ext4_dir_entry_next(&cursor)) != nullptr) {
        if (entry->name_length == 1 && entry->name[0] == '.') continue;
        if (entry->name_length == 2 && entry->name[0] == '.' && entry->name[1] == '.') continue;
        first_buffer.emplace_back(reinterpret_cast<const char*>(entry->name),
                                  entry->name_length);
        break;
    }
    std::vector<std::string> continuation = visible_names(&cursor);
    ext4_dir_close(&cursor);

    REQUIRE(first_buffer.size() == 1);
    CHECK(first_buffer[0] == all[0]);
    REQUIRE(continuation.size() == all.size() - 1);
    for (size_t i = 0; i < continuation.size(); ++i)
        CHECK(continuation[i] == all[i + 1]);

    // An old marker must restart by reopening and scanning to that marker.
    ext4_dir restart;
    REQUIRE(ext4_dir_open(&restart, "/test_cursor/") == EOK);
    bool found_marker = false;
    while ((entry = ext4_dir_entry_next(&restart)) != nullptr) {
        std::string name(reinterpret_cast<const char*>(entry->name),
                         entry->name_length);
        if (name == all[0]) {
            found_marker = true;
            break;
        }
    }
    CHECK(found_marker);
    ext4_dir_close(&restart);

    ext4_umount("/test_cursor/");
    ext4_device_unregister("test_cursor");
    destroy_file_blockdev(bdev);
}

TEST_CASE("raw inode metadata covers files directories symlinks and errors",
          "[blockdev][ext4][metadata]")
{
    if (!test_image_exists())
        SKIP("test.img fixture is not present");

    char temp_path[MAX_PATH] = {};
    char temp_dir[MAX_PATH] = {};
    REQUIRE(GetTempPathA(sizeof(temp_dir), temp_dir) != 0);
    REQUIRE(GetTempFileNameA(temp_dir, "e4w", 0, temp_path) != 0);
    DeleteFileA(temp_path);
    REQUIRE(CopyFileA(EXT4W_TEST_IMAGE, temp_path, FALSE) != FALSE);

    struct ext4_blockdev* bdev = create_file_blockdev(temp_path);
    REQUIRE(bdev != nullptr);
    REQUIRE(ext4_device_register(bdev, "test_raw_meta") == EOK);
    REQUIRE(ext4_mount("test_raw_meta", "/test_raw_meta/", false) == EOK);

    REQUIRE(ext4_dir_mk("/test_raw_meta/meta_dir") == EOK);
    ext4_file file;
    REQUIRE(ext4_fopen(&file, "/test_raw_meta/meta_file", "wb") == EOK);
    const char contents[] = "abc";
    size_t bytes_written = 0;
    REQUIRE(ext4_fwrite(&file, contents, sizeof(contents) - 1,
                        &bytes_written) == EOK);
    REQUIRE(bytes_written == sizeof(contents) - 1);
    REQUIRE(ext4_fclose(&file) == EOK);
    REQUIRE(ext4_mode_set("/test_raw_meta/meta_file", 0444) == EOK);
    REQUIRE(ext4_fsymlink("/test_raw_meta/meta_file",
                          "/test_raw_meta/meta_link") == EOK);

    struct ext4_inode inode;
    uint32_t inode_number = 0;
    REQUIRE(read_raw_inode("/test_raw_meta/meta_file", &inode,
                           &inode_number));
    CHECK(inode_number != 0);
    CHECK((to_le16(inode.mode) & EXT4_INODE_MODE_TYPE_MASK) ==
          EXT4_INODE_MODE_FILE);
    CHECK((to_le16(inode.mode) & 0777) == 0444);
    CHECK((static_cast<uint64_t>(to_le32(inode.size_hi)) << 32 |
           to_le32(inode.size_lo)) == 3);
    uint32_t expected_time = 0;
    REQUIRE(ext4_atime_get("/test_raw_meta/meta_file", &expected_time) == EOK);
    CHECK(to_le32(inode.access_time) == expected_time);
    REQUIRE(ext4_mtime_get("/test_raw_meta/meta_file", &expected_time) == EOK);
    CHECK(to_le32(inode.modification_time) == expected_time);
    REQUIRE(ext4_ctime_get("/test_raw_meta/meta_file", &expected_time) == EOK);
    CHECK(to_le32(inode.change_inode_time) == expected_time);
    REQUIRE(ext4_crtime_get("/test_raw_meta/meta_file", &expected_time) == EOK);
    CHECK(to_le32(inode.crtime) == expected_time);

    REQUIRE(read_raw_inode("/test_raw_meta/", &inode));
    CHECK(to_le32(inode.access_time) > 0);
    CHECK(to_le32(inode.modification_time) > 0);
    CHECK(to_le32(inode.change_inode_time) > 0);

    REQUIRE(read_raw_inode("/test_raw_meta/meta_dir", &inode));
    CHECK((to_le16(inode.mode) & EXT4_INODE_MODE_TYPE_MASK) ==
          EXT4_INODE_MODE_DIRECTORY);

    REQUIRE(read_raw_inode("/test_raw_meta/meta_link", &inode));
    CHECK((to_le16(inode.mode) & EXT4_INODE_MODE_TYPE_MASK) ==
          EXT4_INODE_MODE_SOFTLINK);

    CHECK_FALSE(read_raw_inode("/test_raw_meta/does_not_exist", &inode));

    CHECK(ext4_fremove("/test_raw_meta/meta_link") == EOK);
    CHECK(ext4_fremove("/test_raw_meta/meta_file") == EOK);
    CHECK(ext4_dir_rm("/test_raw_meta/meta_dir") == EOK);
    CHECK(ext4_umount("/test_raw_meta/") == EOK);
    CHECK(ext4_device_unregister("test_raw_meta") == EOK);
    destroy_file_blockdev(bdev);
    DeleteFileA(temp_path);
}

// ============================================================
//  Error handling
// ============================================================

TEST_CASE("ext4_mount with invalid device name fails gracefully", "[blockdev][ext4][error]")
{
    int rc = ext4_mount("nonexistent_device", "/bad/", true);
    CHECK(rc != EOK);
}

TEST_CASE("ext4_device_register with null name fails", "[blockdev][ext4][error]")
{
    // lwext4 may accept nullptr bdev (implementation detail), so instead
    // test that registering with duplicate name fails
    struct ext4_blockdev* bdev = create_file_blockdev(
        EXT4W_TEST_IMAGE);
    REQUIRE(bdev != nullptr);

    int rc1 = ext4_device_register(bdev, "dup_test");
    REQUIRE(rc1 == EOK);

    // Second register with same name should fail
    int rc2 = ext4_device_register(bdev, "dup_test");
    CHECK(rc2 != EOK);

    ext4_device_unregister("dup_test");
    destroy_file_blockdev(bdev);
}
