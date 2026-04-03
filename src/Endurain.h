#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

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

EndurainConfig ParseEndurainConfigText(const std::string &content);
EndurainConfig LoadEndurainConfig(const std::string &path);
EndurainConfigLoadResult LoadDefaultEndurainConfig();
std::string GetDefaultEndurainConfigPath();
std::string GetDefaultEndurainStateDbPath();
std::string GetDefaultEndurainAuthStatePath();
std::string ParseEndurainAccessToken(const std::string &response_body);
EndurainAuthResult ParseEndurainAuthResponse(const std::string &response_body);
void ValidateBootstrapAuthResult(const EndurainAuthResult &result);

void ValidateSecureFile(const std::string &path);
EndurainAuthState LoadAuthState(const std::string &path);
void SaveAuthState(const std::string &path, const EndurainAuthState &state);
std::string FormatIso8601Now();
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
    void MarkUploaded(const EndurainUploadRecord &record);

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

private:
    EndurainConfig m_Config;
};

} // namespace FitSync