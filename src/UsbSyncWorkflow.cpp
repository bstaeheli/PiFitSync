#include "UsbSyncWorkflow.h"

#include <sstream>
#include <sys/types.h>
#include <sys/stat.h>
#include <utime.h>

namespace FitSync {

std::string BaseName(const std::string &path)
{
    auto p = path.find_last_of("/\\");
    if (p == std::string::npos)
        return path;
    else
        return path.substr(p + 1);
}

EndurainUploadWorkflow::EndurainUploadWorkflow(EndurainUploadWorkflowCallbacks callbacks)
    : m_Callbacks(std::move(callbacks))
{
}

void EndurainUploadWorkflow::SetCallbacks(EndurainUploadWorkflowCallbacks callbacks)
{
    m_Callbacks = std::move(callbacks);
}

void EndurainUploadWorkflow::DisableUploadsForRun(const std::string &reason)
{
    enabled = false;
    auth_blocked = true;
    access_token.clear();
    if (m_Callbacks.on_disable) {
        m_Callbacks.on_disable();
    }
    if (m_Callbacks.log_error) {
        m_Callbacks.log_error(reason);
    }
}

void EndurainUploadWorkflow::UploadAfterCopy(
    const std::string &file_path,
    const fit::FitFileId &fid,
    const std::string &file_name)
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
        if (m_Callbacks.has_uploaded && m_Callbacks.has_uploaded(record)) {
            return;
        }
    }
    catch (const std::exception &e) {
        DisableUploadsForRun(std::string("Endurain uploads disabled for this run: state DB read failed: ") + e.what());
        return;
    }

    if (access_token.empty() && !auth_blocked) {
        try {
            if (m_Callbacks.authenticate) {
                access_token = m_Callbacks.authenticate();
            }
        }
        catch (const std::exception &e) {
            auth_blocked = true;
            if (m_Callbacks.log_error) {
                m_Callbacks.log_error(std::string("Endurain authentication failed: ") + e.what());
            }
            return;
        }
    }

    if (auth_blocked || access_token.empty()) {
        return;
    }

    auto type_name = FileTypeName(static_cast<AntfsFileSubType>(fid.Type.value));

    try {
        if (m_Callbacks.upload_file) {
            m_Callbacks.upload_file(file_path, file_name, access_token);
        }
    }
    catch (const EndurainAuthExpiredException &) {
        if (m_Callbacks.log_info) {
            m_Callbacks.log_info("Endurain upload got 401, attempting token refresh");
        }
        try {
            if (m_Callbacks.refresh) {
                access_token = m_Callbacks.refresh();
            }
            else {
                DisableUploadsForRun("Endurain auth expired and no refresh callback configured");
                return;
            }
        }
        catch (const std::exception &re) {
            DisableUploadsForRun(std::string("Endurain token refresh failed after 401: ") + re.what());
            return;
        }

        try {
            if (m_Callbacks.upload_file) {
                m_Callbacks.upload_file(file_path, file_name, access_token);
            }
        }
        catch (const std::exception &e2) {
            DisableUploadsForRun(std::string("Endurain upload failed after refresh retry: ") + e2.what());
            return;
        }
    }
    catch (const std::exception &e) {
        if (m_Callbacks.log_error) {
            m_Callbacks.log_error(std::string("Endurain ") + type_name + " upload failed for " + file_name + ": " + e.what());
        }
        return;
    }

    try {
        if (m_Callbacks.mark_uploaded) {
            m_Callbacks.mark_uploaded(record);
        }
    }
    catch (const std::exception &e) {
        DisableUploadsForRun(std::string("Endurain uploads disabled for this run: state DB write failed: ") + e.what());
        return;
    }

    if (m_Callbacks.log_info) {
        m_Callbacks.log_info(std::string("Uploaded ") + type_name + " FIT file to Endurain: " + file_name);
    }
}

bool ShouldCopyFitFile(AntfsFileSubType file_type, bool all_files)
{
    return all_files || file_type == FST_ACTIVITY || IsMonitoringFileType(file_type);
}

bool ProcessParsedFitFile(
    const std::string &path,
    const Buffer &fit_file,
    const fit::FitFileId &fid,
    bool all_files,
    EndurainUploadWorkflow *upload_workflow)
{
    const auto file_type = static_cast<AntfsFileSubType>(fid.Type.value);
    if (!ShouldCopyFitFile(file_type, all_files)) {
        return false;
    }

    auto storage_path = GetFileStoragePath(fid.SerialNumber, file_type);
    const std::string target_path = storage_path + "/" + BaseName(path);
    WriteData(target_path, fit_file);

    struct utimbuf tb;
    tb.actime = tb.modtime = fid.TimeCreated;
    utime(target_path.c_str(), &tb);

    if (upload_workflow != nullptr && IsEndurainUploadEligible(file_type)) {
        upload_workflow->UploadAfterCopy(target_path, fid, BaseName(target_path));
    }

    return true;
}

} // namespace FitSync