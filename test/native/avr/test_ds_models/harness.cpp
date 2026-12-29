/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the suite runner: the reader of the chip groups
 * (_shared/ds_groups.h), the chip name of -c, and the rule that selects the
 * Rev 0/1 run of a test (routes_differ() in _shared/ds_socket.h), and the
 * warning switch -W (_shared/ds_filter.h).
 */

#include <unity.h>

#include <string.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "../_shared/ds_harness.h"

using namespace ds;

namespace {

const char* const kGroupsText =
    "{\"format\": 2, \"groups\": [\n"
    "  {\"id\": \"read:27C512\", \"protocol\": 7, \"operation\": \"read\",\n"
    "   \"key\": {\"algorithm\": 7, \"model\": \"M27C512\"},\n"
    "   \"same_spec\": [{\"host\": \"W27C512\", \"cite\": \"W27C512.pdf p.3\"}],\n"
    "   \"members\": [{\"chip\": \"27C512\", \"hosts\": [\"M27C512\", \"27C512\"]},\n"
    "                 {\"chip\": \"27C128@MICROCHIP\"},\n"
    "                 {\"chip\": \"W27C512\", \"hosts\": []}]},\n"
    "  {\"id\": \"write:2716\", \"protocol\": 11, \"operation\": \"write\",\n"
    "   \"members\": [{\"chip\": \"2716\\/A\"}]}\n"
    "]}\n";

bus_config_t bus_of(std::initializer_list<uint8_t> lines) {
    bus_config_t bus;
    memset(&bus, 0, sizeof(bus));
    memset(bus.address_lines, 0xFF, sizeof(bus.address_lines));
    int i = 0;
    for (uint8_t l : lines) bus.address_lines[i++] = l;
    bus.rw_line = 0xFF;
    bus.vpp_line = 0xFF;
    return bus;
}

bus_config_t straight_bus(int lines) {
    bus_config_t bus = bus_of({});
    for (int i = 0; i < lines; i++) bus.address_lines[i] = (uint8_t)i;
    return bus;
}

}  // namespace

void test_groups_reader_reads_the_groups(void) {
    std::vector<ChipGroup> groups;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(read_groups(kGroupsText, &groups, &error), error.c_str());
    TEST_ASSERT_EQUAL(2, groups.size());
    TEST_ASSERT_EQUAL_STRING("read:27C512", groups[0].id.c_str());
    TEST_ASSERT_EQUAL(7, groups[0].protocol);
    TEST_ASSERT_EQUAL_STRING("read", groups[0].operation.c_str());
    TEST_ASSERT_EQUAL(3, groups[0].members.size());
    TEST_ASSERT_EQUAL(2, groups[0].members[0].hosts.size());
    TEST_ASSERT_EQUAL_STRING("27C512", groups[0].members[0].hosts[1].c_str());
    TEST_ASSERT_EQUAL(0, groups[0].members[1].hosts.size());
    TEST_ASSERT_EQUAL_STRING("2716/A", groups[1].members[0].chip.c_str());
    TEST_ASSERT_EQUAL_STRING("M27C512", groups[0].model.c_str());
    TEST_ASSERT_EQUAL(1, groups[0].same_spec.size());
    TEST_ASSERT_EQUAL_STRING("W27C512", groups[0].same_spec[0].host.c_str());
    TEST_ASSERT_EQUAL_STRING("W27C512.pdf p.3", groups[0].same_spec[0].cite.c_str());
    TEST_ASSERT_NOT_NULL(same_spec_of(groups[0], "W27C512"));
    TEST_ASSERT_NULL(same_spec_of(groups[0], "M27C512"));
    TEST_ASSERT_EQUAL_STRING("", groups[1].model.c_str());
    TEST_ASSERT_EQUAL(0, groups[1].same_spec.size());
}

void test_groups_reader_refuses_a_file_that_is_not_a_groups_file(void) {
    std::vector<ChipGroup> groups;
    std::string error;
    TEST_ASSERT_FALSE(read_groups("{\"format\": 1, \"groups\": []}", &groups, &error));
    TEST_ASSERT_EQUAL_STRING("the format is not 2", error.c_str());
    TEST_ASSERT_FALSE(read_groups("{\"format\": 2}", &groups, &error));
    TEST_ASSERT_FALSE(read_groups("{\"format\": 2, \"groups\": [", &groups, &error));
    TEST_ASSERT_FALSE(read_groups("{\"format\": 2, \"groups\": [{\"id\": \"read:x\"}]}", &groups, &error));
    TEST_ASSERT_FALSE(read_groups(
        "{\"format\": 2, \"groups\": [{\"id\": \"r\", \"protocol\": 7, \"operation\": \"read\","
        " \"members\": [{\"chip\": \"x\", \"hosts\": [7]}]}]}",
        &groups, &error));
    TEST_ASSERT_FALSE(read_groups(
        "{\"format\": 2, \"groups\": [{\"id\": \"r\", \"protocol\": 7, \"operation\": \"read\","
        " \"key\": {\"model\": 7}, \"members\": []}]}",
        &groups, &error));
    TEST_ASSERT_FALSE(read_groups(
        "{\"format\": 2, \"groups\": [{\"id\": \"r\", \"protocol\": 7, \"operation\": \"read\","
        " \"same_spec\": [{\"host\": \"X\"}], \"members\": []}]}",
        &groups, &error));
    TEST_ASSERT_EQUAL_STRING("a same_spec entry of r without a host or a cite", error.c_str());
}

void test_groups_reader_reads_the_flags_of_the_key(void) {
    std::vector<ChipGroup> groups;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(read_groups(
        "{\"format\": 2, \"groups\": ["
        "{\"id\": \"write:a\", \"protocol\": 6, \"operation\": \"write\", \"key\": {\"flags\": 2050},"
        " \"members\": [{\"chip\": \"a\"}]},"
        "{\"id\": \"write:b\", \"protocol\": 6, \"operation\": \"write\", \"key\": {},"
        " \"members\": [{\"chip\": \"b\"}]}]}",
        &groups, &error), error.c_str());
    TEST_ASSERT_EQUAL_HEX16(0x0802, groups[0].flags);
    TEST_ASSERT_EQUAL_HEX16(0, groups[1].flags);
    TEST_ASSERT_FALSE(read_groups(
        "{\"format\": 2, \"groups\": [{\"id\": \"w\", \"protocol\": 6, \"operation\": \"write\","
        " \"key\": {\"flags\": \"2\"}, \"members\": [{\"chip\": \"a\"}]}]}",
        &groups, &error));
    TEST_ASSERT_EQUAL_STRING("the flags of w are not a 16-bit number", error.c_str());
}

void test_groups_file_of_the_suites_has_groups(void) {
    TEST_ASSERT_TRUE(chip_groups().size() > 0);
    TEST_ASSERT_NOT_NULL(group_of("M27C512", "read"));
    TEST_ASSERT_NULL(group_of("M27C512", "no_such_operation"));
}

/* One test stands for each member of a group, so a group has one datasheet
 * model, and a model has one group for each operation. A model in the
 * same_spec of the group has the rules of the group model. */
void test_each_group_of_the_suites_has_at_most_one_model(void) {
    std::map<std::pair<std::string, std::string>, std::string> group_of_model;
    for (const ChipGroup& g : chip_groups()) {
        std::set<std::string> models;
        for (const GroupMember& m : g.members) {
            for (const std::string& h : m.hosts) {
                if (!same_spec_of(g, h)) models.insert(h);
            }
        }
        TEST_ASSERT_TRUE_MESSAGE(models.size() <= 1, (g.id + " has more than one model").c_str());
        TEST_ASSERT_TRUE_MESSAGE(models.empty() || *models.begin() == g.model,
                                 (g.id + ": the model of its members is not the model of its key").c_str());
        for (const SameSpec& s : g.same_spec) {
            TEST_ASSERT_TRUE_MESSAGE(!g.model.empty() && s.host != g.model,
                                     (g.id + ": same_spec " + s.host + " without another group model").c_str());
            TEST_ASSERT_TRUE_MESSAGE(group_of(s.host, g.operation.c_str()) == &g,
                                     (g.id + ": same_spec " + s.host + " is not a host of the group").c_str());
        }
        for (const std::string& model : models) {
            const auto key = std::make_pair(g.operation, model);
            const auto it = group_of_model.find(key);
            TEST_ASSERT_TRUE_MESSAGE(it == group_of_model.end() || it->second == g.id,
                                     (model + " is in " + g.id + " and in another " + g.operation + " group").c_str());
            group_of_model[key] = g.id;
        }
    }
}

/* Parts with the same row facts and different datasheets are in groups of
 * their own: each test checks the specs of its own part. */
void test_parts_with_other_datasheets_have_groups_of_their_own(void) {
    const ChipGroup* x2816a = group_of("X2816A", "write");
    const ChipGroup* c16a = group_of("28C16A", "write");
    TEST_ASSERT_NOT_NULL(x2816a);
    TEST_ASSERT_NOT_NULL(c16a);
    TEST_ASSERT_TRUE(x2816a != c16a);
    TEST_ASSERT_NOT_NULL(group_of("M27C256B_2", "check_chip_id"));
    TEST_ASSERT_TRUE(group_of("M27C256B_2", "check_chip_id") != group_of("M27C256B", "check_chip_id"));
}

void test_chip_name_ignores_the_case_and_the_manufacturer(void) {
    TEST_ASSERT_TRUE(chip_matches("27C512", "27c512"));
    TEST_ASSERT_TRUE(chip_matches("27C128@MICROCHIP", "27C128"));
    TEST_ASSERT_TRUE(chip_matches("27C128@MICROCHIP", "27c128@micro"));
    TEST_ASSERT_TRUE(chip_matches("27C512", "27C512@ST"));
    TEST_ASSERT_FALSE(chip_matches("27C128@MICROCHIP", "27C128@ATMEL"));
    TEST_ASSERT_FALSE(chip_matches("27C512", "27C5"));
    TEST_ASSERT_FALSE(chip_matches("W27C512", "27C512"));
}

void test_chip_name_selects_the_groups_of_its_members(void) {
    std::vector<ChipGroup> groups;
    std::string error;
    TEST_ASSERT_TRUE(read_groups(kGroupsText, &groups, &error));
    TEST_ASSERT_TRUE(group_has_chip(groups[0], "w27c512"));
    TEST_ASSERT_FALSE(group_has_chip(groups[1], "w27c512"));
    TEST_ASSERT_TRUE(group_has_chip(groups[1], "2716/a"));
}

void test_shield_rule_low_address_lines_are_the_same(void) {
    TEST_ASSERT_FALSE(routes_differ(straight_bus(16), 32, 0));
    for (uint8_t line = 0; line < 16; line++) TEST_ASSERT_FALSE(line_differs(line));
}

void test_shield_rule_a16_differs(void) {
    TEST_ASSERT_TRUE(line_differs(16));
    TEST_ASSERT_TRUE(routes_differ(straight_bus(17), 32, 0));
}

void test_shield_rule_a17_is_the_same(void) {
    TEST_ASSERT_FALSE(line_differs(20));
    TEST_ASSERT_FALSE(routes_differ(bus_of({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 20}), 32, 0));
}

void test_shield_rule_line_21_differs_and_line_22_is_the_same(void) {
    TEST_ASSERT_TRUE(line_differs(21));
    TEST_ASSERT_FALSE(line_differs(22));
    bus_config_t bus = straight_bus(16);
    bus.rw_line = 21;
    TEST_ASSERT_TRUE(routes_differ(bus, 32, 0));
    bus = straight_bus(16);
    bus.static_high_mask = 1ul << 21;
    TEST_ASSERT_TRUE(routes_differ(bus, 32, 0));
}

void test_shield_rule_switched_vcc_differs(void) {
    TEST_ASSERT_TRUE(routes_differ(straight_bus(11), 24, 0));
    TEST_ASSERT_TRUE(routes_differ(straight_bus(15), 28, 0));
}

void test_shield_rule_vpp_on_socket_pin_25_differs(void) {
    TEST_ASSERT_FALSE(routes_differ(straight_bus(16), 32, 1));
    TEST_ASSERT_TRUE(routes_differ(straight_bus(16), 32, 25));
}

/* select_tests() with the program arguments `args`, for a suite of `kind`.
 * Gives the filter that it sets, and keeps the filter of this suite. */
TestFilter filter_of(const char* args, SuiteKind kind) {
    const TestFilter saved = test_filter();
    char program[] = "test";
    std::string text(args);
    std::vector<char> arg(text.begin(), text.end());
    arg.push_back(0);
    char* argv[] = {program, arg.data()};
    const int r = select_tests(2, argv, kind);
    const TestFilter set = test_filter();
    test_filter() = saved;
    TEST_ASSERT_EQUAL_INT(0, r);
    return set;
}

void test_warning_switch_applies_to_a_firmware_suite(void) {
    TEST_ASSERT_TRUE(filter_of("-W", FIRMWARE_SUITE).warn);
    TEST_ASSERT_TRUE(filter_of("-f write -W", FIRMWARE_SUITE).warn);
    TEST_ASSERT_FALSE(filter_of("-f write", FIRMWARE_SUITE).warn);
}

/* A failed self-test must fail also in the release, which runs every suite
 * with -W. */
void test_warning_switch_does_not_apply_to_a_self_test_suite(void) {
    TEST_ASSERT_FALSE(filter_of("-W", SELF_TEST_SUITE).warn);
    TEST_ASSERT_FALSE(filter_of("-W -f shield", SELF_TEST_SUITE).warn);
    TEST_ASSERT_FALSE(test_filter().warn);
}

/* The exit code that select_tests() gives for the program arguments `args`.
 * Keeps the filter of this suite and the output of the run. */
int usage_code_of(const char* args) {
    const TestFilter saved = test_filter();
    char program[] = "test";
    std::string text(args);
    std::vector<char> arg(text.begin(), text.end());
    arg.push_back(0);
    char* argv[] = {program, arg.data()};
    OutputCapture capture;
    const int r = select_tests(2, argv, FIRMWARE_SUITE);
    capture.release();
    test_filter() = saved;
    return r;
}

/* pio reads an exit code that is a signal number (1-31, 34, 64 on Linux) as
 * a signal. */
void test_bad_argument_exit_code_is_not_a_signal(void) {
    TEST_ASSERT_GREATER_THAN_INT(64, kUsageExitCode);
    TEST_ASSERT_EQUAL_INT(kUsageExitCode, usage_code_of("-q"));
    TEST_ASSERT_EQUAL_INT(kUsageExitCode, usage_code_of("-f"));
    TEST_ASSERT_EQUAL_INT(kUsageExitCode, usage_code_of("-c NOSUCHCHIP"));
}

void run_harness_tests(void) {
    RUN_TEST(test_groups_reader_reads_the_groups);
    RUN_TEST(test_groups_reader_refuses_a_file_that_is_not_a_groups_file);
    RUN_TEST(test_groups_reader_reads_the_flags_of_the_key);
    RUN_TEST(test_groups_file_of_the_suites_has_groups);
    RUN_TEST(test_each_group_of_the_suites_has_at_most_one_model);
    RUN_TEST(test_parts_with_other_datasheets_have_groups_of_their_own);
    RUN_TEST(test_chip_name_ignores_the_case_and_the_manufacturer);
    RUN_TEST(test_chip_name_selects_the_groups_of_its_members);
    RUN_TEST(test_shield_rule_low_address_lines_are_the_same);
    RUN_TEST(test_shield_rule_a16_differs);
    RUN_TEST(test_shield_rule_a17_is_the_same);
    RUN_TEST(test_shield_rule_line_21_differs_and_line_22_is_the_same);
    RUN_TEST(test_shield_rule_switched_vcc_differs);
    RUN_TEST(test_shield_rule_vpp_on_socket_pin_25_differs);
    RUN_TEST(test_warning_switch_applies_to_a_firmware_suite);
    RUN_TEST(test_warning_switch_does_not_apply_to_a_self_test_suite);
    RUN_TEST(test_bad_argument_exit_code_is_not_a_signal);
}
