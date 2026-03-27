#include "Endurain.h"

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>

using namespace FitSync;

namespace {

void Assert(bool condition, const std::string &message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void TestParseEndurainConfigTextDefaults()
{
    const std::string content =
        "endurain_url=https://endurain.example\n"
        "endurain_username=test-user\n"
        "endurain_password=secret\n";

    const EndurainConfig config = ParseEndurainConfigText(content);
    Assert(config.base_url == "https://endurain.example", "base URL mismatch");
    Assert(config.username == "test-user", "username mismatch");
    Assert(config.password == "secret", "password mismatch");
    Assert(config.enabled, "enabled should default to true");
    Assert(config.verify_tls, "verify_tls should default to true");
}

void TestLoadEndurainConfigRejectsWorldReadableFile()
{
    const std::string path = "/tmp/fit-sync-endurain-permissions.conf";
    {
        std::ofstream out(path.c_str());
        out << "endurain_url=https://endurain.example\n";
        out << "endurain_username=test-user\n";
        out << "endurain_password=secret\n";
    }
    ::chmod(path.c_str(), 0644);

    bool rejected = false;
    try {
        (void)LoadEndurainConfig(path);
    }
    catch (const std::exception &) {
        rejected = true;
    }

    std::remove(path.c_str());
    Assert(rejected, "world-readable config should be rejected");
}

void TestUploadStateStoreDeduplicatesRecords()
{
    EndurainUploadStateStore store = EndurainUploadStateStore::OpenInMemory();
    const EndurainUploadRecord record = {123456u, 1700000000, 4, "activity.fit"};
    Assert(!store.HasUploaded(record), "record should not exist before insert");
    store.MarkUploaded(record);
    Assert(store.HasUploaded(record), "record should exist after insert");
}

void TestParseEndurainAccessToken()
{
    const std::string token = ParseEndurainAccessToken("{\"access_token\":\"abc123\"}");
    Assert(token == "abc123", "access token mismatch");
}

}

int main()
{
    TestParseEndurainConfigTextDefaults();
    TestLoadEndurainConfigRejectsWorldReadableFile();
    TestUploadStateStoreDeduplicatesRecords();
    TestParseEndurainAccessToken();
    std::cout << "Endurain tests passed\n";
    return 0;
}