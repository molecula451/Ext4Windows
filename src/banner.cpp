#include <cstdio>
#include "banner.hpp"

void Banner::print_banner()
{
    printf("\n");
    printf("  ___________         __     _____  __      __.__            .___\n");
    printf("  \\_   _____/__  ____/  |_  /  |  |/  \\    /  \\__| ____    __| _/______  _  ________\n");
    printf("   |    __)_\\  \\/  /\\   __\\/   |  |\\   \\/\\/   /  |/    \\  / __ |/  _ \\ \\/ \\/ /  ___/\n");
    printf("   |        \\>    <  |  | /    ^   /\\        /|  |   |  \\/ /_/ (  <_> )     /\\___ \\\n");
    printf("  /_______  /__/\\_ \\ |__| \\____   |  \\__/\\  / |__|___|  /\\____ |\\____/ \\/\\_//____  >\n");
    printf("          \\/      \\/           |__|       \\/          \\/      \\/                 \\/\n");
    printf("\n");
    printf("  Mount ext4 Linux drives on Windows\n");
    printf("\n");
}

void Banner::print_welcome()
{
    print_banner();
    printf("  HOW TO USE:\n");
    printf("  1. Choose an ext4 image file (.img)\n");
    printf("  2. Pick a drive letter (or let us pick one)\n");
    printf("  3. Access your Linux files in File Explorer!\n");
    printf("\n");
    printf("  TIP: You can drag and drop a file into this window.\n");
    printf("\n");
    printf("  --------------------------------------------------------\n");
    printf("\n");
}

void Banner::print_usage()
{
    print_banner();
    printf("  USAGE:\n");
    printf("    ext4windows mount <path> [drive:] [--rw]   Mount via background server\n");
    printf("    ext4windows unmount <drive:>                Unmount a drive\n");
    printf("    ext4windows status                         Show active mounts\n");
    printf("    ext4windows quit                           Stop server and unmount all\n");
    printf("\n");
    printf("  LEGACY (blocking, no server):\n");
    printf("    ext4windows <image-file> [drive:] [--rw]   Mount and block terminal\n");
    printf("    ext4windows --scan [drive:]                Detect ext4 partitions\n");
    printf("\n");
    printf("  EXAMPLES:\n");
    printf("    ext4windows mount C:\\linux.img Z: --rw    Mount image (background)\n");
    printf("    ext4windows status                        Show what's mounted\n");
    printf("    ext4windows unmount Z:                    Unmount Z:\n");
    printf("    ext4windows C:\\linux.img Z:               Legacy blocking mode\n");
    printf("\n");
    printf("  OPTIONS:\n");
    printf("    --rw      Mount with read-write access (default: read-only)\n");
    printf("    --debug   Print detailed debug log to stderr\n");
    printf("    --scan    List ext4 partitions (legacy mode)\n");
    printf("\n");
    printf("  Run without arguments for interactive mode.\n");
    printf("\n");
}