#include "Endurain.h"

#include <curl/curl.h>
#if __has_include(<json/json.h>)
#include <json/json.h>
#elif __has_include(<jsoncpp/json/json.h>)
#include <jsoncpp/json/json.h>
#else
#error "jsoncpp headers not found"
#endif
#include <sqlite3.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <pwd.h>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace {

using namespace FitSync;

class CurlGlobalInit
{
public:
    CurlGlobalInit()
    {
        const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (rc != CURLE_OK) {
            throw std::runtime_error(curl_easy_strerror(rc));
        }
    }

    ~CurlGlobalInit()
    {
        curl_global_cleanup();
    }
};

class SqliteStatement
{
public:
    SqliteStatement(sqlite3 *db, const char *sql)
        : m_Statement(nullptr)
    {
        const int rc = sqlite3_prepare_v2(db, sql, -1, &m_Statement, nullptr);
        if (rc != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
    }

    ~SqliteStatement()
    {
        if (m_Statement != nullptr) {
            sqlite3_finalize(m_Statement);
        }
    }

    sqlite3_stmt* Get() const
    {
        return m_Statement;
    }

private:
    sqlite3_stmt *m_Statement;
};

struct CurlResponse
{
    long status_code = 0;
    std::string body;
};

std::string Trim(const std::string &value)
{
    const std::string whitespace = " \t\r\n";
    const std::string::size_type start = value.find_first_not_of(whitespace);
    if (start == std::string::npos) {
        return "";
    }
    const std::string::size_type end = value.find_last_not_of(whitespace);
    return value.substr(start, end - start + 1);
}

std::string ResolveHomeDirectory()
{
    const char *home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
        return std::string(home);
    }

    struct passwd *pw = getpwuid(geteuid());
    if (pw != nullptr && pw->pw_dir != nullptr && pw->pw_dir[0] != '\0') {
        return std::string(pw->pw_dir);
    }

    throw std::runtime_error("Cannot resolve the current user's home directory");
}

std::string JoinPath(const std::string &base, const std::string &child)
{
    if (base.empty()) {
        return child;
    }
    if (!base.empty() && base.back() == '/') {
        return base + child;
    }
    return base + "/" + child;
}

void EnsureDirectoryExists(const std::string &path)
{
    if (path.empty()) {
        return;
    }

    std::string current;
    if (path[0] == '/') {
        current = "/";
    }

    std::stringstream parts(path);
    std::string item;
    while (std::getline(parts, item, '/')) {
        if (item.empty()) {
            continue;
        }
        current = JoinPath(current, item);
        if (::mkdir(current.c_str(), 0700) != 0 && errno != EEXIST) {
            std::ostringstream msg;
            msg << "mkdir(" << current << "): " << std::strerror(errno);
            throw std::runtime_error(msg.str());
        }
    }
}

void EnsureParentDirectory(const std::string &path)
{
    const std::string::size_type pos = path.find_last_of('/');
    if (pos == std::string::npos) {
        return;
    }
    EnsureDirectoryExists(path.substr(0, pos));
}

void ThrowErrno(const std::string &prefix)
{
    std::ostringstream msg;
    msg << prefix << ": " << std::strerror(errno);
    throw std::runtime_error(msg.str());
}

bool ParseBool(const std::string &key, const std::string &value)
{
    if (value == "true") {
        return true;
    }
    if (value == "false") {
        return false;
    }

    std::ostringstream msg;
    msg << "Invalid boolean value for " << key;
    throw std::runtime_error(msg.str());
}

void ValidateConfigFile(const std::string &path)
{
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) {
        ThrowErrno("lstat(" + path + ")");
    }

    if (!S_ISREG(info.st_mode)) {
        throw std::runtime_error("Endurain config must be a regular file");
    }
    if (info.st_uid != geteuid()) {
        throw std::runtime_error("Endurain config must be owned by the effective user");
    }
    if ((info.st_mode & (S_IRGRP | S_IROTH)) != 0) {
        throw std::runtime_error("Endurain config must not be readable by group or other");
    }
}

std::string ReadTextFile(const std::string &path)
{
    std::ifstream input(path.c_str());
    if (!input) {
        ThrowErrno("open(" + path + ")");
    }

    std::ostringstream content;
    content << input.rdbuf();
    return content.str();
}

std::string BuildApiUrl(const std::string &base_url, const std::string &path)
{
    if (!base_url.empty() && base_url.back() == '/') {
        return base_url.substr(0, base_url.size() - 1) + path;
    }
    return base_url + path;
}

size_t CurlWriteCallback(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    std::string *body = static_cast<std::string *>(userdata);
    body->append(ptr, size * nmemb);
    return size * nmemb;
}

void ConfigureCurlTls(CURL *curl, bool verify_tls)
{
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, verify_tls ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, verify_tls ? 2L : 0L);
}

CurlResponse PerformJsonPost(const EndurainConfig &config, const std::string &url, const std::string &body)
{
    static CurlGlobalInit g_CurlGlobalInit;

    CURL *curl = curl_easy_init();
    if (curl == nullptr) {
        throw std::runtime_error("curl_easy_init failed");
    }

    CurlResponse response;
    curl_slist *headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "Accept: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    ConfigureCurlTls(curl, config.verify_tls);

    const CURLcode rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        throw std::runtime_error(curl_easy_strerror(rc));
    }

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

CurlResponse PerformMultipartUpload(
    const EndurainConfig &config,
    const std::string &url,
    const std::string &file_path,
    const std::string &file_name,
    const std::string &access_token)
{
    static CurlGlobalInit g_CurlGlobalInit;

    CURL *curl = curl_easy_init();
    if (curl == nullptr) {
        throw std::runtime_error("curl_easy_init failed");
    }

    CurlResponse response;
    curl_slist *headers = nullptr;
    std::string auth_header = "Authorization: Bearer " + access_token;
    headers = curl_slist_append(headers, auth_header.c_str());
    headers = curl_slist_append(headers, "Accept: application/json");

    curl_mime *form = curl_mime_init(curl);
    curl_mimepart *file_part = curl_mime_addpart(form);
    curl_mime_name(file_part, "file");
    curl_mime_filename(file_part, file_name.c_str());
    curl_mime_filedata(file_part, file_path.c_str());
    curl_mime_type(file_part, "application/octet-stream");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    ConfigureCurlTls(curl, config.verify_tls);

    const CURLcode rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        curl_mime_free(form);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        throw std::runtime_error(curl_easy_strerror(rc));
    }

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status_code);
    curl_mime_free(form);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

} // namespace

namespace FitSync {

EndurainConfig ParseEndurainConfigText(const std::string &content)
{
    EndurainConfig config;

    std::istringstream input(content);
    std::string line;
    while (std::getline(input, line)) {
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }

        const std::string::size_type separator = trimmed.find('=');
        if (separator == std::string::npos) {
            throw std::runtime_error("Invalid Endurain config line");
        }

        const std::string key = Trim(trimmed.substr(0, separator));
        const std::string value = Trim(trimmed.substr(separator + 1));
        if (key == "endurain_url") {
            config.base_url = value;
        }
        else if (key == "endurain_username") {
            config.username = value;
        }
        else if (key == "endurain_password") {
            config.password = value;
        }
        else if (key == "endurain_enabled") {
            config.enabled = ParseBool(key, value);
        }
        else if (key == "endurain_verify_tls") {
            config.verify_tls = ParseBool(key, value);
        }
    }

    if (config.base_url.empty()) {
        throw std::runtime_error("Missing endurain_url");
    }
    if (config.username.empty()) {
        throw std::runtime_error("Missing endurain_username");
    }
    if (config.password.empty()) {
        throw std::runtime_error("Missing endurain_password");
    }

    return config;
}

EndurainConfig LoadEndurainConfig(const std::string &path)
{
    ValidateConfigFile(path);
    return ParseEndurainConfigText(ReadTextFile(path));
}

EndurainConfigLoadResult LoadDefaultEndurainConfig()
{
    EndurainConfigLoadResult result;
    const std::string path = GetDefaultEndurainConfigPath();

    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) {
        if (errno == ENOENT) {
            return result;
        }
        result.file_present = true;
        result.error_message = std::strerror(errno);
        return result;
    }

    result.file_present = true;
    try {
        result.config = LoadEndurainConfig(path);
        result.enabled = result.config.enabled;
    }
    catch (const std::exception &e) {
        result.error_message = e.what();
    }
    return result;
}

std::string GetDefaultEndurainConfigPath()
{
    return JoinPath(ResolveHomeDirectory(), ".config/fit-sync/endurain.conf");
}

std::string GetDefaultEndurainStateDbPath()
{
    return JoinPath(ResolveHomeDirectory(), "FitSyncData/endurain-upload-state.db");
}

std::string ParseEndurainAccessToken(const std::string &response_body)
{
    Json::CharReaderBuilder builder;
    Json::Value root;
    std::string errors;
    std::unique_ptr<Json::CharReader> reader(builder.newCharReader());

    const bool ok = reader->parse(
        response_body.data(),
        response_body.data() + response_body.size(),
        &root,
        &errors);
    if (!ok) {
        throw std::runtime_error("Failed to parse Endurain auth response");
    }

    const Json::Value token = root["access_token"];
    if (!token.isString() || token.asString().empty()) {
        throw std::runtime_error("Endurain auth response did not contain access_token");
    }

    return token.asString();
}

EndurainUploadStateStore::EndurainUploadStateStore(sqlite3 *db)
    : m_Db(db)
{
}

EndurainUploadStateStore EndurainUploadStateStore::Open(const std::string &path)
{
    EnsureParentDirectory(path);

    sqlite3 *db = nullptr;
    const int rc = sqlite3_open_v2(
        path.c_str(),
        &db,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
        nullptr);
    if (rc != SQLITE_OK) {
        const std::string message = db != nullptr ? sqlite3_errmsg(db) : "sqlite3_open_v2 failed";
        if (db != nullptr) {
            sqlite3_close(db);
        }
        throw std::runtime_error(message);
    }

    EndurainUploadStateStore store(db);
    store.EnsureSchema();
    return store;
}

EndurainUploadStateStore EndurainUploadStateStore::OpenInMemory()
{
    sqlite3 *db = nullptr;
    const int rc = sqlite3_open(":memory:", &db);
    if (rc != SQLITE_OK) {
        const std::string message = db != nullptr ? sqlite3_errmsg(db) : "sqlite3_open failed";
        if (db != nullptr) {
            sqlite3_close(db);
        }
        throw std::runtime_error(message);
    }

    EndurainUploadStateStore store(db);
    store.EnsureSchema();
    return store;
}

EndurainUploadStateStore::EndurainUploadStateStore(EndurainUploadStateStore &&other) noexcept
    : m_Db(other.m_Db)
{
    other.m_Db = nullptr;
}

EndurainUploadStateStore& EndurainUploadStateStore::operator=(EndurainUploadStateStore &&other) noexcept
{
    if (this != &other) {
        if (m_Db != nullptr) {
            sqlite3_close(m_Db);
        }
        m_Db = other.m_Db;
        other.m_Db = nullptr;
    }
    return *this;
}

EndurainUploadStateStore::~EndurainUploadStateStore()
{
    if (m_Db != nullptr) {
        sqlite3_close(m_Db);
    }
}

void EndurainUploadStateStore::EnsureSchema()
{
    const char *sql =
        "create table if not exists endurain_uploaded_activities(" \
        "device_serial integer not null," \
        "fit_time_created integer not null," \
        "fit_file_type integer not null," \
        "file_name text not null," \
        "uploaded_at integer not null default (strftime('%s', 'now'))," \
        "primary key(device_serial, fit_time_created, fit_file_type, file_name))";

    char *error = nullptr;
    const int rc = sqlite3_exec(m_Db, sql, nullptr, nullptr, &error);
    if (rc != SQLITE_OK) {
        const std::string message = error != nullptr ? error : sqlite3_errmsg(m_Db);
        if (error != nullptr) {
            sqlite3_free(error);
        }
        throw std::runtime_error(message);
    }
}

bool EndurainUploadStateStore::HasUploaded(const EndurainUploadRecord &record) const
{
    SqliteStatement statement(
        m_Db,
        "select 1 from endurain_uploaded_activities where device_serial = ? and fit_time_created = ? and fit_file_type = ? and file_name = ?");

    sqlite3_bind_int64(statement.Get(), 1, static_cast<sqlite3_int64>(record.device_serial));
    sqlite3_bind_int64(statement.Get(), 2, static_cast<sqlite3_int64>(record.fit_time_created));
    sqlite3_bind_int(statement.Get(), 3, record.fit_file_type);
    sqlite3_bind_text(statement.Get(), 4, record.file_name.c_str(), -1, SQLITE_TRANSIENT);

    const int rc = sqlite3_step(statement.Get());
    if (rc == SQLITE_ROW) {
        return true;
    }
    if (rc == SQLITE_DONE) {
        return false;
    }

    throw std::runtime_error(sqlite3_errmsg(m_Db));
}

void EndurainUploadStateStore::MarkUploaded(const EndurainUploadRecord &record)
{
    SqliteStatement statement(
        m_Db,
        "insert into endurain_uploaded_activities(device_serial, fit_time_created, fit_file_type, file_name) values(?, ?, ?, ?) on conflict(device_serial, fit_time_created, fit_file_type, file_name) do nothing");

    sqlite3_bind_int64(statement.Get(), 1, static_cast<sqlite3_int64>(record.device_serial));
    sqlite3_bind_int64(statement.Get(), 2, static_cast<sqlite3_int64>(record.fit_time_created));
    sqlite3_bind_int(statement.Get(), 3, record.fit_file_type);
    sqlite3_bind_text(statement.Get(), 4, record.file_name.c_str(), -1, SQLITE_TRANSIENT);

    const int rc = sqlite3_step(statement.Get());
    if (rc != SQLITE_DONE) {
        throw std::runtime_error(sqlite3_errmsg(m_Db));
    }
}

EndurainClient::EndurainClient(const EndurainConfig &config)
    : m_Config(config)
{
}

std::string EndurainClient::Authenticate() const
{
    Json::Value request;
    request["username"] = m_Config.username;
    request["password"] = m_Config.password;

    Json::StreamWriterBuilder builder;
    const std::string body = Json::writeString(builder, request);
    const CurlResponse response = PerformJsonPost(
        m_Config,
        BuildApiUrl(m_Config.base_url, "/api/v1/auth/login"),
        body);
    if (response.status_code != 200 && response.status_code != 201) {
        std::ostringstream msg;
        msg << "Endurain auth failed with HTTP " << response.status_code;
        throw std::runtime_error(msg.str());
    }

    return ParseEndurainAccessToken(response.body);
}

void EndurainClient::UploadActivityFile(
    const std::string &file_path,
    const std::string &file_name,
    const std::string &access_token) const
{
    const CurlResponse response = PerformMultipartUpload(
        m_Config,
        BuildApiUrl(m_Config.base_url, "/api/v1/activities/create/upload"),
        file_path,
        file_name,
        access_token);
    if (response.status_code != 200 && response.status_code != 201) {
        std::ostringstream msg;
        msg << "Endurain upload failed with HTTP " << response.status_code;
        throw std::runtime_error(msg.str());
    }
}

} // namespace FitSync