#pragma once

/** Neutral FIT file type definitions, independent of any protocol implementation. */

namespace FitSync {

    enum FitFileSubType {
        FST_DEVICE             = 1,
        FST_SETTING            = 2,
        FST_SPORT              = 3,
        FST_ACTIVITY           = 4,
        FST_WORKOUT            = 5,
        FST_COURSE             = 6,
        FST_SCHEDULES          = 7,
        FST_WEIGHT             = 9,
        FST_TOTALS             = 10,
        FST_GOALS              = 11,
        FST_BLOOD_PRESSURE     = 14,
        FST_MONITORING_A       = 15,
        FST_ACTIVITY_SUMMARY   = 20,
        FST_MONITORING_DAILY   = 28,
        FST_MONITORING_B       = 32,
        FST_MULTISPORT         = 33
    };

} // namespace FitSync

/*
    Local Variables:
    mode: c++
    End:
*/
