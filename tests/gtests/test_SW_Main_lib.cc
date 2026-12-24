#include "include/filefuncs.h"      // for LogError
#include "include/generic.h"        // for LOGERROR, LOGWARN
#include "include/SW_datastructs.h" // for LOG_INFO, SW_DOMAIN
#include "include/SW_Defines.h"     // for ROOT_PROC
#include "include/SW_Files.h"       // for SW_F_check_fatal_log
#include "include/SW_Main_lib.h"    // for sw_init_logs, sw_fail_on_error
#include "gmock/gmock.h"            // for HasSubstr, MakePredicateFormatte...
#include "gtest/gtest.h"            // for Test, Message, AssertionResult
#include <stddef.h>                 // for NULL


using ::testing::HasSubstr;

namespace {
TEST(MessagesTest, WarningsAndErrors) {
    LOG_INFO LogInfo;

    sw_init_logs(NULL, &LogInfo);

    LogError(&LogInfo, LOGWARN, "This is a %s.", "warning");
    LogError(&LogInfo, LOGWARN, "This is a second %s.", "warning");
    LogError(&LogInfo, LOGERROR, "This is an %s.", "error");

    EXPECT_EQ(LogInfo.numWarnings, 2);
    EXPECT_TRUE(LogInfo.stopRun);

    EXPECT_THAT(LogInfo.warningMsgs[0], HasSubstr("This is a warning."));
    EXPECT_THAT(LogInfo.warningMsgs[1], HasSubstr("This is a second warning."));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("This is an error."));
}

TEST(MessagesTest, LimitOfSimulationErrors) {
    LOG_INFO LogInfo;
    SW_DOMAIN SW_Domain;

    sw_init_logs(NULL, &LogInfo);

    SW_Domain.rank = ROOT_PROC;
    SW_Domain.nErrBeforeFail = 2;

    // Expect no error if fewer sites fail than the limit
    LogInfo.numDomainErrors = 0;
    SW_F_check_fatal_log(&SW_Domain, &LogInfo);
    EXPECT_FALSE(LogInfo.stopRun);

    LogInfo.numDomainErrors = 1;
    SW_F_check_fatal_log(&SW_Domain, &LogInfo);
    EXPECT_FALSE(LogInfo.stopRun);

    // Expect error if the limit is reached
    LogInfo.numDomainErrors = 2;
    SW_F_check_fatal_log(&SW_Domain, &LogInfo);
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(
        LogInfo.errorMsg,
        HasSubstr("2 sites failed; program stops if 2 or more sites fail")
    );
}

TEST(MessagesDeathTest, FailOnErrorDeath) {
    LOG_INFO LogInfo;

    sw_init_logs(NULL, &LogInfo);

    LogError(&LogInfo, LOGERROR, "This is an %s.", "error");

    EXPECT_EQ(LogInfo.numWarnings, 0);
    EXPECT_TRUE(LogInfo.stopRun);

#if defined(SWMPI)
    GTEST_SKIP() << "Death tests are incompatible with mpi-mode SOILWAT2";
#else
    EXPECT_DEATH_IF_SUPPORTED(
        sw_fail_on_error(ROOT_PROC, &LogInfo), "This is an error."
    )
#if defined(SWNETCDF)
        << "One reason this death test can fail is if the main test thread\n"
           "opens a netCDF file with file locking. A file lock may cause the\n"
           "death test thread to error during setup, i.e., before executing\n"
           "the test itself, and thus the death test fails.\n"
           "If the file lock is due to HDF5, then quickly checking that with\n"
           "'export HDF5_USE_FILE_LOCKING=FALSE' before running the tests\n"
           "may provide information.";
#else
        ;
#endif
#endif
}
} // namespace
