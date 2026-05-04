#pragma once

#include "Endurain.h"
#include "FitFile.h"
#include "LinuxUtil.h"
#include "Storage.h"

#include <functional>
#include <string>

namespace FitSync {

std::string BaseName(const std::string &path);

struct EndurainUploadWorkflowCallbacks
{
    std::function<bool(const EndurainUploadRecord &record)> has_uploaded;
    std::function<void(const EndurainUploadRecord &record)> mark_uploaded;
    std::function<std::string()> authenticate;
    std::function<std::string()> refresh;
    std::function<void(const std::string &file_path, const std::string &file_name, const std::string &access_token)> upload_file;
    std::function<void()> on_disable;
    std::function<void(const std::string &message)> log_info;
    std::function<void(const std::string &message)> log_error;
};

class EndurainUploadWorkflow
{
public:
    EndurainUploadWorkflow() = default;
    explicit EndurainUploadWorkflow(EndurainUploadWorkflowCallbacks callbacks);

    void SetCallbacks(EndurainUploadWorkflowCallbacks callbacks);

    void DisableUploadsForRun(const std::string &reason);
    void UploadAfterCopy(const std::string &file_path, const fit::FitFileId &fid, const std::string &file_name, const std::string &content_hash = "");

    bool enabled = false;
    bool auth_blocked = false;
    std::string access_token;

private:
    EndurainUploadWorkflowCallbacks m_Callbacks;
};

bool ShouldCopyFitFile(AntfsFileSubType file_type, bool all_files);
bool ShouldArchiveWithoutEndurainPostProcessing(AntfsFileSubType file_type);
bool ProcessParsedFitFile(
    const std::string &path,
    const Buffer &fit_file,
    const fit::FitFileId &fid,
    bool all_files,
    EndurainUploadWorkflow *upload_workflow);

} // namespace FitSync