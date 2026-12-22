/*
 * Test selection by name for the datasheet-cited suites (test_ds_*).
 *
 * The [env:native_ds*] envs build with UNITY_USE_COMMAND_LINE_ARGS. Then each
 * suite gives its program arguments to the option parser of Unity
 * (UnityParseOptions), and RUN_TEST runs a test only when its name matches:
 *
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-f m27c512"
 *   pio test -e native_ds_strict -a "-f m27c1001,2764a"
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-n test_m27c512_check_chip_id"
 *   pio test -e native_ds -a "-x breaks_only_tracked_rules"
 *   pio test -e native_ds -f native/avr/test_ds_eprom -a "-l"
 *
 * The parser takes "-f NAME", "-f=NAME" or two -a arguments.
 *
 * -f NAME   run only the tests whose name includes NAME (a comma list, * is a
 *           wildcard)
 * -n NAME   run only the test named NAME
 * -x NAME   do not run the tests whose name includes NAME
 * -l        list the names of the tests that match, and run none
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

namespace ds {

inline bool& list_only() {
    static bool v = false;
    return v;
}

/* Call first in main(). Returns nonzero when the arguments are not valid or
 * ask for the help text: main() then returns it. */
inline int select_tests(int argc, char** argv) {
#ifdef UNITY_USE_COMMAND_LINE_ARGS
    /* pio test -a "-f m27c512" gives one argument with a space in it. Split
     * each argument at its spaces, as a shell does. */
    static std::vector<std::string> words;
    static std::vector<char*> args;
    words.clear();
    args.clear();
    words.push_back(argc > 0 ? argv[0] : "");
    for (int i = 1; i < argc; i++) {
        std::istringstream in(argv[i]);
        std::string w;
        while (in >> w) words.push_back(w);
    }
    for (std::string& w : words) args.push_back(&w[0]);
    const int r = UnityParseOptions((int)args.size(), args.data());
    list_only() = r < 0;
    return r > 0 ? r : 0;
#else
    (void)argc;
    (void)argv;
    return 0;
#endif
}

/* RUN_TEST of the datasheet suites. A test with a generated name (the part
 * tables) calls it directly. */
inline void run_test(UnityTestFunction func, const char* name, int line) {
#ifdef UNITY_USE_COMMAND_LINE_ARGS
    Unity.CurrentTestName = name;
    if (!UnityTestMatches()) return;
    if (list_only()) {
        UnityPrint(name);
        UNITY_PRINT_EOL();
        return;
    }
#endif
    UnityDefaultTestRun(func, name, line);
}

}  // namespace ds

#undef RUN_TEST
#define RUN_TEST(func) ds::run_test(func, #func, __LINE__)
