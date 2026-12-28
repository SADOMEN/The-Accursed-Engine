#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <string>

inline int failures = 0;

#define CHECK(condition)                                                                  \
    do {                                                                                  \
        if (!(condition)) {                                                               \
            ++failures;                                                                   \
            std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " << #condition << "\n"; \
        }                                                                                 \
    } while (false)

// Checks that the action fails and that its message mentions the given words.
#define CHECK_FAILS(action, words) CHECK(failsWith([&] { action; }, words))

inline bool failsWith(const std::function<void()>& action, const std::string& words) {
    try {
        action();
    } catch (const std::exception& error) {
        if (std::string(error.what()).find(words) != std::string::npos) return true;
        std::cerr << "unexpected message: " << error.what() << "\n";
        return false;
    }
    std::cerr << "nothing failed\n";
    return false;
}

inline void test(const char* name, const std::function<void()>& body) {
    const int before = failures;
    try {
        body();
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "unexpected error: " << error.what() << "\n";
    }
    std::cout << (failures == before ? "pass  " : "FAIL  ") << name << "\n";
}
