#pragma once

#include <cstdint>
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

EndurainConfig ParseEndurainConfigText(const std::string &content);
EndurainConfig LoadEndurainConfig(const std::string &path);
EndurainConfigLoadResult LoadDefaultEndurainConfig();
std::string GetDefaultEndurainConfigPath();
std::string GetDefaultEndurainStateDbPath();
std::string ParseEndurainAccessToken(const std::string &response_body);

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

    std::string Authenticate() const;
    void UploadActivityFile(
        const std::string &file_path,
        const std::string &file_name,
        const std::string &access_token) const;

private:
    EndurainConfig m_Config;
};

} // namespace FitSync