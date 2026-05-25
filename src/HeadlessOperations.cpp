#include "HeadlessOperations.h"

#include <sstream>
#include <stdexcept>

namespace {

using namespace FitSync;

bool IsFlag(const std::string &value, const char *short_flag, const char *long_flag)
{
    return value == short_flag || value == long_flag;
}

void RequireValue(const std::vector<std::string> &args, std::size_t index, const std::string &flag)
{
    if (index + 1 >= args.size()) {
        throw std::runtime_error("Missing value for " + flag);
    }
}

} // namespace

namespace FitSync {

FitSyncCommandLineOptions ParseFitSyncCommandLine(const std::vector<std::string> &args)
{
    FitSyncCommandLineOptions options;

    if (args.empty()) {
        return options;
    }

    bool mode_selected = false;

    for (std::size_t index = 1; index < args.size(); ++index) {
        const std::string &arg = args[index];

        if (IsFlag(arg, "-h", "--help")) {
            options.show_help = true;
            continue;
        }
        if (IsFlag(arg, "-d", "--daemon")) {
            options.daemon_mode = true;
            continue;
        }
        if (IsFlag(arg, "-a", "--all-files")) {
            options.all_files = true;
            continue;
        }
        if (IsFlag(arg, "-p", "--pid-file")) {
            RequireValue(args, index, arg);
            options.pid_file = args[++index];
            continue;
        }
        if (arg == "--endurain-login") {
            if (!mode_selected) {
                options.mode = FitSyncRunMode::Bootstrap;
                mode_selected = true;
            }
            else if (options.mode != FitSyncRunMode::Bootstrap && !options.show_help) {
                throw std::runtime_error("--endurain-login cannot be combined with another mode");
            }
            continue;
        }
        if (arg == "--replay") {
            if (!mode_selected) {
                options.mode = FitSyncRunMode::Replay;
                mode_selected = true;
            }
            else if (options.mode != FitSyncRunMode::Replay && !options.show_help) {
                throw std::runtime_error("--replay cannot be combined with another mode");
            }
            continue;
        }
        if (arg == "--refresh") {
            if (!mode_selected) {
                options.mode = FitSyncRunMode::Refresh;
                mode_selected = true;
            }
            else if (options.mode != FitSyncRunMode::Refresh && !options.show_help) {
                throw std::runtime_error("--refresh cannot be combined with another mode");
            }
            continue;
        }
        if (!arg.empty() && arg[0] == '-' && !options.show_help) {
            throw std::runtime_error("Bad option: " + arg);
        }

        options.directories.push_back(arg);
    }

    return options;
}

std::string BuildFitSyncHelpText(const std::string &program_name)
{
    std::ostringstream help;
    help
        << "NAME\n"
        << "  " << program_name << " - Garmin to Endurain Importer\n\n"
        << "SYNOPSIS\n"
        << "  " << program_name << " [OPTIONS] DIR [DIR ...]\n"
        << "  " << program_name << " --replay [ARCHIVE_DIR ...]\n"
        << "  " << program_name << " --refresh\n"
        << "  " << program_name << " --endurain-login\n\n"
        << "MODES\n"
        << "  default          Scan one or more mounted GARMIN directories and archive FIT files.\n"
        << "  --replay         Replay archived Activity FIT files to Endurain without a device.\n"
        << "                   Monitoring FIT files remain local archive only.\n"
        << "  --refresh        Refresh Endurain auth state using the persisted refresh token only.\n"
        << "  --endurain-login Perform interactive bootstrap login and persist the refresh token.\n\n"
        << "OPTIONS\n"
        << "  -h, --help              Print this help text and exit successfully.\n"
        << "  -d, --daemon            Run the default sync mode as a daemon.\n"
        << "  -a, --all-files         Copy all FIT file types, not only Activity and Monitoring.\n"
        << "  -p, --pid-file PATH     PID lock path (default: /run/garmin-endurain-importer/garmin-endurain-importer.pid).\n\n"
        << "EXAMPLES\n"
        << "  " << program_name << " /media/watch/Internal\\ Storage/GARMIN/Activity\n"
        << "  " << program_name << " --replay\n"
        << "  " << program_name << " --replay /var/lib/garmin-endurain-importer/archive\n"
        << "  " << program_name << " --refresh\n"
        << "  " << program_name << " --endurain-login\n\n"
        << "EXIT STATUS\n"
        << "  0  success\n"
        << "  1  runtime or configuration error\n";

    return help.str();
}

} // namespace FitSync