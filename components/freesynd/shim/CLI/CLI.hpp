// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The part of CLI11 that FreeSynd uses for its command line (engine/src/
// base_app.cpp, game/app.cpp): "-m 18", "--mission 18" and "--mission=18",
// for flags, texts and whole numbers in a range.

#pragma once

#include <cstdlib>
#include <functional>
#include <list>
#include <stdexcept>
#include <string>

namespace CLI {

class ParseError : public std::runtime_error {
public:
    ParseError(const std::string &name, const std::string &what) : std::runtime_error(what), name_(name) {}
    std::string get_name() const { return name_; }

private:
    std::string name_;
};

struct Range {
    Range(int low, int high) : low(low), high(high) {}
    int low, high;
};

class Option {
public:
    Option *option_text(const std::string &) { return this; }
    Option *check(const Range &range) {
        low_ = range.low;
        high_ = range.high;
        return this;
    }

private:
    friend class App;
    std::string names_;  // "-m,--mission"
    bool flag_ = false;
    int low_ = 0, high_ = 0;  // equal: any
    std::function<void(const std::string &)> set_;
};

class App {
public:
    Option *add_flag(const std::string &names, bool &value, const std::string &) {
        Option &o = add(names);
        o.flag_ = true;
        o.set_ = [&value](const std::string &) { value = true; };
        return &o;
    }
    Option *add_option(const std::string &names, std::string &value, const std::string &) {
        Option &o = add(names);
        o.set_ = [&value](const std::string &text) { value = text; };
        return &o;
    }
    Option *add_option(const std::string &names, int &value, const std::string &) {
        Option &o = add(names);
        o.set_ = [&value, &o](const std::string &text) {
            char *end = nullptr;
            const long number = std::strtol(text.c_str(), &end, 10);
            if (end == text.c_str() || *end != '\0' || (o.low_ != o.high_ && (number < o.low_ || number > o.high_))) {
                throw ParseError("ValidationError", o.names_ + ": " + text + " is not a number in range");
            }
            value = static_cast<int>(number);
        };
        return &o;
    }

    void parse(int argc, char *argv[]) {
        for (int i = 1; i < argc; i++) {
            std::string name = argv[i], value;
            bool hasValue = false;
            if (const size_t equals = name.find('='); name.rfind("--", 0) == 0 && equals != std::string::npos) {
                value = name.substr(equals + 1);
                name = name.substr(0, equals);
                hasValue = true;
            }
            Option *option = find(name);
            if (option == nullptr) {
                throw ParseError("ExtrasError", "unknown argument " + name);
            }
            if (!option->flag_ && !hasValue) {
                if (++i >= argc) {
                    throw ParseError("ArgumentMismatch", name + " needs a value");
                }
                value = argv[i];
            }
            option->set_(value);
        }
    }

    int exit(const ParseError &e) const {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }

private:
    Option &add(const std::string &names) {
        options_.emplace_back();
        options_.back().names_ = names;
        return options_.back();
    }
    Option *find(const std::string &name) {
        for (Option &o : options_) {
            const std::string names = "," + o.names_ + ",";
            if (names.find("," + name + ",") != std::string::npos) {
                return &o;
            }
        }
        return nullptr;
    }
    std::list<Option> options_;
};

}  // namespace CLI
