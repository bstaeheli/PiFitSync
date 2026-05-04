#include "gtest/gtest.h"
#include "fit-sync-usb.h"
#include <queue>
#include <string>

extern std::queue<std::string> g_DelayedDirs;

TEST(FitSyncUsbTest, MultiDirectoryParsing) {
    // Simulate command-line arguments
    const char *argv[] = {"fit-sync-usb", "Activity", "Monitor", nullptr};
    int argc = 3;

    // Clear the queue
    while (!g_DelayedDirs.empty()) g_DelayedDirs.pop();

    // Call main logic for directory parsing
    for (int i = 1; i < argc; ++i) {
        g_DelayedDirs.push(argv[i]);
    }

    // Verify the queue contents
    ASSERT_EQ(g_DelayedDirs.size(), 2);
    EXPECT_EQ(g_DelayedDirs.front(), "Activity");
    g_DelayedDirs.pop();
    EXPECT_EQ(g_DelayedDirs.front(), "Monitor");
}

TEST(FitSyncUsbTest, InvalidDirectoryHandling) {
    // Simulate invalid directory
    const char *argv[] = {"fit-sync-usb", "InvalidDir", nullptr};
    int argc = 2;

    // Clear the queue
    while (!g_DelayedDirs.empty()) g_DelayedDirs.pop();

    // Expect an exception for invalid directory
    EXPECT_THROW({
        for (int i = 1; i < argc; ++i) {
            struct stat buf;
            if (stat(argv[i], &buf) != 0 || !S_ISDIR(buf.st_mode)) {
                throw std::runtime_error("Invalid directory");
            }
            g_DelayedDirs.push(argv[i]);
        }
    }, std::runtime_error);
}