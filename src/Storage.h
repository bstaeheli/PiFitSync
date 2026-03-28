#pragma once

#include "AntMessage.h"
#include "LinuxUtil.h"                  // for the Buffer definition

namespace FitSync
{
    inline bool IsMonitoringFileType(AntfsFileSubType t)
    {
        return t == FST_MONITORING_A
            || t == FST_MONITORING_DAILY
            || t == FST_MONITORING_B;
    }

    inline bool IsEndurainUploadEligible(AntfsFileSubType t)
    {
        return t == FST_ACTIVITY || IsMonitoringFileType(t);
    }

    inline const char *FileTypeName(AntfsFileSubType t)
    {
        switch (t) {
        case FST_ACTIVITY:         return "Activity";
        case FST_MONITORING_A:     return "Monitoring";
        case FST_MONITORING_DAILY: return "Monitoring";
        case FST_MONITORING_B:     return "Monitoring";
        case FST_WORKOUT:          return "Workout";
        case FST_COURSE:           return "Course";
        case FST_SPORT:            return "Sport";
        case FST_DEVICE:           return "Device";
        case FST_SETTING:          return "Setting";
        default:                   return "Unknown";
        }
    }

    std::string GetBaseStoragePath();
    std::string GetDeviceStoragePath(unsigned device_serial);
    std::string GetFileStoragePath(unsigned device_serial, AntfsFileSubType t);

    void PutKey (unsigned device_serial, const Buffer &key);
    Buffer GetKey(unsigned device_serial);
    void RemoveKey(unsigned device_serial);

    void MarkSuccessfulSync(unsigned device_serial);
    time_t GetLastSuccessfulSync(unsigned device_serial);

    bool IsBlackListed(int manufacturer, int device);
    bool IsBlackListed(unsigned int device_serial);

}; // end namespace FitSync

/*
    Local Variables:
    mode: c++
    End:
*/
