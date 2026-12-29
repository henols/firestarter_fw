/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The chip groups of the datasheet suites (test_ds_*): _shared/ds_groups.json.
 * The meta repository generates the file from the chip database of the CLI
 * (tools/dsgroups). Do not edit it.
 *
 * A group is the chip names that give the same facts to one operation of a
 * protocol and have the same datasheet model (the key). All members have the
 * same specs for the tests of the operation, so each result applies to every
 * member. A chip is in one group for each operation of its protocol. A
 * member with a model names its HOST_<id> row (host_pin_maps.h) in "hosts",
 * and a group has at most one model. A group without a model has no test.
 * Each test of a suite runs in the group of its host row and its operation
 * (ds_part_table.h).
 *
 * The environment variable DS_GROUPS_JSON gives another file. A file that is
 * missing or that is not valid stops the suite.
 */

#pragma once

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ds {

/* ---- A JSON reader: objects, arrays, strings, integers, true, false, null */

struct JsonValue {
    enum Type { NUL, BOOL, NUMBER, STRING, ARRAY, OBJECT } type = NUL;
    long long number = 0;
    bool boolean = false;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> fields;

    const JsonValue* field(const char* name) const {
        for (const auto& f : fields) {
            if (f.first == name) return &f.second;
        }
        return nullptr;
    }
};

class JsonReader {
   public:
    explicit JsonReader(const std::string& text) : s_(text) {}

    /* False when the text is not one JSON value. error() gives the reason. */
    bool parse(JsonValue* out) {
        if (!value(out, 0)) return false;
        space();
        return pos_ == s_.size() || fail("text after the value");
    }
    const std::string& error() const { return error_; }

   private:
    const std::string& s_;
    size_t pos_ = 0;
    std::string error_;

    bool fail(const char* what) {
        if (error_.empty()) error_ = std::string(what) + " at offset " + std::to_string(pos_);
        return false;
    }
    void space() {
        while (pos_ < s_.size() && isspace((unsigned char)s_[pos_])) pos_++;
    }
    bool take(char c) {
        space();
        if (pos_ < s_.size() && s_[pos_] == c) {
            pos_++;
            return true;
        }
        return false;
    }
    bool word(const char* w) {
        const size_t n = strlen(w);
        if (s_.compare(pos_, n, w) != 0) return false;
        pos_ += n;
        return true;
    }
    bool string(std::string* out) {
        if (!take('"')) return fail("no string");
        out->clear();
        while (pos_ < s_.size() && s_[pos_] != '"') {
            char c = s_[pos_++];
            if (c == '\\') {
                if (pos_ >= s_.size()) break;
                c = s_[pos_++];
                switch (c) {
                    case '"': case '\\': case '/': break;
                    case 'n': c = '\n'; break;
                    case 't': c = '\t'; break;
                    default: return fail("an escape that the reader does not read");
                }
            }
            out->push_back(c);
        }
        return take('"') || fail("no end of the string");
    }
    bool value(JsonValue* v, int depth) {
        if (depth > 32) return fail("too deep");
        space();
        if (pos_ >= s_.size()) return fail("no value");
        const char c = s_[pos_];
        if (c == '{') {
            pos_++;
            v->type = JsonValue::OBJECT;
            if (take('}')) return true;
            do {
                std::pair<std::string, JsonValue> f;
                if (!string(&f.first) || !take(':') || !value(&f.second, depth + 1)) return fail("no member");
                v->fields.push_back(std::move(f));
            } while (take(','));
            return take('}') || fail("no end of the object");
        }
        if (c == '[') {
            pos_++;
            v->type = JsonValue::ARRAY;
            if (take(']')) return true;
            do {
                v->items.emplace_back();
                if (!value(&v->items.back(), depth + 1)) return false;
            } while (take(','));
            return take(']') || fail("no end of the array");
        }
        if (c == '"') {
            v->type = JsonValue::STRING;
            return string(&v->text);
        }
        if (c == '-' || isdigit((unsigned char)c)) {
            const size_t start = pos_++;
            while (pos_ < s_.size() && isdigit((unsigned char)s_[pos_])) pos_++;
            if (pos_ < s_.size() && (s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E')) {
                return fail("a number that is not an integer");
            }
            v->type = JsonValue::NUMBER;
            v->number = strtoll(s_.c_str() + start, nullptr, 10);
            return true;
        }
        if (word("true") || word("false")) {
            v->type = JsonValue::BOOL;
            v->boolean = s_[pos_ - 1] == 'e' && s_[pos_ - 2] == 'u';
            return true;
        }
        if (word("null")) return true;
        return fail("no value");
    }
};

/* ---- The chip groups ----------------------------------------------------- */

struct GroupMember {
    std::string chip; /* the name that the CLI takes, with @MANUFACTURER when the name selects more than one row */
    std::vector<std::string> hosts; /* the ids of its HOST_<id> rows (empty: no host pin map) */
};

/* A model with the datasheet rules of the group model for the operation
 * ([[same_spec]] of tools/pinmap/ds_rows.toml in the meta repository). */
struct SameSpec {
    std::string host; /* the id of its HOST_<id> row */
    std::string cite; /* the datasheets and pages that give the same rules */
};

struct ChipGroup {
    std::string id; /* <operation>:<first member> */
    int protocol = 0;
    std::string operation;
    std::string model; /* the id of the HOST_<id> row of the group model ("": none) */
    unsigned flags = 0; /* key.flags: the control flags that the host sends for the members (0: not in the key) */
    long vpp_mv = -1;  /* the database VPP of the key ("vpp_mv"; -1: the key has none) */
    long pulse_us = -1; /* the database pulse width of the key ("pulse-delay"; -1: the key has none) */
    std::vector<GroupMember> members;
    std::vector<SameSpec> same_spec;
};

/* The same_spec entry of the host row `host` in the group, or nullptr. */
inline const SameSpec* same_spec_of(const ChipGroup& g, const std::string& host) {
    for (const SameSpec& s : g.same_spec) {
        if (s.host == host) return &s;
    }
    return nullptr;
}

/* The groups of a JSON document (format 2). False, with the reason in
 * `error`, when the document is not a groups file. */
inline bool read_groups(const std::string& text, std::vector<ChipGroup>* out, std::string* error) {
    JsonValue doc;
    JsonReader reader(text);
    if (!reader.parse(&doc)) {
        *error = reader.error();
        return false;
    }
    const JsonValue* format = doc.field("format");
    const JsonValue* groups = doc.field("groups");
    if (!format || format->type != JsonValue::NUMBER || format->number != 2) {
        *error = "the format is not 2";
        return false;
    }
    if (!groups || groups->type != JsonValue::ARRAY) {
        *error = "no groups";
        return false;
    }
    out->clear();
    for (const JsonValue& g : groups->items) {
        const JsonValue* id = g.field("id");
        const JsonValue* protocol = g.field("protocol");
        const JsonValue* operation = g.field("operation");
        const JsonValue* members = g.field("members");
        if (!id || id->type != JsonValue::STRING || !protocol || protocol->type != JsonValue::NUMBER || !operation ||
            operation->type != JsonValue::STRING || !members || members->type != JsonValue::ARRAY) {
            *error = "a group without id, protocol, operation or members";
            return false;
        }
        ChipGroup c;
        c.id = id->text;
        c.protocol = (int)protocol->number;
        c.operation = operation->text;
        const JsonValue* key = g.field("key");
        const JsonValue* model = key ? key->field("model") : nullptr;
        if (model && model->type != JsonValue::STRING) {
            *error = "the model of " + c.id + " is not a string";
            return false;
        }
        if (model) c.model = model->text;
        const JsonValue* flags = key ? key->field("flags") : nullptr;
        if (flags && (flags->type != JsonValue::NUMBER || flags->number < 0 || flags->number > 0xFFFF)) {
            *error = "the flags of " + c.id + " are not a 16-bit number";
            return false;
        }
        if (flags) c.flags = (unsigned)flags->number;
        const JsonValue* vpp = key ? key->field("vpp_mv") : nullptr;
        if (vpp && vpp->type != JsonValue::NUMBER) {
            *error = "the vpp_mv of " + c.id + " is not a number";
            return false;
        }
        if (vpp) c.vpp_mv = (long)vpp->number;
        const JsonValue* pulse = key ? key->field("pulse-delay") : nullptr;
        if (pulse && (pulse->type != JsonValue::NUMBER || pulse->number < 0)) {
            *error = "the pulse-delay of " + c.id + " is not a number";
            return false;
        }
        if (pulse) c.pulse_us = (long)pulse->number;
        for (const JsonValue& m : members->items) {
            const JsonValue* chip = m.field("chip");
            const JsonValue* hosts = m.field("hosts");
            if (!chip || chip->type != JsonValue::STRING || (hosts && hosts->type != JsonValue::ARRAY)) {
                *error = "a member of " + c.id + " without a chip name";
                return false;
            }
            GroupMember member{chip->text, {}};
            if (hosts) {
                for (const JsonValue& h : hosts->items) {
                    if (h.type != JsonValue::STRING) {
                        *error = "a host of " + c.id + " that is not a string";
                        return false;
                    }
                    member.hosts.push_back(h.text);
                }
            }
            c.members.push_back(std::move(member));
        }
        const JsonValue* same = g.field("same_spec");
        if (same && same->type != JsonValue::ARRAY) {
            *error = "the same_spec of " + c.id + " is not a list";
            return false;
        }
        if (same) {
            for (const JsonValue& e : same->items) {
                const JsonValue* host = e.field("host");
                const JsonValue* cite = e.field("cite");
                if (!host || host->type != JsonValue::STRING || !cite || cite->type != JsonValue::STRING) {
                    *error = "a same_spec entry of " + c.id + " without a host or a cite";
                    return false;
                }
                c.same_spec.push_back(SameSpec{host->text, cite->text});
            }
        }
        out->push_back(std::move(c));
    }
    return true;
}

/* The path of the groups file: DS_GROUPS_JSON, else ds_groups.json next to
 * this header. */
inline std::string groups_path() {
    if (const char* env = getenv("DS_GROUPS_JSON")) {
        if (*env) return env;
    }
    std::string here = __FILE__;
    const size_t slash = here.find_last_of('/');
    return (slash == std::string::npos ? std::string() : here.substr(0, slash + 1)) + "ds_groups.json";
}

/* The groups of the suite run. The first call reads the file. */
inline const std::vector<ChipGroup>& chip_groups() {
    static std::vector<ChipGroup> groups;
    static bool loaded = false;
    if (!loaded) {
        const std::string path = groups_path();
        std::ifstream in(path);
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        if (!in.is_open()) {
            error = "cannot open the file";
        }
        if (!error.empty() || !read_groups(text.str(), &groups, &error)) {
            fprintf(stdout, "ERROR: the chip groups %s: %s\n", path.c_str(), error.c_str());
            fflush(stdout);
            exit(1);
        }
        loaded = true;
    }
    return groups;
}

/* The group of the operation that has a member on the host row `host`, or
 * nullptr. */
inline const ChipGroup* group_of(const std::string& host, const char* operation) {
    static std::map<std::pair<std::string, std::string>, const ChipGroup*> index;
    if (index.empty()) {
        for (const ChipGroup& g : chip_groups()) {
            for (const GroupMember& m : g.members) {
                for (const std::string& h : m.hosts) index.emplace(std::make_pair(h, g.operation), &g);
            }
        }
    }
    const auto it = index.find(std::make_pair(host, std::string(operation)));
    return it == index.end() ? nullptr : it->second;
}

/* ---- The chip name of -c ------------------------------------------------- */

inline bool same_text(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        if (toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;
    }
    return true;
}

/* True when the operator's name `name` selects the member `chip`. The case
 * does not matter. A name without @MANUFACTURER selects each member with
 * that part number. A name with @MANUFACTURER selects a member with no
 * manufacturer, or one whose manufacturer starts with it. */
inline bool chip_matches(const std::string& chip, const std::string& name) {
    const size_t at_chip = chip.find('@');
    const size_t at_name = name.find('@');
    if (!same_text(chip.substr(0, at_chip), name.substr(0, at_name))) return false;
    if (at_name == std::string::npos || at_chip == std::string::npos) return true;
    const std::string want = name.substr(at_name + 1);
    const std::string have = chip.substr(at_chip + 1);
    return want.size() <= have.size() && same_text(have.substr(0, want.size()), want);
}

inline bool group_has_chip(const ChipGroup& g, const std::string& name) {
    for (const GroupMember& m : g.members) {
        if (chip_matches(m.chip, name)) return true;
    }
    return false;
}

/* True when a member that `name` selects has the host row `host`. */
inline bool chip_on_host(const std::string& name, const std::string& host) {
    for (const ChipGroup& g : chip_groups()) {
        for (const GroupMember& m : g.members) {
            if (!chip_matches(m.chip, name)) continue;
            for (const std::string& h : m.hosts) {
                if (h == host) return true;
            }
        }
    }
    return false;
}

/* True when a group has a member that `name` selects. */
inline bool chip_known(const std::string& name) {
    for (const ChipGroup& g : chip_groups()) {
        if (group_has_chip(g, name)) return true;
    }
    return false;
}

}  // namespace ds
