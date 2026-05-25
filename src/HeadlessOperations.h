#pragma once

#include <string>
#include <vector>

namespace FitSync {

enum class FitSyncRunMode {
    Sync,
    Replay,
    Refresh,
    Bootstrap,
};

struct FitSyncCommandLineOptions
{
    FitSyncRunMode mode = FitSyncRunMode::Sync;
    bool show_help = false;
    bool daemon_mode = false;
    bool all_files = false;
    std::string pid_file = "/run/garmin-endurain-importer/garmin-endurain-importer.pid";
    std::vector<std::string> directories;
};

FitSyncCommandLineOptions ParseFitSyncCommandLine(const std::vector<std::string> &args);
std::string BuildFitSyncHelpText(const std::string &program_name);

} // namespace FitSync