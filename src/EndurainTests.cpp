#include "Endurain.h"
#include "Storage.h"
#include "UsbSyncWorkflow.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

using namespace FitSync;

namespace {

void Assert(bool condition, const std::string &message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class ScopedEnvVar
{
public:
    ScopedEnvVar(const std::string &name, const std::string &value)
        : m_Name(name)
    {
        const char *existing_value = std::getenv(name.c_str());
        if (existing_value != nullptr) {
            m_HadOriginalValue = true;
            m_OriginalValue = existing_value;
        }
        setenv(name.c_str(), value.c_str(), 1);
    }

    ~ScopedEnvVar()
    {
        if (m_HadOriginalValue) {
            setenv(m_Name.c_str(), m_OriginalValue.c_str(), 1);
        }
        else {
            unsetenv(m_Name.c_str());
        }
    }

private:
    std::string m_Name;
    std::string m_OriginalValue;
    bool m_HadOriginalValue = false;
};

class ScopedTempDir
{
public:
    ScopedTempDir()
    {
        char path_template[] = "/tmp/fit-sync-workflow-XXXXXX";
        char *created_path = mkdtemp(path_template);
        if (created_path == nullptr) {
            throw std::runtime_error("mkdtemp failed");
        }
        m_Path = created_path;
    }

    ~ScopedTempDir()
    {
        RemoveRecursively(m_Path);
    }

    const std::string& Path() const
    {
        return m_Path;
    }

private:
    static void RemoveRecursively(const std::string &path)
    {
        DIR *dir = opendir(path.c_str());
        if (dir == nullptr) {
            if (errno == ENOENT) {
                return;
            }
            throw std::runtime_error("opendir failed while cleaning temp dir");
        }

        while (struct dirent *entry = readdir(dir)) {
            const std::string name = entry->d_name;
            if (name == "." || name == "..") {
                continue;
            }

            const std::string child_path = path + "/" + name;
            struct stat info;
            if (::lstat(child_path.c_str(), &info) != 0) {
                closedir(dir);
                throw std::runtime_error("lstat failed while cleaning temp dir");
            }

            if (S_ISDIR(info.st_mode)) {
                try {
                    RemoveRecursively(child_path);
                }
                catch (...) {
                    closedir(dir);
                    throw;
                }
            }
            else if (::unlink(child_path.c_str()) != 0) {
                closedir(dir);
                throw std::runtime_error("unlink failed while cleaning temp dir");
            }
        }

        closedir(dir);
        if (::rmdir(path.c_str()) != 0) {
            throw std::runtime_error("rmdir failed while cleaning temp dir");
        }
    }

    std::string m_Path;
};

struct FakeUploadRuntime
{
    int has_uploaded_calls = 0;
    int authenticate_calls = 0;
    int upload_calls = 0;
    int mark_uploaded_calls = 0;
    int info_logs = 0;
    int error_logs = 0;
    bool has_uploaded_result = false;
    bool fail_has_uploaded = false;
    bool fail_authenticate = false;
    bool fail_upload = false;
    bool fail_mark_uploaded = false;
    std::string access_token = "token-123";
    std::vector<std::string> uploaded_names;
    std::vector<EndurainUploadRecord> marked_records;

    EndurainUploadWorkflowCallbacks MakeCallbacks()
    {
        EndurainUploadWorkflowCallbacks callbacks;
        callbacks.has_uploaded = [this](const EndurainUploadRecord &) {
            ++has_uploaded_calls;
            if (fail_has_uploaded) {
                throw std::runtime_error("state read failed");
            }
            return has_uploaded_result;
        };
        callbacks.authenticate = [this]() {
            ++authenticate_calls;
            if (fail_authenticate) {
                throw std::runtime_error("auth failed");
            }
            return access_token;
        };
        callbacks.upload_file = [this](const std::string &, const std::string &file_name, const std::string &) {
            ++upload_calls;
            uploaded_names.push_back(file_name);
            if (fail_upload) {
                throw std::runtime_error("upload failed");
            }
        };
        callbacks.mark_uploaded = [this](const EndurainUploadRecord &record) {
            ++mark_uploaded_calls;
            marked_records.push_back(record);
            if (fail_mark_uploaded) {
                throw std::runtime_error("mark failed");
            }
        };
        callbacks.log_info = [this](const std::string &) {
            ++info_logs;
        };
        callbacks.log_error = [this](const std::string &) {
            ++error_logs;
        };
        return callbacks;
    }
};

fit::FitFileId MakeFitFileId(unsigned device_serial, AntfsFileSubType file_type, std::uint32_t timestamp)
{
    fit::FitFileId fid;
    fid.SerialNumber.value = device_serial;
    fid.Type.value = file_type;
    fid.TimeCreated.value = timestamp;
    return fid;
}

std::string BuildStoredFilePath(const fit::FitFileId &fid, AntfsFileSubType file_type, const std::string &source_path)
{
    std::ostringstream target;
    target << GetFileStoragePath(fid.SerialNumber, file_type) << "/" << BaseName(source_path);
    return target.str();
}

void AssertFileExists(const std::string &path)
{
    struct stat info;
    Assert(::stat(path.c_str(), &info) == 0, "expected file to exist: " + path);
    Assert(S_ISREG(info.st_mode), "expected regular file: " + path);
}

void AssertFileMissing(const std::string &path)
{
    struct stat info;
    Assert(::stat(path.c_str(), &info) != 0, "expected file to be absent: " + path);
}

std::string ReadAllText(const std::string &path)
{
    std::ifstream input(path.c_str());
    if (!input) {
        throw std::runtime_error("failed to open file: " + path);
    }

    std::ostringstream content;
    content << input.rdbuf();
    return content.str();
}

int CountLinesWithPrefix(const std::string &path, const std::string &prefix)
{
    std::ifstream input(path.c_str());
    if (!input) {
        throw std::runtime_error("failed to open file: " + path);
    }

    int matches = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (line.compare(0, prefix.size(), prefix) == 0) {
            ++matches;
        }
    }
    return matches;
}

class ScopedStubHttpServer
{
public:
    explicit ScopedStubHttpServer(const std::string &expected_file_name)
        : m_LogPath(MakeTempFilePath("server.log")),
          m_PortPath(MakeTempFilePath("server.port")),
          m_ExpectedFileName(expected_file_name)
    {
        m_Pid = ::fork();
        if (m_Pid < 0) {
            throw std::runtime_error("fork failed");
        }

        if (m_Pid == 0) {
            const std::string script = BuildPythonScript();
            ::execlp(
                "python3",
                "python3",
                "-u",
                "-c",
                script.c_str(),
                m_LogPath.c_str(),
                m_PortPath.c_str(),
                m_ExpectedFileName.c_str(),
                static_cast<char *>(nullptr));
            _exit(127);
        }

        m_Port = WaitForPortFile();
    }

    ~ScopedStubHttpServer()
    {
        if (m_Pid > 0) {
            ::kill(m_Pid, SIGTERM);
            int status = 0;
            (void)::waitpid(m_Pid, &status, 0);
        }
        std::remove(m_PortPath.c_str());
    }

    std::string BaseUrl() const
    {
        std::ostringstream url;
        url << "http://127.0.0.1:" << m_Port;
        return url.str();
    }

    const std::string& LogPath() const
    {
        return m_LogPath;
    }

private:
    static std::string MakeTempFilePath(const std::string &suffix)
    {
        char path_template[] = "/tmp/fit-sync-endurain-http-XXXXXX";
        int fd = ::mkstemp(path_template);
        if (fd < 0) {
            throw std::runtime_error("mkstemp failed");
        }
        ::close(fd);

        std::string path = path_template;
        path += ".";
        path += suffix;
        if (::rename(path_template, path.c_str()) != 0) {
            std::remove(path_template);
            throw std::runtime_error("rename failed while preparing temp path");
        }
        return path;
    }

    static std::string BuildPythonScript()
    {
        return R"PY(import json
import socketserver
import sys
from http.server import BaseHTTPRequestHandler

log_path = sys.argv[1]
port_path = sys.argv[2]
expected_file_name = sys.argv[3]

def append_log(message):
    with open(log_path, "a", encoding="utf-8") as log_file:
        log_file.write(message + "\n")
        log_file.flush()

class Handler(BaseHTTPRequestHandler):
    def log_message(self, format_string, *args):
        return

    def do_POST(self):
        content_length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(content_length)

        if self.path == "/api/v1/auth/login":
            payload = json.loads(body.decode("utf-8"))
            if payload.get("username") != "stub-user" or payload.get("password") != "stub-password":
                self.send_response(401)
                self.end_headers()
                append_log("AUTH_INVALID")
                return
            append_log("AUTH")
            response_body = json.dumps({"access_token": "stub-token"}).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(response_body)))
            self.end_headers()
            self.wfile.write(response_body)
            return

        if self.path == "/api/v1/activities/create/upload":
            if self.headers.get("Authorization") != "Bearer stub-token":
                self.send_response(401)
                self.end_headers()
                append_log("UPLOAD_INVALID_AUTH")
                return
            body_text = body.decode("latin1")
            expected_marker = f'filename="{expected_file_name}"'
            if expected_marker not in body_text:
                self.send_response(400)
                self.end_headers()
                append_log("UPLOAD_INVALID_FILE")
                return
            append_log("UPLOAD " + expected_file_name)
            response_body = b'{"status":"ok"}'
            self.send_response(201)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(response_body)))
            self.end_headers()
            self.wfile.write(response_body)
            return

        self.send_response(404)
        self.end_headers()
        append_log("UNEXPECTED_PATH " + self.path)

class ReusableTcpServer(socketserver.TCPServer):
    allow_reuse_address = True

server = ReusableTcpServer(("127.0.0.1", 0), Handler)
with open(port_path, "w", encoding="utf-8") as port_file:
    port_file.write(str(server.server_address[1]))
    port_file.flush()

try:
    server.serve_forever()
finally:
    server.server_close()
)PY";
    }

    int WaitForPortFile()
    {
        for (int attempt = 0; attempt < 500; ++attempt) {
            std::ifstream port_input(m_PortPath.c_str());
            int port = 0;
            if (port_input >> port) {
                return port;
            }

            int status = 0;
            const pid_t wait_result = ::waitpid(m_Pid, &status, WNOHANG);
            if (wait_result == m_Pid) {
                throw std::runtime_error("stub server exited before writing port file: " + ReadAllText(m_LogPath));
            }

            ::usleep(10000);
        }

        throw std::runtime_error("timed out waiting for stub server port file");
    }

    pid_t m_Pid = -1;
    std::string m_LogPath;
    std::string m_PortPath;
    std::string m_ExpectedFileName;
    int m_Port = 0;
};

EndurainUploadWorkflowCallbacks MakeRealUploadCallbacks(
    EndurainClient &client,
    EndurainUploadStateStore &store)
{
    EndurainUploadWorkflowCallbacks callbacks;
    callbacks.has_uploaded = [&store](const EndurainUploadRecord &record) {
        return store.HasUploaded(record);
    };
    callbacks.mark_uploaded = [&store](const EndurainUploadRecord &record) {
        store.MarkUploaded(record);
    };
    callbacks.authenticate = [&client]() {
        return client.Authenticate();
    };
    callbacks.upload_file = [&client](const std::string &file_path, const std::string &file_name, const std::string &access_token) {
        client.UploadActivityFile(file_path, file_name, access_token);
    };
    callbacks.log_info = [](const std::string &) {
    };
    callbacks.log_error = [](const std::string &) {
    };
    return callbacks;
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

void TestBaseNameReturnsBareFilename()
{
    Assert(BaseName("activity.fit") == "activity.fit", "bare filename should be returned unchanged");
    Assert(BaseName("/device/path/activity.fit") == "activity.fit", "path basename mismatch");
}

void TestProcessParsedFitFileCopiesActivityAndMonitoringByDefault()
{
    ScopedTempDir temp_dir;
    ScopedEnvVar home_env("HOME", temp_dir.Path());
    const Buffer fit_file = {0x01, 0x02, 0x03};

    const fit::FitFileId activity_fid = MakeFitFileId(111u, FST_ACTIVITY, 1700000000u);
    const fit::FitFileId monitoring_fid = MakeFitFileId(111u, FST_MONITORING_DAILY, 1700000100u);
    const fit::FitFileId workout_fid = MakeFitFileId(111u, FST_WORKOUT, 1700000200u);

    Assert(ProcessParsedFitFile("/device/ACTIVITY.FIT", fit_file, activity_fid, false, nullptr),
        "activity should be copied by default");
    Assert(ProcessParsedFitFile("/device/MONITOR.FIT", fit_file, monitoring_fid, false, nullptr),
        "monitoring should be copied by default");
    Assert(!ProcessParsedFitFile("/device/WORKOUT.FIT", fit_file, workout_fid, false, nullptr),
        "workout should not be copied by default");

    AssertFileExists(BuildStoredFilePath(activity_fid, FST_ACTIVITY, "/device/ACTIVITY.FIT"));
    AssertFileExists(BuildStoredFilePath(monitoring_fid, FST_MONITORING_DAILY, "/device/MONITOR.FIT"));
    AssertFileMissing(BuildStoredFilePath(workout_fid, FST_WORKOUT, "/device/WORKOUT.FIT"));
}

void TestProcessParsedFitFileRoutesMonitoringUploadAndPreservesActivityUpload()
{
    ScopedTempDir temp_dir;
    ScopedEnvVar home_env("HOME", temp_dir.Path());
    const Buffer fit_file = {0x0A, 0x0B, 0x0C};
    FakeUploadRuntime runtime;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());
    workflow.enabled = true;

    const fit::FitFileId activity_fid = MakeFitFileId(222u, FST_ACTIVITY, 1700000300u);
    const fit::FitFileId monitoring_fid = MakeFitFileId(222u, FST_MONITORING_B, 1700000400u);

    Assert(ProcessParsedFitFile("/device/ACTIVITY2.FIT", fit_file, activity_fid, false, &workflow),
        "activity should be copied");
    Assert(ProcessParsedFitFile("/device/MONITOR2.FIT", fit_file, monitoring_fid, false, &workflow),
        "monitoring should be copied");

    Assert(runtime.authenticate_calls == 1, "authentication should happen once for the run");
    Assert(runtime.upload_calls == 2, "activity and monitoring should both upload");
    Assert(runtime.mark_uploaded_calls == 2, "uploaded files should be marked");
    Assert(runtime.uploaded_names.size() == 2, "two uploaded file names expected");
    Assert(runtime.uploaded_names[0] == "ACTIVITY2.FIT", "activity upload should remain included");
    Assert(runtime.uploaded_names[1] == "MONITOR2.FIT", "monitoring upload should be routed through the same workflow");
}

void TestProcessParsedFitFileDisabledEndurainStillCopiesMonitoring()
{
    ScopedTempDir temp_dir;
    ScopedEnvVar home_env("HOME", temp_dir.Path());
    const Buffer fit_file = {0x10, 0x20};
    FakeUploadRuntime runtime;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());

    const fit::FitFileId monitoring_fid = MakeFitFileId(333u, FST_MONITORING_A, 1700000500u);

    Assert(ProcessParsedFitFile("/device/MONITOR3.FIT", fit_file, monitoring_fid, false, &workflow),
        "monitoring should still copy when uploads are disabled");
    Assert(runtime.authenticate_calls == 0, "disabled workflow should not authenticate");
    Assert(runtime.upload_calls == 0, "disabled workflow should not upload");
    AssertFileExists(BuildStoredFilePath(monitoring_fid, FST_MONITORING_A, "/device/MONITOR3.FIT"));
}

void TestUploadWorkflowAuthFailureDoesNotBlockLaterCopies()
{
    ScopedTempDir temp_dir;
    ScopedEnvVar home_env("HOME", temp_dir.Path());
    const Buffer fit_file = {0x21, 0x22, 0x23};
    FakeUploadRuntime runtime;
    runtime.fail_authenticate = true;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());
    workflow.enabled = true;

    const fit::FitFileId activity_fid = MakeFitFileId(444u, FST_ACTIVITY, 1700000600u);
    const fit::FitFileId monitoring_fid = MakeFitFileId(444u, FST_MONITORING_DAILY, 1700000700u);

    Assert(ProcessParsedFitFile("/device/ACTIVITY3.FIT", fit_file, activity_fid, false, &workflow),
        "activity should still copy when auth fails");
    Assert(ProcessParsedFitFile("/device/MONITOR4.FIT", fit_file, monitoring_fid, false, &workflow),
        "later monitoring file should still copy after auth failure");

    Assert(runtime.authenticate_calls == 1, "auth should be attempted once then blocked");
    Assert(runtime.upload_calls == 0, "no uploads should occur after auth failure");
    Assert(workflow.auth_blocked, "workflow should block further auth attempts for the run");
    AssertFileExists(BuildStoredFilePath(activity_fid, FST_ACTIVITY, "/device/ACTIVITY3.FIT"));
    AssertFileExists(BuildStoredFilePath(monitoring_fid, FST_MONITORING_DAILY, "/device/MONITOR4.FIT"));
}

void TestUploadWorkflowTransientUploadFailureDoesNotDisableLaterUploads()
{
    FakeUploadRuntime runtime;
    runtime.fail_upload = true;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());
    workflow.enabled = true;

    const fit::FitFileId first_fid = MakeFitFileId(556u, FST_MONITORING_A, 1700000801u);
    const fit::FitFileId second_fid = MakeFitFileId(556u, FST_ACTIVITY, 1700000901u);

    workflow.UploadAfterCopy("/tmp/monitor.fit", first_fid, "monitor.fit");
    runtime.fail_upload = false;
    workflow.UploadAfterCopy("/tmp/activity.fit", second_fid, "activity.fit");

    Assert(runtime.authenticate_calls == 1, "upload failure should not require re-authentication");
    Assert(runtime.upload_calls == 2, "later upload should still be attempted after transient upload failure");
    Assert(runtime.mark_uploaded_calls == 1, "only the successful later upload should be marked");
    Assert(runtime.error_logs > 0, "upload failure should be logged");
    Assert(workflow.enabled, "workflow should remain enabled after transient upload failure");
}

void TestUploadWorkflowStateReadFailureDisablesLaterUploads()
{
    FakeUploadRuntime runtime;
    runtime.fail_has_uploaded = true;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());
    workflow.enabled = true;

    const fit::FitFileId first_fid = MakeFitFileId(557u, FST_MONITORING_B, 1700000802u);
    const fit::FitFileId second_fid = MakeFitFileId(557u, FST_ACTIVITY, 1700000902u);

    workflow.UploadAfterCopy("/tmp/monitor.fit", first_fid, "monitor.fit");
    runtime.fail_has_uploaded = false;
    workflow.UploadAfterCopy("/tmp/activity.fit", second_fid, "activity.fit");

    Assert(runtime.has_uploaded_calls == 1, "state read failure should stop later state checks for the run");
    Assert(runtime.authenticate_calls == 0, "state read failure should happen before auth");
    Assert(runtime.upload_calls == 0, "uploads should be disabled after state read failure");
    Assert(runtime.error_logs > 0, "state read failure should be logged");
    Assert(!workflow.enabled, "workflow should be disabled after state read failure");
}

void TestUploadWorkflowStateWriteFailureDisablesLaterUploads()
{
    FakeUploadRuntime runtime;
    runtime.fail_mark_uploaded = true;
    EndurainUploadWorkflow workflow(runtime.MakeCallbacks());
    workflow.enabled = true;

    const fit::FitFileId first_fid = MakeFitFileId(555u, FST_MONITORING_A, 1700000800u);
    const fit::FitFileId second_fid = MakeFitFileId(555u, FST_ACTIVITY, 1700000900u);

    workflow.UploadAfterCopy("/tmp/monitor.fit", first_fid, "monitor.fit");
    workflow.UploadAfterCopy("/tmp/activity.fit", second_fid, "activity.fit");

    Assert(runtime.authenticate_calls == 1, "state write failure should happen after one auth");
    Assert(runtime.upload_calls == 1, "later upload should be skipped after disabling the workflow");
    Assert(runtime.error_logs > 0, "state write failure should be logged");
    Assert(!workflow.enabled, "workflow should be disabled after state write failure");
}

void TestMonitoringUploadUsesRealHttpContractAndDeduplicatesAcrossRuns()
{
    ScopedTempDir temp_dir;
    ScopedEnvVar home_env("HOME", temp_dir.Path());
    const std::string file_name = "MONITOR_HTTP.FIT";
    ScopedStubHttpServer server(file_name);

    EndurainConfig config;
    config.base_url = server.BaseUrl();
    config.username = "stub-user";
    config.password = "stub-password";
    config.verify_tls = false;

    const std::string state_db_path = temp_dir.Path() + "/endurain-upload-state.db";
    const Buffer fit_file = {0x42, 0x49, 0x54};
    const fit::FitFileId monitoring_fid = MakeFitFileId(777u, FST_MONITORING_DAILY, 1700001000u);

    {
        EndurainClient client(config);
        EndurainUploadStateStore store = EndurainUploadStateStore::Open(state_db_path);
        EndurainUploadWorkflow workflow(MakeRealUploadCallbacks(client, store));
        workflow.enabled = true;

        Assert(ProcessParsedFitFile("/device/MONITOR_HTTP.FIT", fit_file, monitoring_fid, false, &workflow),
            "first monitoring run should copy and upload");
    }

    Assert(CountLinesWithPrefix(server.LogPath(), "AUTH") == 1,
        "first monitoring run should authenticate exactly once");
    Assert(CountLinesWithPrefix(server.LogPath(), "UPLOAD ") == 1,
        "first monitoring run should upload exactly once");

    {
        EndurainClient client(config);
        EndurainUploadStateStore store = EndurainUploadStateStore::Open(state_db_path);
        EndurainUploadWorkflow workflow(MakeRealUploadCallbacks(client, store));
        workflow.enabled = true;

        Assert(ProcessParsedFitFile("/device/MONITOR_HTTP.FIT", fit_file, monitoring_fid, false, &workflow),
            "second monitoring run should still copy locally");
    }

    Assert(CountLinesWithPrefix(server.LogPath(), "AUTH") == 1,
        "second monitoring run should not re-authenticate after dedup hit");
    Assert(CountLinesWithPrefix(server.LogPath(), "UPLOAD ") == 1,
        "second monitoring run should not re-upload after dedup hit");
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
    TestBaseNameReturnsBareFilename();
    TestProcessParsedFitFileCopiesActivityAndMonitoringByDefault();
    TestProcessParsedFitFileRoutesMonitoringUploadAndPreservesActivityUpload();
    TestProcessParsedFitFileDisabledEndurainStillCopiesMonitoring();
    TestUploadWorkflowAuthFailureDoesNotBlockLaterCopies();
    TestUploadWorkflowTransientUploadFailureDoesNotDisableLaterUploads();
    TestUploadWorkflowStateReadFailureDisablesLaterUploads();
    TestUploadWorkflowStateWriteFailureDisablesLaterUploads();
    TestMonitoringUploadUsesRealHttpContractAndDeduplicatesAcrossRuns();
    std::cout << "Endurain tests passed\n";
    return 0;
}