#include "include/filefuncs.h"      // for CopyFile, GetALine
#include "include/generic.h"        // for Bool, swFALSE, swTRUE
#include "include/SW_datastructs.h" // for LOG_INFO
#include "include/SW_Main_lib.h"    // for sw_init_logs
#include "gmock/gmock.h"            // for HasSubstr, MakePredicateFormatte...
#include "gtest/gtest.h"            // for Test, Message, AssertionResult
#include <stddef.h>                 // for NULL
#include <stdio.h>                  // for FILE, fclose, fileno, fopen, ...
#include <string>                   // for string
#include <vector>                   // for vector


using ::testing::HasSubstr;

namespace {
const int bufSize = 16;

// Read all lines of `content` with `GetALine()` and a buffer of `bufSize`
std::vector<std::string> readLines(
    const std::string &content, LOG_INFO *LogInfo
) {
    std::vector<std::string> lines;
    char buf[bufSize] = {'\0'};

    sw_init_logs(NULL, LogInfo);

    FILE *f = tmpfile();
    if (f == NULL) {
        ADD_FAILURE() << "Failed to create a temporary file.";
        return lines;
    }

    EXPECT_GE(fputs(content.c_str(), f), 0);
    EXPECT_EQ(fseek(f, 0L, SEEK_SET), 0);

    while (GetALine(f, buf, bufSize, LogInfo) != swFALSE) {
        lines.emplace_back(buf);
    }

    (void) fclose(f);

    return lines;
}

// Expect that lines are read without error
void expectLines(
    const std::string &content, const std::vector<std::string> &expected
) {
    LOG_INFO LogInfo;

    EXPECT_EQ(readLines(content, &LogInfo), expected) << content;
    EXPECT_FALSE(LogInfo.stopRun) << content;
}

// Expect that `expected` lines are read before the error "Line too long"
void expectTooLong(
    const std::string &content, const std::vector<std::string> &expected
) {
    LOG_INFO LogInfo;

    EXPECT_EQ(readLines(content, &LogInfo), expected) << content;
    EXPECT_TRUE(LogInfo.stopRun) << content;
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("Line too long")) << content;
}

// File descriptor that the next opened file receives (lowest available one)
int nextFileDescriptor(const std::string &fileName) {
    FILE *f = fopen(fileName.c_str(), "r");
    if (f == NULL) {
        ADD_FAILURE() << "Failed to open " << fileName;
        return -1;
    }

    const int fd = fileno(f);
    (void) fclose(f);

    return fd;
}

TEST(FileFuncsTest, GetALineCommentsAndBlankLines) {
    expectLines("", {});
    expectLines("# a\n\n  \n1 # b\r\n\r\n2  \n", {"1", "2"});
}

TEST(FileFuncsTest, GetALineLastLineWithoutNewline) {
    expectLines("1\n2", {"1", "2"});
    expectLines("1\r\n2\r", {"1", "2"});
    expectLines("1\n# a", {"1"});

    // Last line fills the buffer
    const std::string full(bufSize - 1, 'x');
    expectLines("1\n" + full, {"1", full});
    expectLines("1\n" + full + "\r", {"1", full});
}

TEST(FileFuncsTest, GetALineMaximumLineLength) {
    for (const std::string eol : {"\n", "\r\n"}) {
        // Lines of up to `bufSize - 1` characters are complete and do not
        // affect the next line
        for (int n = bufSize - 3; n <= bufSize - 1; n++) {
            const std::string line(n, 'x');
            const std::string comment = "#" + std::string(n - 1, 'x');

            const std::string lineEol = std::string(line).append(eol);
            const std::string next = std::string("2").append(eol);

            expectLines(lineEol + next, {line, "2"});
            expectLines(std::string(comment).append(eol) + next, {"2"});
            expectLines(std::string(lineEol).append(eol) + next, {line, "2"});
        }
    }
}

TEST(FileFuncsTest, GetALineTooLong) {
    for (const std::string eol : {"", "\n", "\r\n"}) {
        for (const int n : {bufSize, bufSize + 1, 2 * bufSize, 5 * bufSize}) {
            const std::string line(n, 'x');
            const std::string comment = "#" + std::string(n - 1, 'x');

            expectTooLong(line + eol, {});
            expectTooLong(std::string("1\n").append(line).append(eol), {"1"});
            expectTooLong(
                std::string("1\n").append(comment).append(eol), {"1"}
            );
        }
    }

    // A carriage return within a line is not a line ending
    expectTooLong(std::string(bufSize - 1, 'x') + "\ry\n", {});
}

TEST(FileFuncsTest, CopyFile) {
    const std::string from = testing::TempDir() + "sw2_test_CopyFile_from";
    const std::string to = testing::TempDir() + "sw2_test_CopyFile_to";
    const std::string noDir = testing::TempDir() + "sw2_test_noDir/file";
    const std::string content = "1\n2";
    char buf[bufSize] = {'\0'};
    LOG_INFO LogInfo;

    FILE *f = fopen(from.c_str(), "w");
    ASSERT_NE(f, nullptr);
    EXPECT_GE(fputs(content.c_str(), f), 0);
    EXPECT_EQ(fclose(f), 0);

    // Copy is identical
    sw_init_logs(NULL, &LogInfo);
    EXPECT_TRUE(CopyFile(from.c_str(), to.c_str(), &LogInfo));
    EXPECT_FALSE(LogInfo.stopRun);

    f = fopen(to.c_str(), "r");
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(fread(buf, 1, bufSize - 1, f), content.size());
    EXPECT_EQ(fclose(f), 0);
    EXPECT_EQ(std::string(buf), content);

    // Error if the source does not exist
    sw_init_logs(NULL, &LogInfo);
    EXPECT_FALSE(CopyFile(noDir.c_str(), to.c_str(), &LogInfo));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("error opening source file"));

    // Error if the destination cannot be created; the source must be closed,
    // i.e., the lowest available file descriptor must not change
    const int fdBefore = nextFileDescriptor(from);
    sw_init_logs(NULL, &LogInfo);
    EXPECT_FALSE(CopyFile(from.c_str(), noDir.c_str(), &LogInfo));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("error opening destination file"));
    EXPECT_EQ(nextFileDescriptor(from), fdBefore);

    EXPECT_EQ(remove(from.c_str()), 0);
    EXPECT_EQ(remove(to.c_str()), 0);
}
} // namespace
