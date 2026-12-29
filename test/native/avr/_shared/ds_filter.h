/*
 * Test selection and the warning switch of the datasheet-cited suites
 * (test_ds_*).
 *
 * Each suite gives its program arguments to ds::select_tests(), and RUN_TEST
 * runs a test only when its name matches:
 *
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-f m27c512"
 *   pio test -e native_ds -a "-f m27c1001,2764a"
 *   pio test -e native_ds -a "-f test_*_check_chip_id"
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-n test_m27c512_check_chip_id"
 *   pio test -e native_ds -a "-c 27C512"
 *   pio test -v -e native_ds -a "-W"
 *   pio test -v -e native_ds -f native/avr/test_ds_eprom -a "-l -f m27c512"
 *
 * The options -f, -x and -n match the name of the test only, not the file of
 * the suite. A firmware suite runs each test on Rev 2.2, and on Rev 0/1 when
 * the routes of the test differ between the two (_shared/ds_shields.h). The
 * name ends in the shield: _rev22 or _rev01. So "-f rev01" selects the Rev
 * 0/1 runs.
 *
 * -f LIST   run only the tests whose name includes a pattern of LIST
 * -x LIST   do not run the tests whose name includes a pattern of LIST
 * -n NAME   run only the test named NAME, on each shield
 * -c NAME   run only the tests of the chip NAME: each operation of each chip
 *           group (ds_groups.h) that has the chip, and the pin map test of
 *           its row. NAME is a name that the CLI takes, with or without
 *           @MANUFACTURER. The case does not matter.
 * -W        warning mode: a failed test of a firmware suite prints a
 *           WARNING line and passes
 * -l        list the names of the tests that match, and run none
 *
 * LIST is a comma list of patterns. In a pattern, * is any run of
 * characters. "-f NAME", "-f=NAME" and two -a arguments are the same.
 * -l and -W can be in any position. pio shows the list and the warnings
 * only with -v.
 *
 * Without -W (error mode), a test fails when the firmware breaks a rule of
 * the datasheet. With -W, the test prints
 *
 *   WARNING: <group or test>: <the failure message>
 *
 * and passes. A rule that the shield cannot meet (a HARDWARE rule) is a
 * warning in both modes. -W applies only to a firmware suite
 * (FIRMWARE_SUITE). A self-test of the test bench (test_ds_models) fails in
 * both modes, and so does a row check (RUN_ROW_CHECK) of a firmware suite.
 *
 * Before a test runs, the suite prints "RUN: <test name>". The output of the
 * test comes when the test ends, so after a crash that line names the test.
 *
 * The suite filter of pio (-f native/avr/<suite>) selects the suites. The
 * program argument (-a) selects the tests in them. Without -a, every test
 * runs. A test that the filter does not select is not counted.
 *
 * After its tests run, a suite exits with 0, also when a test fails: the
 * Unity summary gives the failures. A program argument that is not valid
 * stops the suite with exit code 100 (kUsageExitCode).
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

#include <sstream>
#include <string>
#include <vector>

#include "ds_groups.h"

namespace ds {

struct TestFilter {
    std::vector<std::string> include; /* -f: one pattern must occur in the name */
    std::vector<std::string> exclude; /* -x: no pattern may occur in the name */
    std::string exact;                /* -n: the name ("": any name) */
    std::string chip;                 /* -c: the chip ("": any chip) */
    bool warn = false;                /* -W */
    bool list_only = false;           /* -l */
};

inline TestFilter& test_filter() {
    static TestFilter f;
    return f;
}

/* The chips of the test that runs now. ds_part_table.h sets it for each test
 * in a group. A test that does not set it (a self-test) names no chip: -c
 * does not select it. */
struct TestChips {
    bool set = false;
    const ChipGroup* group = nullptr; /* the group that the test runs for */
    std::string part;                 /* the part of the suite's part table */
    std::string host;                 /* the HOST_<id> id of the part's row ("": none) */
    std::string row_chip;             /* the chip name of that row */
};

inline TestChips& test_chips() {
    static TestChips c;
    return c;
}

/* The pattern p, with * as any run of characters, matches the start of s. */
inline bool glob_prefix(const char* s, const char* p) {
    if (*p == 0) return true;
    if (*p == '*') {
        for (const char* t = s;; t++) {
            if (glob_prefix(t, p + 1)) return true;
            if (*t == 0) return false;
        }
    }
    return *s != 0 && *s == *p && glob_prefix(s + 1, p + 1);
}

/* The pattern occurs somewhere in the name. */
inline bool glob_in(const char* name, const std::string& pattern) {
    for (const char* s = name;; s++) {
        if (glob_prefix(s, pattern.c_str())) return true;
        if (*s == 0) return false;
    }
}

inline bool any_in(const char* name, const std::vector<std::string>& patterns) {
    for (const std::string& p : patterns) {
        if (glob_in(name, p)) return true;
    }
    return false;
}

/* The name suffix of a run on each shield, indexed by ds::Shield. */
static const char* const kShieldSuffixes[] = {"_rev22", "_rev01"};

/* The name without its shield suffix. */
inline std::string without_shield(const std::string& name) {
    for (const char* suffix : kShieldSuffixes) {
        const std::string s(suffix);
        if (name.size() > s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0) {
            return name.substr(0, name.size() - s.size());
        }
    }
    return name;
}

/* -c: the test that runs now has the chip. */
inline bool chip_selected() {
    const std::string& chip = test_filter().chip;
    if (chip.empty()) return true;
    const TestChips& t = test_chips();
    if (!t.set) return false;
    if (t.group) return group_has_chip(*t.group, chip);
    return same_text(t.part, chip) || chip_matches(t.row_chip, chip) || (!t.host.empty() && chip_on_host(chip, t.host));
}

inline bool selected(const char* name) {
    const TestFilter& f = test_filter();
    if (!f.exact.empty() && f.exact != name && f.exact != without_shield(name)) return false;
    if (!f.include.empty() && !any_in(name, f.include)) return false;
    return !any_in(name, f.exclude) && chip_selected();
}

inline void split_list(const std::string& list, std::vector<std::string>* out) {
    std::istringstream in(list);
    std::string p;
    while (std::getline(in, p, ',')) {
        if (!p.empty()) out->push_back(p);
    }
}

/* The exit code of a suite whose program arguments are not valid. pio reads
 * an exit code that is a signal number (1-31, 34, 64 on Linux) as a signal,
 * so the code is above 64. */
static const int kUsageExitCode = 100;

inline int filter_usage(const std::string& error) {
    UnityPrint(("ERROR: " + error).c_str());
    UNITY_PRINT_EOL();
    UnityPrint(
        "Options: -f LIST, -x LIST, -n NAME, -c NAME, -W, -l (LIST: comma list, * is any run of characters)");
    UNITY_PRINT_EOL();
    return kUsageExitCode;
}

/* The kind of a suite. A firmware suite tests the firmware against the
 * datasheets: -W changes its failures to warnings. A self-test suite tests
 * the test bench (the socket, the models, the groups reader, the filter and
 * the shield rule): it takes -W and ignores it, so each failure fails. */
enum SuiteKind { SELF_TEST_SUITE, FIRMWARE_SUITE };

/* Call first in main(). Returns nonzero when the arguments are not valid:
 * main() then returns it. */
inline int select_tests(int argc, char** argv, SuiteKind kind = SELF_TEST_SUITE) {
    /* pio test -a "-f m27c512" gives one argument with a space in it. Split
     * each argument at its spaces, as a shell does. argv[0] is the program. */
    std::vector<std::string> words;
    for (int i = 1; i < argc; i++) {
        std::istringstream in(argv[i]);
        std::string w;
        while (in >> w) words.push_back(w);
    }
    TestFilter f;
    for (size_t i = 0; i < words.size(); i++) {
        const std::string& w = words[i];
        if (w == "-l") {
            f.list_only = true;
            continue;
        }
        if (w == "-W") {
            f.warn = kind == FIRMWARE_SUITE;
            continue;
        }
        if (w.size() < 2 || w[0] != '-' || (w[1] != 'f' && w[1] != 'x' && w[1] != 'n' && w[1] != 'c') ||
            (w.size() > 2 && w[2] != '=')) {
            return filter_usage("unknown option " + w);
        }
        std::string value;
        if (w.size() > 2) {
            value = w.substr(3);
        } else if (i + 1 < words.size()) {
            value = words[++i];
        }
        if (value.empty()) return filter_usage("no value for " + w.substr(0, 2));
        if (w[1] == 'n') {
            f.exact = value;
        } else if (w[1] == 'c') {
            f.chip = value;
        } else {
            split_list(value, w[1] == 'f' ? &f.include : &f.exclude);
        }
    }
    if (!f.chip.empty() && !chip_known(f.chip)) {
        return filter_usage("no chip group has " + f.chip);
    }
    test_filter() = f;
    return 0;
}

/* Call last in main() and return its value. The Unity summary gives the
 * failures, and pio counts them from it. pio reads a nonzero exit code as a
 * signal or an error of the program and adds an ERRORED case, so the suite
 * exits with 0 after its tests run, also when a test fails. */
inline int end_tests() {
    UNITY_END();
    return 0;
}

/* Collects what the program writes to stdout (Unity writes there with
 * putchar) until release(). */
class OutputCapture {
   public:
    OutputCapture() {
        fflush(stdout);
        saved_ = stdout;
        stream_ = open_memstream(&buffer_, &size_);
        if (stream_) stdout = stream_;
    }
    ~OutputCapture() { release(); }

    std::string release() {
        std::string text;
        if (stream_) {
            fflush(stream_);
            stdout = saved_;
            fclose(stream_);
            text.assign(buffer_, size_);
            free(buffer_);
            stream_ = nullptr;
            buffer_ = nullptr;
        }
        return text;
    }

   private:
    FILE* saved_ = nullptr;
    FILE* stream_ = nullptr;
    char* buffer_ = nullptr;
    size_t size_ = 0;
};

/* Prints the name of the test that starts. The test output is captured
 * until the test ends, so this line is the name in the log of a crash. */
inline void print_test_start(const char* name) {
    printf("RUN: %s\n", name);
    fflush(stdout);
}

/* The output of a failed test: each Unity FAIL line names the chip group
 * `group` before its message. In warning mode the line becomes
 * "WARNING: <label>: <message>". The other lines stay. */
inline std::string failure_lines(const std::string& out, const std::string& group, const std::string& label,
                                 bool warn) {
    std::string result;
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        const size_t fail = line.find(":FAIL");
        if (fail == std::string::npos) {
            result += line + "\n";
            continue;
        }
        std::string message = line.substr(fail + 5);
        if (!message.empty() && message[0] == ':') message.erase(0, 1);
        if (!message.empty() && message[0] == ' ') message.erase(0, 1);
        if (message.empty()) message = "the test failed";
        if (warn) {
            result += "WARNING: " + label + ": " + message + "\n";
        } else {
            /* Unity ends the line after the test: the FAIL line has no EOL. */
            result += line.substr(0, fail) + ":FAIL: " + (group.empty() ? "" : group + ": ") + message;
        }
    }
    return result;
}

/* UnityDefaultTestRun() with the output of the test captured. A failure
 * names the chip group of the test. In warning mode a failure becomes a
 * WARNING line, and the test passes. */
inline void run_captured(UnityTestFunction func, const char* name, int line, bool warn) {
    Unity.CurrentTestName = name;
    Unity.CurrentTestLineNumber = (UNITY_LINE_TYPE)line;
    Unity.NumberOfTests++;
    UNITY_CLR_DETAILS();
    print_test_start(name);
    OutputCapture capture;
    UNITY_EXEC_TIME_START();
    if (TEST_PROTECT()) {
        setUp();
        func();
    }
    if (TEST_PROTECT()) {
        tearDown();
    }
    UNITY_EXEC_TIME_STOP();
    std::string out = capture.release();
    if (Unity.CurrentTestFailed) {
        const TestChips& t = test_chips();
        const std::string group = t.group ? t.group->id : std::string();
        const std::string label = t.group ? group + " (" + name + ")" : std::string(name);
        out = failure_lines(out, group, label, warn);
        if (warn) Unity.CurrentTestFailed = 0;
    }
    fputs(out.c_str(), stdout);
    UnityConcludeTest();
}

/* RUN_TEST of the datasheet suites. A test with a generated name (the part
 * tables) calls it directly. */
inline void run_test(UnityTestFunction func, const char* name, int line) {
    if (!selected(name)) return;
    if (test_filter().list_only) {
        UnityPrint(name);
        UNITY_PRINT_EOL();
        return;
    }
    run_captured(func, name, line, test_filter().warn);
}

/* RUN_TEST of a check of the suite's own data (a database row value that no
 * datasheet rule catches). -W does not change its failure to a warning. */
inline void run_row_check(UnityTestFunction func, const char* name, int line) {
    if (!selected(name)) return;
    if (test_filter().list_only) {
        UnityPrint(name);
        UNITY_PRINT_EOL();
        return;
    }
    run_captured(func, name, line, false);
}

}  // namespace ds

#undef RUN_TEST
#define RUN_TEST(func) ds::run_test(func, #func, __LINE__)
#define RUN_ROW_CHECK(func) ds::run_row_check(func, #func, __LINE__)
