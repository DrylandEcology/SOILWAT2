#if defined(SWNETCDF)
#include "include/generic.h"         // for Bool, swFALSE, swTRUE
#include "include/myMemory.h"        // for Mem_Calloc
#include "include/SW_datastructs.h"  // for LOG_INFO, SW_PATH_INPUTS
#include "include/SW_Defines.h"      // for TimeInt
#include "include/SW_Files.h"        // for SW_F_construct, SW_F_deconstruct
#include "include/SW_Main_lib.h"     // for sw_init_logs
#include "include/SW_netCDF_Input.h" // for test_generate_weather_filenames
#include "gmock/gmock.h"             // for HasSubstr, ElementsAre
#include "gtest/gtest.h"             // for Message, TestPartResult, Test
#include <string>                    // for string, allocator
#include <vector>                    // for vector

using ::testing::ElementsAre;
using ::testing::HasSubstr;

namespace {
/**
@brief Generate weather file names (format "w_%4d_%4d.nc") of one variable
    with `generate_weather_filenames()` for the simulation years 1980 to `endYr`

@param[in] strideInfo Years per stride, start year, and end year of the
    data set (-1 if "Inf" or "NA")
@param[in] endYr Last simulation year
@param[out] startFileIndex Index of the first file that contains 1980
@param[out] LogInfo Holds information on warnings and errors

@return File names
*/
std::vector<std::string> generateWeatherFiles(
    const int strideInfo[],
    TimeInt endYr,
    unsigned int *startFileIndex,
    LOG_INFO *LogInfo
) {
    const int nVars = numVarsInKey[eSW_InWeather];
    const int iVar = 1; // any weather variable
    std::string varName = "tmax";
    std::string pattern = "%4d_%4d";
    std::string format = "w_%4d_%4d.nc";
    std::vector<char *> varInfo(NUM_INPUT_INFO, nullptr);
    std::vector<char **> inputInfo(nVars, nullptr);
    std::vector<char *> nameFormat(nVars, nullptr);
    std::vector<Bool> readInVars(nVars + 1, swFALSE);
    std::vector<std::string> names;
    SW_PATH_INPUTS pathInputs; // frees generated arrays
    unsigned int file;

    varInfo[INNCVARNAME] = varName.data();
    varInfo[INSTPATRN] = pattern.data();
    inputInfo[iVar] = varInfo.data();
    nameFormat[iVar] = format.data();
    readInVars[0] = swTRUE;
    readInVars[iVar + 1] = swTRUE;

    sw_init_logs(NULL, LogInfo);
    SW_F_init_ptrs(&pathInputs);
    SW_F_construct(&pathInputs);
    pathInputs.ncWeatherInFiles = (char ***) Mem_Calloc(
        nVars, sizeof(char **), "generateWeatherFiles()", LogInfo
    );

    if (LogInfo->stopRun == swFALSE) {
        test_generate_weather_filenames(
            nameFormat.data(),
            strideInfo,
            inputInfo.data(),
            1980,
            endYr,
            readInVars.data(),
            &pathInputs.ncWeatherInFiles,
            &pathInputs.ncWeatherInStartEndYrs,
            &pathInputs.ncNumWeatherInFiles,
            startFileIndex,
            LogInfo
        );
    }

    if (LogInfo->stopRun == swFALSE) {
        for (file = 0; file < pathInputs.ncNumWeatherInFiles; file++) {
            names.emplace_back(pathInputs.ncWeatherInFiles[iVar][file]);
        }
    }

    SW_F_deconstruct(&pathInputs);
    return names;
}

// Test that each file spans a full stride, including the last file, capped
// by the end year of the data set; e.g., MACAv2METDATA historical:
// 5-year files from 1950 to 2005 ("2000_2004", "2005_2005")
TEST(NCInTest, NCInWeatherFileNamesStrided) {
    LOG_INFO LogInfo;
    unsigned int startFileIndex = 0;
    const int strideInfo[] = {5, 1950, 2005};
    std::vector<std::string> names;

    // EndYear inside a stride: the last file ends with the stride
    names = generateWeatherFiles(strideInfo, 2003, &startFileIndex, &LogInfo);
    ASSERT_EQ(LogInfo.stopRun, swFALSE);
    ASSERT_EQ(names.size(), 11u);
    EXPECT_EQ(names.back(), "w_2000_2004.nc");
    EXPECT_EQ(startFileIndex, 6u); // "w_1980_1984.nc"

    // Last stride capped by the end year of the data set
    names = generateWeatherFiles(strideInfo, 2005, &startFileIndex, &LogInfo);
    ASSERT_EQ(LogInfo.stopRun, swFALSE);
    ASSERT_EQ(names.size(), 12u);
    EXPECT_EQ(names.back(), "w_2005_2005.nc");

    // Data set ends before EndYear: warning; later strides are not capped
    names = generateWeatherFiles(strideInfo, 2012, &startFileIndex, &LogInfo);
    ASSERT_EQ(LogInfo.stopRun, swFALSE);
    ASSERT_EQ(LogInfo.numWarnings, 1);
    EXPECT_THAT(LogInfo.warningMsgs[0], HasSubstr("Stride end year"));
    ASSERT_EQ(names.size(), 13u);
    EXPECT_EQ(names[11], "w_2005_2005.nc");
    EXPECT_EQ(names[12], "w_2010_2014.nc");
}

// Test that the single file of unstrided input ("Inf") spans the start to
// the end year of the data set (first/last simulation year if not provided)
TEST(NCInTest, NCInWeatherFileNamesUnstrided) {
    LOG_INFO LogInfo;
    unsigned int startFileIndex = 0;
    const int strideInfoStartEnd[] = {-1, 1950, 2015};
    const int strideInfoEnd[] = {-1, -1, 2005};

    EXPECT_THAT(
        generateWeatherFiles(
            strideInfoStartEnd, 2010, &startFileIndex, &LogInfo
        ),
        ElementsAre("w_1950_2015.nc")
    );
    EXPECT_EQ(LogInfo.numWarnings, 0);

    // Data set ends before EndYear: warning
    EXPECT_THAT(
        generateWeatherFiles(strideInfoEnd, 2010, &startFileIndex, &LogInfo),
        ElementsAre("w_1980_2005.nc")
    );
    ASSERT_EQ(LogInfo.numWarnings, 1);
    EXPECT_THAT(LogInfo.warningMsgs[0], HasSubstr("Stride end year"));
}

// Test that a data set that ends before it starts is an error
TEST(NCInTest, NCInWeatherFileNamesStrideEndBeforeStart) {
    LOG_INFO LogInfo;
    unsigned int startFileIndex = 0;
    const int strideInfo[] = {-1, 1990, 1985};

    EXPECT_TRUE(
        generateWeatherFiles(strideInfo, 2010, &startFileIndex, &LogInfo)
            .empty()
    );
    EXPECT_EQ(LogInfo.stopRun, swTRUE);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("earlier than the stride start"));
}

} // namespace

#endif // SWNETCDF
