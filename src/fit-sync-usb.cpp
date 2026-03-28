#include "LinuxUtil.h"
#include "Storage.h"
#include "Endurain.h"
#include "FitFile.h"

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
    bool enabled = false;
    bool auth_blocked = false;
    EndurainConfig config;
    std::unique_ptr<EndurainUploadStateStore> store;
    std::unique_ptr<EndurainClient> client;
    std::string access_token;

    void DisableUploadsForRun(const std::string &reason)
    {
        enabled = false;
        auth_blocked = true;
        access_token.clear();
        store.reset();
        client.reset();
        LogError(reason);
    }

    void UploadAfterCopy(const std::string &file_path, const fit::FitFileId &fid, const std::string &file_name)
    {
        if (!enabled) {
            return;
        }

        const EndurainUploadRecord record = {
            static_cast<unsigned>(fid.SerialNumber.value),
            fid.TimeCreated.value,
            fid.Type.value,
            file_name,
        };

        try {
            if (store->HasUploaded(record)) {
                return;
            }
        }
        catch (const std::exception &e) {
            DisableUploadsForRun(std::string("Endurain uploads disabled for this run: state DB read failed: ") + e.what());
            return;
        }

        if (access_token.empty() && !auth_blocked) {
            try {
                access_token = client->Authenticate();
            }
            catch (const std::exception &e) {
                auth_blocked = true;
                LogError(std::string("Endurain authentication failed: ") + e.what());
                return;
            }
        }

        if (auth_blocked || access_token.empty()) {
            return;
        }

        auto type_name = FileTypeName(static_cast<AntfsFileSubType>(fid.Type.value));

        try {
            client->UploadActivityFile(file_path, file_name, access_token);
        }
        catch (const std::exception &e) {
            LogError(std::string("Endurain ") + type_name + " upload failed for " + file_name + ": " + e.what());
            return;
        }

        try {
            store->MarkUploaded(record);
        }
        catch (const std::exception &e) {
            DisableUploadsForRun(std::string("Endurain uploads disabled for this run: state DB write failed: ") + e.what());
            return;
        }

        LogInfo(std::string("Uploaded ") + type_name + " FIT file to Endurain: " + file_name);
    }
};

std::unique_ptr<EndurainRunState> g_EndurainRunState;

void InitializeEndurain()
{
    auto run_state = std::make_unique<EndurainRunState>();
    const EndurainConfigLoadResult config_result = LoadDefaultEndurainConfig();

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
        run_state->client = std::make_unique<EndurainClient>(run_state->config);
        run_state->enabled = true;
    }
    catch (const std::exception &e) {
        LogError(std::string("Endurain uploads disabled for this run: ") + e.what());
    }

    g_EndurainRunState = std::move(run_state);
}

};                                      // end anonymous namespace

std::queue<std::string> g_DelayedDirs;

// when true, all FIT files are copied, by default only Activity and Monitoring
// FIT file types are copied.
bool g_AllFiles = false;

std::string BaseName(const std::string &path)
{
    auto p = path.find_last_of("/\\");
    if (p == std::string::npos)
        return "";
    else
        return path.substr(p + 1);
}


void ProcessFitFile(const std::string &path)
{
    try {
        Buffer fit_file;
        ReadData(path, fit_file);
        fit::FitFileId fid;
        GetFitFileId(fit_file, fid);
        auto file_type = static_cast<AntfsFileSubType>(fid.Type.value);
        if (g_AllFiles || file_type == FST_ACTIVITY || IsMonitoringFileType(file_type))
        {
            auto p = GetFileStoragePath(
                fid.SerialNumber,
                file_type);
            std::ostringstream target;
            target << p << "/" << BaseName(path);
            WriteData(target.str(), fit_file);

            // Set the file access and modification times to the FIT creation
            // time, to make them easier to identify.
            struct utimbuf tb;
            tb.actime = tb.modtime = fid.TimeCreated;
            utime(target.str().c_str(), &tb);

            if (g_DaemonMode)
                syslog(LOG_INFO, "%s went into %s", path.c_str(), target.str().c_str());
            else
                std::cout << path << " went into " << target.str() << "\n";

            if (IsEndurainUploadEligible(file_type) && g_EndurainRunState)
                g_EndurainRunState->UploadAfterCopy(target.str(), fid, BaseName(target.str()));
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


int main(int argc, char **argv)
{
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
            std::cerr << "Usage: " << argv[0] << " [-p PID_FILE] [-a] [-d] DIR\n";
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
        g_DelayedDirs.push(dir);
        while(! g_DelayedDirs.empty()) {
            auto path = g_DelayedDirs.front();
            g_DelayedDirs.pop();
            ScanDir(path);
        }
    }
    catch (std::exception &e) {
        std::cout << e.what() << "\n";
        syslog(LOG_ERR, "%s", e.what());
    }

    ReleasePidLock(g_PidFile);

    if (g_DaemonMode)
    {
        syslog(LOG_NOTICE, "sync complete");
        closelog();
    }
}
