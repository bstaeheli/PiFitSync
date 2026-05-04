#include "LinuxUtil.h"
#include "Storage.h"
#include "Endurain.h"
#include "FitFile.h"
#include "UsbSyncWorkflow.h"

#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <utime.h>
#include <queue>
#include <iostream>
#include <sstream>
#include <syslog.h>

using namespace FitSync;

/** NOTE: for this to work, we need to add the following to /etc/rc.local
    mkdir /run/antfs-tool
    chown pi /run/antfs-tool

    note that /run is on a tmpfs on raspberrypi

 */
const char *g_PidFile = "/run/fit-sync/fit-sync-usb.pid";

bool g_DaemonMode = false;

namespace {

struct FoundFitFileId {};

class MyBuilder : public fit::FitBuilder
{
public:

    MyBuilder(fit::FitFileId &fid) : m_fid(fid)
        {
        }

    void OnFitFileId(const fit::FitFileId &m) override
        {
            m_fid = m;
            throw FoundFitFileId ();
        }

private:
    fit::FitFileId &m_fid;
};


void GetFitFileId(Buffer &buf, fit::FitFileId &fid)
{
    MyBuilder b(fid);
    try {
        ReadFitMessages(buf, &b);
    }
    catch (const FoundFitFileId &) {
        // found it
    }
}

void LogInfo(const std::string &message)
{
    if (g_DaemonMode)
        syslog(LOG_INFO, "%s", message.c_str());
    else
        std::cout << message << "\n";
}

void LogError(const std::string &message)
{
    if (g_DaemonMode)
        syslog(LOG_ERR, "%s", message.c_str());
    else
        std::cerr << message << "\n";
}

struct EndurainRunState {
    EndurainUploadWorkflow workflow;
    EndurainConfig config;
    std::unique_ptr<EndurainUploadStateStore> store;
    std::unique_ptr<EndurainClient> client;
    std::string auth_state_path;

    EndurainRunState()
    {
        EndurainUploadWorkflowCallbacks callbacks;
        callbacks.has_uploaded = [this](const EndurainUploadRecord &record) {
            return store->HasUploaded(record);
        };
        callbacks.mark_uploaded = [this](const EndurainUploadRecord &record) {
            store->MarkUploaded(record);
        };
        callbacks.authenticate = [this]() {
            EndurainAuthResult result = client->Authenticate();
            if (result.mfa_required) {
                throw std::runtime_error("Endurain account requires MFA; run fit-sync-usb --endurain-login to bootstrap");
            }
            if (!result.refresh_token.empty()) {
                EndurainAuthState state;
                state.refresh_token = result.refresh_token;
                state.session_id = result.session_id;
                state.updated_at = FormatIso8601Now();
                SaveAuthState(auth_state_path, state);
            }
            return result.access_token;
        };
        callbacks.refresh = [this]() -> std::string {
            EndurainAuthState saved;
            try {
                saved = LoadAuthState(auth_state_path);
            }
            catch (...) {
                throw std::runtime_error("No auth state available for refresh");
            }
            if (saved.refresh_token.empty()) {
                throw std::runtime_error("No refresh token in auth state");
            }
            return RefreshAccessTokenFromAuthState(*client, auth_state_path);
        };
        callbacks.upload_file = [this](const std::string &file_path, const std::string &file_name, const std::string &access_token) {
            client->UploadActivityFile(file_path, file_name, access_token);
        };
        callbacks.on_disable = [this]() {
            store.reset();
            client.reset();
        };
        callbacks.log_info = [](const std::string &message) {
            LogInfo(message);
        };
        callbacks.log_error = [](const std::string &message) {
            LogError(message);
        };
        workflow.SetCallbacks(std::move(callbacks));
    }
};

std::unique_ptr<EndurainRunState> g_EndurainRunState;

// Collects step and sleep health data from a Monitor FIT file.
class MonitorHealthBuilder : public fit::FitBuilder
{
public:
    void OnFitMonitoringStep(const fit::FitMonitoringStep &msg) override
    {
        if (msg.ActivityType.value == 54 && !msg.StepDelta.isNA())
            m_TotalSteps += static_cast<int>(msg.StepDelta.value);
    }

    void OnFitSleepSummary(const fit::FitSleepSummary &msg) override
    {
        // GMN 407 appears twice per file with identical data — accept first only
        if (m_SleepSummary.SleepStart.isNA())
            m_SleepSummary = msg;
    }

    void OnFitSleepStage(const fit::FitSleepStage &msg) override
    {
        std::string stage_type;
        if (msg.StageType.value == 3)      stage_type = "DEEP";
        else if (msg.StageType.value == 4) stage_type = "REM";
        else return;

        FitSync::HealthSleepStage stage;
        stage.stage_type       = stage_type;
        stage.duration_seconds = static_cast<int>(msg.DurationMinutes.value) * 60;
        stage.start_time_gmt   = FitSync::FormatIso8601Utc(
            static_cast<std::time_t>(msg.Timestamp.value));
        stage.end_time_gmt     = FitSync::FormatIso8601Utc(
            static_cast<std::time_t>(msg.Timestamp.value) + stage.duration_seconds);
        m_SleepStages.push_back(stage);
    }

    int TotalSteps() const { return m_TotalSteps; }
    bool HasSleepData() const { return !m_SleepSummary.SleepStart.isNA(); }
    const fit::FitSleepSummary& SleepSummary() const { return m_SleepSummary; }
    const std::vector<FitSync::HealthSleepStage>& SleepStages() const { return m_SleepStages; }

private:
    int m_TotalSteps = 0;
    fit::FitSleepSummary m_SleepSummary;
    std::vector<FitSync::HealthSleepStage> m_SleepStages;
};

void TryUploadMonitorHealth(
    const fit::FitFileId &fid,
    Buffer &data,
    EndurainRunState &state)
{
    if (!state.workflow.enabled || state.workflow.access_token.empty())
        return;

    MonitorHealthBuilder builder;
    try {
        ReadFitMessages(data, &builder);
    }
    catch (const std::exception &e) {
        LogError(std::string("Monitor FIT parse error (health upload skipped): ") + e.what());
        return;
    }

    const unsigned serial = fid.SerialNumber.value;
    const std::string &token = state.workflow.access_token;

    if (builder.TotalSteps() > 0) {
        const std::string date = FitSync::FormatDateUtc(
            static_cast<std::time_t>(fid.TimeCreated.value));
        try {
            if (!state.store->HasHealthUpload(serial, "steps", date)) {
                FitSync::HealthStepsRequest req;
                req.date   = date;
                req.steps  = builder.TotalSteps();
                req.source = "garmin";
                state.client->PostHealthSteps(req, token);
                state.store->MarkHealthUploaded(serial, "steps", date);
                std::ostringstream msg;
                msg << "Uploaded " << builder.TotalSteps()
                    << " steps for " << date << " to Endurain";
                LogInfo(msg.str());
            }
        }
        catch (const std::exception &e) {
            LogError(std::string("Endurain health/steps upload failed: ") + e.what());
        }
    }

    if (builder.HasSleepData()) {
        const fit::FitSleepSummary &sum = builder.SleepSummary();
        const std::string sleep_date = FitSync::FormatDateUtc(
            static_cast<std::time_t>(sum.SleepStart.value));
        try {
            if (!state.store->HasHealthUpload(serial, "sleep", sleep_date)) {
                FitSync::HealthSleepRequest req;
                req.date                 = sleep_date;
                req.sleep_start_time_gmt = FitSync::FormatIso8601Utc(
                    static_cast<std::time_t>(sum.SleepStart.value));
                req.sleep_end_time_gmt   = FitSync::FormatIso8601Utc(
                    static_cast<std::time_t>(sum.SleepEnd.value));
                req.total_sleep_seconds  = static_cast<int>(sum.TotalMinutes.value) * 60;
                req.deep_sleep_seconds   = static_cast<int>(sum.DeepMinutes.value) * 60;
                req.sleep_stages         = builder.SleepStages();
                req.source               = "garmin";
                state.client->PostHealthSleep(req, token);
                state.store->MarkHealthUploaded(serial, "sleep", sleep_date);
                LogInfo("Uploaded sleep data for " + sleep_date + " to Endurain");
            }
        }
        catch (const std::exception &e) {
            LogError(std::string("Endurain health/sleep upload failed: ") + e.what());
        }
    }
}

void InitializeEndurain()
{
    auto run_state = std::make_unique<EndurainRunState>();
    const EndurainConfigLoadResult config_result = LoadDefaultEndurainConfig();
    run_state->auth_state_path = GetDefaultEndurainAuthStatePath();

    if (!config_result.file_present) {
        g_EndurainRunState = std::move(run_state);
        return;
    }

    if (!config_result.error_message.empty()) {
        LogError(std::string("Endurain integration disabled: ") + config_result.error_message);
        g_EndurainRunState = std::move(run_state);
        return;
    }

    if (!config_result.enabled) {
        g_EndurainRunState = std::move(run_state);
        return;
    }

    try {
        run_state->config = config_result.config;
        run_state->store = std::make_unique<EndurainUploadStateStore>(
            EndurainUploadStateStore::Open(GetDefaultEndurainStateDbPath()));
        run_state->store->PurgeMonitoringRecords();
        run_state->client = std::make_unique<EndurainClient>(run_state->config);
        run_state->workflow.enabled = true;
    }
    catch (const std::exception &e) {
        LogError(std::string("Endurain uploads disabled for this run: ") + e.what());
        g_EndurainRunState = std::move(run_state);
        return;
    }

    const EndurainStartupAuthResult auth_result = TryRefreshEndurainSession(
        *run_state->client,
        run_state->auth_state_path);
    if (!auth_result.access_token.empty()) {
        run_state->workflow.access_token = auth_result.access_token;
        LogInfo(auth_result.message);
    }
    else if (!auth_result.password_login_allowed) {
        run_state->workflow.auth_blocked = true;
        LogError(auth_result.message);
    }
    else if (!auth_result.message.empty()) {
        LogInfo(auth_result.message);
    }

    g_EndurainRunState = std::move(run_state);
}

};                                      // end anonymous namespace

std::queue<std::string> g_DelayedDirs;

// when true, all FIT files are copied, by default only Activity and Monitoring
// FIT file types are copied.
bool g_AllFiles = false;
bool g_EnduranLogin = false;

void ProcessFitFile(const std::string &path)
{
    try {
        Buffer fit_file;
        ReadData(path, fit_file);
        fit::FitFileId fid;
        GetFitFileId(fit_file, fid);
        auto file_type = static_cast<AntfsFileSubType>(fid.Type.value);
        EndurainUploadWorkflow *upload_workflow = nullptr;
        if (g_EndurainRunState) {
            upload_workflow = &g_EndurainRunState->workflow;
        }

        if (ProcessParsedFitFile(path, fit_file, fid, g_AllFiles, upload_workflow)) {
            auto p = GetFileStoragePath(
                fid.SerialNumber,
                file_type);
            std::ostringstream target;
            target << p << "/" << FitSync::BaseName(path);

            if (g_DaemonMode)
                syslog(LOG_INFO, "%s went into %s", path.c_str(), target.str().c_str());
            else
                std::cout << path << " went into " << target.str() << "\n";

            if (IsMonitoringFileType(file_type) && g_EndurainRunState) {
                TryUploadMonitorHealth(fid, fit_file, *g_EndurainRunState);
            }
        }
    }
    catch (const std::exception &e) {
        std::ostringstream msg;
        msg << path << ": " << e.what();
        if (g_DaemonMode)
            syslog(LOG_ERR, "%s", msg.str().c_str());
        else
            std::cerr << msg.str() << "\n";
    }
}

void ScanDir(const std::string &dir)
{
    DIR *d = opendir(dir.c_str());
    if (! d) {
        throw UnixException("opendir", errno);
    }
    while (struct dirent *e = readdir(d)) {
        std::ostringstream path;
        path << dir << "/" << e->d_name;
        struct stat buf;
        int r = stat(path.str().c_str(), &buf);
        if (r != 0) {
            auto ex = UnixException("stat", errno);
            std::ostringstream msg;
            msg << path.str() << ", " << ex.what();
            if (g_DaemonMode)
                syslog(LOG_ERR, "%s", msg.str().c_str());
            else
                std::cerr << msg.str() << "\n";
            continue;
        }
        if (S_ISDIR(buf.st_mode)) {
            // WARNING: funny, but correct test below
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
                g_DelayedDirs.push(path.str());
        }
        else if (S_ISREG(buf.st_mode)) {
            char *p = strrchr(e->d_name, '.');
            if (p && strcasecmp(p, ".fit") == 0)
                ProcessFitFile(path.str());
        }
    }
    closedir(d);
}


int RunEndurainBootstrap()
{
    std::cout << "Endurain interactive login bootstrap\n";

    EndurainConfigLoadResult config_result;
    try {
        config_result = LoadDefaultEndurainConfig();
    }
    catch (const std::exception &e) {
        std::cerr << "Failed to load Endurain config: " << e.what() << "\n";
        return 1;
    }

    if (!config_result.file_present) {
        std::cerr << "Endurain config not found: ENDURAIN_URL environment variable not set\n";
        return 1;
    }
    if (!config_result.error_message.empty()) {
        std::cerr << "Endurain config error: " << config_result.error_message << "\n";
        return 1;
    }

    EndurainClient client(config_result.config);
    EndurainAuthResult auth_result;

    std::cout << "Logging in to " << config_result.config.base_url << "...\n";
    try {
        auth_result = client.Authenticate();
    }
    catch (const std::exception &e) {
        std::cerr << "Login failed: " << e.what() << "\n";
        return 1;
    }

    if (auth_result.mfa_required) {
        std::cout << "MFA verification required. Enter your MFA code: ";
        std::cout.flush();
        std::string mfa_code;
        if (!std::getline(std::cin, mfa_code) || mfa_code.empty()) {
            std::cerr << "No MFA code provided\n";
            return 1;
        }

        // Trim whitespace from MFA code
        while (!mfa_code.empty() && (mfa_code.back() == ' ' || mfa_code.back() == '\n' || mfa_code.back() == '\r')) {
            mfa_code.pop_back();
        }

        std::string username = auth_result.username;
        if (username.empty()) {
            username = config_result.config.username;
        }

        try {
            auth_result = client.VerifyMfa(username, mfa_code);
        }
        catch (const std::exception &e) {
            std::cerr << "MFA verification failed: " << e.what() << "\n";
            return 1;
        }
    }

    try {
        ValidateBootstrapAuthResult(auth_result);
    }
    catch (const std::exception &e) {
        std::cerr << "Login failed: " << e.what() << "\n";
        return 1;
    }

    const std::string auth_state_path = GetDefaultEndurainAuthStatePath();
    EndurainAuthState state;
    state.refresh_token = auth_result.refresh_token;
    state.session_id = auth_result.session_id;
    state.updated_at = FormatIso8601Now();

    try {
        SaveAuthState(auth_state_path, state);
    }
    catch (const std::exception &e) {
        std::cerr << "Failed to save auth state: " << e.what() << "\n";
        return 1;
    }

    std::cout << "Bootstrap complete. Auth state saved to " << auth_state_path << "\n";
    std::cout << "Subsequent sync runs will use the refresh token for authentication.\n";
    return 0;
}

int main(int argc, char **argv)
{
    // Pre-parse --endurain-login before getopt
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--endurain-login") == 0) {
            g_EnduranLogin = true;
            // Remove from argv so getopt doesn't see it
            for (int j = i; j < argc - 1; ++j) {
                argv[j] = argv[j + 1];
            }
            --argc;
            --i;
        }
    }

    if (g_EnduranLogin) {
        return RunEndurainBootstrap();
    }

    int opt = 0;
    while ((opt = getopt(argc, argv, "p:dah")) != -1) {
        switch (opt) {
        case 'd':
            g_DaemonMode = ! g_DaemonMode;
            break;
        case 'a':
            g_AllFiles = true;
            break;
        case 'p':
            g_PidFile = optarg;
            break;
        case 'h':
            std::cerr << "Usage: " << argv[0] << " [-p PID_FILE] [-a] [-d] DIR [DIR...]\n";
            return 1;
            break;
        default:
            std::cerr << "Bad option: " << (char)opt << "\n";
            return 1;
            break;
        }
    }

    if (optind >= argc) {
        std::cerr << "Missing directory name\n";
        return 1;
    }

    // All remaining arguments are directories to scan.
    // daemon mode only uses the first directory as the working directory.
    char *dir = argv[optind];

    if (g_DaemonMode)
    {
        try {
            // switch to the work dir, so it is not unmounted from beneath us.
            int r = chdir(dir);
            if (r != 0) {
                std::ostringstream msg;
                msg << "chdir( " << dir << ")";
                throw UnixException(msg.str(), errno);
            }
            r = daemon(1, 0);
            if (r != 0) {
                throw UnixException("daemon", errno);
            }
            openlog("fit-sync", 0, LOG_USER);
            syslog(LOG_NOTICE, "started up, will process %s", dir);
        }
        catch (const std::exception &e) {
            std::cerr << e.what() << std::endl;
            return 1;
        }
    }

    if (! AquirePidLock(g_PidFile)) return 1;

    InitializeEndurain();

    try {
        for (int i = optind; i < argc; ++i) {
            std::string dir = argv[i];
            struct stat buf;
            if (stat(dir.c_str(), &buf) != 0 || !S_ISDIR(buf.st_mode)) {
                std::ostringstream msg;
                msg << "Invalid directory: " << dir;
                throw std::runtime_error(msg.str());
            }
            g_DelayedDirs.push(dir);
        }

        while (!g_DelayedDirs.empty()) {
            auto path = g_DelayedDirs.front();
            g_DelayedDirs.pop();
            ScanDir(path);
        }
    }
    catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << "\n";
        syslog(LOG_ERR, "%s", e.what());
        return 1;
    }

    ReleasePidLock(g_PidFile);

    if (g_DaemonMode)
    {
        syslog(LOG_NOTICE, "sync complete");
        closelog();
    }
}
