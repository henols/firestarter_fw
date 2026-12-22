/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The assertions of the model self-tests (test_ds_models/*.cpp).
 */

#pragma once

#include <unity.h>

#include <string>

#include "../_shared/ds_filter.h"
#include "../_shared/ds_socket.h"

namespace ds {

inline std::string all_text(const Chip& c) {
    return c.keys_text() + " | " + c.violations_text(FIRMWARE) + " | " + c.violations_text(HARDWARE);
}

}  // namespace ds

#define ASSERT_CLEAN(c) TEST_ASSERT_TRUE_MESSAGE((c).violations.empty(), ds::all_text(c).c_str())

/* The rule fired, and its text cites the page. */
#define ASSERT_RULE(c, K, page)                                                                       \
    do {                                                                                              \
        TEST_ASSERT_TRUE_MESSAGE((c).has(K), (std::string("rule " K " did not fire; ") +              \
                                              ds::all_text(c)).c_str());                              \
        TEST_ASSERT_TRUE_MESSAGE((c).text_of(K).find(page) != std::string::npos,                      \
                                 ((c).text_of(K) + " does not cite " page).c_str());                  \
    } while (0)

/* The rule fired, and no other rule did. */
#define ASSERT_ONLY_RULE(c, K, page)                                                                  \
    do {                                                                                              \
        ASSERT_RULE(c, K, page);                                                                      \
        for (const ds::Violation& _v : (c).violations) {                                              \
            TEST_ASSERT_EQUAL_STRING_MESSAGE(K, _v.key.c_str(), ds::all_text(c).c_str());             \
        }                                                                                             \
    } while (0)

/* The part holds the programmed bytes (a model with a mem vector). */
template <class C>
inline void assert_mem(const C& c, uint32_t start, const uint8_t* data, size_t n) {
    for (size_t i = 0; i < n; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(data[i], c.mem[start + i], "the part holds the programmed byte");
    }
}
