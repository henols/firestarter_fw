/*
 * Test selection by name for the datasheet-cited suites (test_ds_*).
 *
 * Each suite gives its program arguments to ds::select_tests(), and RUN_TEST
 * runs a test only when its name matches:
 *
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-f m27c512"
 *   pio test -e native_ds_strict -a "-f m27c1001,2764a"
 *   pio test -e native_ds -a "-f test_*_check_chip_id"
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-n test_m27c512_check_chip_id"
 *   pio test -e native_ds -a "-x breaks_only_tracked_rules"
 *   pio test -v -e native_ds -f native/avr/test_ds_eprom -a "-l -f m27c512"
 *
 * The options match the name of the test only, not the file of the suite.
 * A firmware suite runs each test on each shield, and the name ends in the
 * shield: _rev22 or _rev01 (_shared/ds_shields.h). So "-f rev01" selects
 * the Rev 0/1 runs.
 *
 * -f LIST   run only the tests whose name includes a pattern of LIST
 * -x LIST   do not run the tests whose name includes a pattern of LIST
 * -n NAME   run only the test named NAME, on each shield
 * -l        list the names of the tests that match, and run none
 *
 * LIST is a comma list of patterns. In a pattern, * is any run of
 * characters. "-f NAME", "-f=NAME" and two -a arguments are the same.
 * -l can be in any position. pio shows the list only with -v.
 *
 * The suite filter of pio (-f native/avr/<suite>) selects the suites. The
 * program argument (-a) selects the tests in them. Without -a, every test
 * runs. A test that the filter does not select is not counted.
 */
#pragma once

#include <unity.h>

#include <sstream>
#include <string>
#include <vector>

#include "ds_trace.h"
#if DS_TRACE
#include <stdio.h>
#include <stdlib.h>
#endif

namespace ds {

struct TestFilter {
    std::vector<std::string> include; /* -f: one pattern must occur in the name */
    std::vector<std::string> exclude; /* -x: no pattern may occur in the name */
    std::string exact;                /* -n: the name ("": any name) */
    bool list_only = false;
};

inline TestFilter& test_filter() {
    static TestFilter f;
    return f;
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

inline bool selected(const char* name) {
    const TestFilter& f = test_filter();
    if (!f.exact.empty() && f.exact != name && f.exact != without_shield(name)) return false;
    if (!f.include.empty() && !any_in(name, f.include)) return false;
    return !any_in(name, f.exclude);
}

inline void split_list(const std::string& list, std::vector<std::string>* out) {
    std::istringstream in(list);
    std::string p;
    while (std::getline(in, p, ',')) {
        if (!p.empty()) out->push_back(p);
    }
}

inline int filter_usage(const std::string& error) {
    UnityPrint(("ERROR: " + error).c_str());
    UNITY_PRINT_EOL();
    UnityPrint("Options: -f LIST, -x LIST, -n NAME, -l (LIST: comma list, * is any run of characters)");
    UNITY_PRINT_EOL();
    return 1;
}

/* Call first in main(). Returns nonzero when the arguments are not valid:
 * main() then returns it. */
inline int select_tests(int argc, char** argv) {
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
        if (w.size() < 2 || w[0] != '-' || (w[1] != 'f' && w[1] != 'x' && w[1] != 'n') ||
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
        } else {
            split_list(value, w[1] == 'f' ? &f.include : &f.exclude);
        }
    }
    test_filter() = f;
    return 0;
}

#if DS_TRACE
/* The suite folder of a source file path: ".../test_ds_eprom/x.cpp" gives
 * "test_ds_eprom". */
inline std::string suite_of(const char* file) {
    std::string f(file);
    const size_t end = f.find_last_of('/');
    if (end == std::string::npos) return "?";
    const size_t start = f.find_last_of('/', end - 1);
    return f.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start + 1));
}

/* Runs the test and appends its trace line (ds_trace.h). */
inline void run_traced(UnityTestFunction func, const char* name, int line, const char* file) {
    trace_hash() = 0xCBF29CE484222325ULL;
    const UNITY_COUNTER_TYPE failures = Unity.TestFailures;
    const UNITY_COUNTER_TYPE ignores = Unity.TestIgnores;
    UnityDefaultTestRun(func, name, line);
    const char* out = getenv("DS_TRACE_OUT");
    if (out == nullptr) return;
    FILE* f = fopen(out, "a");
    if (f == nullptr) return;
    const TracePart& t = trace_part();
    fprintf(f, "%s|%s|%s|%s|%016llx|%016llx|%d|%d\n", suite_of(file).c_str(), name, t.part.c_str(), t.op.c_str(),
            (unsigned long long)t.key, (unsigned long long)trace_hash(), Unity.TestFailures != failures,
            Unity.TestIgnores != ignores);
    fclose(f);
    trace_part() = TracePart();
}
#endif

/* RUN_TEST of the datasheet suites. A test with a generated name (the part
 * tables) calls it directly. */
inline void run_test(UnityTestFunction func, const char* name, int line, const char* file = __builtin_FILE()) {
    if (!selected(name)) return;
    if (test_filter().list_only) {
        UnityPrint(name);
        UNITY_PRINT_EOL();
        return;
    }
#if DS_TRACE
    run_traced(func, name, line, file);
#else
    (void)file;
    UnityDefaultTestRun(func, name, line);
#endif
}

}  // namespace ds

#undef RUN_TEST
#define RUN_TEST(func) ds::run_test(func, #func, __LINE__)
