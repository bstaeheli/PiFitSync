#include "Endurain.h"
#include "Storage.h"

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

void TestIsMonitoringFileType()
{
    using namespace FitSync;
    Assert(IsMonitoringFileType(FST_MONITORING_A), "FST_MONITORING_A should be monitoring");
    Assert(IsMonitoringFileType(FST_MONITORING_DAILY), "FST_MONITORING_DAILY should be monitoring");
    Assert(IsMonitoringFileType(FST_MONITORING_B), "FST_MONITORING_B should be monitoring");
    Assert(!IsMonitoringFileType(FST_ACTIVITY), "FST_ACTIVITY should not be monitoring");
    Assert(!IsMonitoringFileType(FST_WORKOUT), "FST_WORKOUT should not be monitoring");
    Assert(!IsMonitoringFileType(FST_COURSE), "FST_COURSE should not be monitoring");
    Assert(!IsMonitoringFileType(FST_DEVICE), "FST_DEVICE should not be monitoring");
}

void TestIsEndurainUploadEligible()
{
    using namespace FitSync;
    Assert(IsEndurainUploadEligible(FST_ACTIVITY), "FST_ACTIVITY should be upload eligible");
    Assert(IsEndurainUploadEligible(FST_MONITORING_A), "FST_MONITORING_A should be upload eligible");
    Assert(IsEndurainUploadEligible(FST_MONITORING_DAILY), "FST_MONITORING_DAILY should be upload eligible");
    Assert(IsEndurainUploadEligible(FST_MONITORING_B), "FST_MONITORING_B should be upload eligible");
    Assert(!IsEndurainUploadEligible(FST_WORKOUT), "FST_WORKOUT should not be upload eligible");
    Assert(!IsEndurainUploadEligible(FST_COURSE), "FST_COURSE should not be upload eligible");
    Assert(!IsEndurainUploadEligible(FST_DEVICE), "FST_DEVICE should not be upload eligible");
    Assert(!IsEndurainUploadEligible(FST_SPORT), "FST_SPORT should not be upload eligible");
}

void TestFileTypeName()
{
    using namespace FitSync;
    Assert(std::string(FileTypeName(FST_ACTIVITY)) == "Activity", "Activity type name mismatch");
    Assert(std::string(FileTypeName(FST_MONITORING_A)) == "Monitoring", "Monitoring A type name mismatch");
    Assert(std::string(FileTypeName(FST_MONITORING_DAILY)) == "Monitoring", "Monitoring Daily type name mismatch");
    Assert(std::string(FileTypeName(FST_MONITORING_B)) == "Monitoring", "Monitoring B type name mismatch");
    Assert(std::string(FileTypeName(FST_WORKOUT)) == "Workout", "Workout type name mismatch");
}

void TestUploadStateStoreDeduplicatesMonitoringRecords()
{
    EndurainUploadStateStore store = EndurainUploadStateStore::OpenInMemory();
    const EndurainUploadRecord record = {123456u, 1700000000, 15, "monitoring.fit"};
    Assert(!store.HasUploaded(record), "monitoring record should not exist before insert");
    store.MarkUploaded(record);
    Assert(store.HasUploaded(record), "monitoring record should exist after insert");
}

void TestUploadStateStoreDistinguishesActivityFromMonitoring()
{
    EndurainUploadStateStore store = EndurainUploadStateStore::OpenInMemory();
    const EndurainUploadRecord activity_record = {123456u, 1700000000, 4, "2024-01-01.fit"};
    const EndurainUploadRecord monitoring_record = {123456u, 1700000000, 15, "2024-01-01.fit"};

    store.MarkUploaded(activity_record);

    Assert(store.HasUploaded(activity_record), "activity record should exist");
    Assert(!store.HasUploaded(monitoring_record),
        "monitoring record should NOT match activity record with same serial/time/name but different type");

    store.MarkUploaded(monitoring_record);
    Assert(store.HasUploaded(monitoring_record), "monitoring record should exist after insert");
    Assert(store.HasUploaded(activity_record), "activity record should still exist");
}

} // namespace

int main()
{
    TestParseEndurainConfigTextDefaults();
    TestLoadEndurainConfigRejectsWorldReadableFile();
    TestUploadStateStoreDeduplicatesRecords();
    TestParseEndurainAccessToken();
    TestIsMonitoringFileType();
    TestIsEndurainUploadEligible();
    TestFileTypeName();
    TestUploadStateStoreDeduplicatesMonitoringRecords();
    TestUploadStateStoreDistinguishesActivityFromMonitoring();
    std::cout << "Endurain tests passed\n";
    return 0;
}