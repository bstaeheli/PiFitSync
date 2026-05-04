#pragma once

#include <cstdint>
#include <ctime>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;

namespace FitSync {

struct EndurainConfig
{
    std::string base_url;
    std::string username;
    std::string password;
    bool enabled = true;
    bool verify_tls = true;
};

struct EndurainConfigLoadResult
{
    bool file_present = false;
    bool enabled = false;
    EndurainConfig config;
    std::string error_message;
};

struct EndurainUploadRecord
{
    unsigned device_serial;
    std::uint32_t fit_time_created;
    int fit_file_type;
    std::string file_name;
    std::string content_hash;
    int identity_version = 1;
};

/** A single sleep stage segment for the health sleep POST request. */
struct HealthSleepStage
{
    std::string stage_type;       // "DEEP" or "REM"
    std::string start_time_gmt;   // ISO-8601 UTC datetime
    std::string end_time_gmt;     // ISO-8601 UTC datetime
    int         duration_seconds = 0;
};

/** Request body for POST /api/v1/health/steps. */
struct HealthStepsRequest
{
    std::string date;             // YYYY-MM-DD
    int         steps = 0;
    std::string source;           // "garmin"
};

/** Request body for POST /api/v1/health/sleep. */
struct HealthSleepRequest
{
    std::string date;                   // YYYY-MM-DD, night-of (date of sleep start)
    std::string sleep_start_time_gmt;   // ISO-8601 UTC
    std::string sleep_end_time_gmt;     // ISO-8601 UTC
    int         total_sleep_seconds = 0;
    int         deep_sleep_seconds  = 0;
    std::vector<HealthSleepStage> sleep_stages;
    std::string source;                 // "garmin"
};

struct EndurainAuthResult
{
    std::string access_token;
    std::string refresh_token;
    std::string session_id;
    bool mfa_required = false;
    std::string username;
};

struct EndurainAuthState
{
    std::string refresh_token;
    std::string session_id;
    std::string updated_at;
};

struct EndurainStartupAuthResult
{
    bool refresh_attempted = false;
    bool password_login_allowed = true;
    std::string access_token;
    std::string message;
};

class EndurainAuthExpiredException : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class EndurainClient;

EndurainConfigLoadResult LoadEndurainConfigFromEnv();
EndurainConfigLoadResult LoadDefaultEndurainConfig();
std::string GetDefaultEndurainStateDbPath();
std::string GetDefaultEndurainAuthStatePath();
std::string ParseEndurainAccessToken(const std::string &response_body);
EndurainAuthResult ParseEndurainAuthResponse(const std::string &response_body);
void ValidateBootstrapAuthResult(const EndurainAuthResult &result);

void ValidateSecureFile(const std::string &path);
EndurainAuthState LoadAuthState(const std::string &path);
void SaveAuthState(const std::string &path, const EndurainAuthState &state);
std::string FormatIso8601Now();
std::string FormatIso8601Utc(std::time_t t);
std::string FormatDateUtc(std::time_t t);
std::string RefreshAccessTokenFromAuthState(const EndurainClient &client, const std::string &auth_state_path);
EndurainStartupAuthResult TryRefreshEndurainSession(const EndurainClient &client, const std::string &auth_state_path);

class EndurainUploadStateStore
{
public:
    static EndurainUploadStateStore Open(const std::string &path);
    static EndurainUploadStateStore OpenInMemory();

    EndurainUploadStateStore(EndurainUploadStateStore &&other) noexcept;
    EndurainUploadStateStore& operator=(EndurainUploadStateStore &&other) noexcept;

    EndurainUploadStateStore(const EndurainUploadStateStore &) = delete;
    EndurainUploadStateStore& operator=(const EndurainUploadStateStore &) = delete;

    ~EndurainUploadStateStore();

    bool HasUploaded(const EndurainUploadRecord &record) const;
    void MarkUploaded(const EndurainUploadRecord &record, std::time_t uploaded_at = 0);
    void NoteReplaySeen(const EndurainUploadRecord &record, std::time_t seen_at = 0);
    bool ShouldDeleteUploadedFile(const EndurainUploadRecord &record, std::time_t now, std::time_t min_retention_seconds) const;
    void PurgeMonitoringRecords();
    unsigned DetermineIdentityVersion(const EndurainUploadRecord &record) const;

    bool HasHealthUpload(unsigned device_serial, const std::string &type, const std::string &date) const;
    void MarkHealthUploaded(unsigned device_serial, const std::string &type, const std::string &date);

private:
    explicit EndurainUploadStateStore(sqlite3 *db);

    void EnsureSchema();

    sqlite3 *m_Db;
};

class EndurainClient
{
public:
    explicit EndurainClient(const EndurainConfig &config);

    EndurainAuthResult Authenticate() const;
    EndurainAuthResult VerifyMfa(const std::string &username, const std::string &mfa_code) const;
    EndurainAuthResult RefreshToken(const std::string &refresh_token) const;
    void UploadActivityFile(
        const std::string &file_path,
        const std::string &file_name,
        const std::string &access_token) const;
    void PostHealthSteps(const HealthStepsRequest &req, const std::string &access_token) const;
    void PostHealthSleep(const HealthSleepRequest &req, const std::string &access_token) const;

private:
    EndurainConfig m_Config;
};

} // namespace FitSync