#pragma once

#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace nppthemes::testing {

struct Test {
    const char* name;
    std::function<void()> run;
};
inline std::vector<Test>& tests() {
    static std::vector<Test> all;
    return all;
}
inline int failures = 0;
/// How often Windows would have beeped. A test that expects it takes the number back.
inline int sounds = 0;

struct Registration {
    Registration(const char* name, std::function<void()> run) {
        tests().push_back({name, std::move(run)});
    }
};

/// An empty folder that disappears with the test.
class TemporaryFolder {
  public:
    TemporaryFolder() {
        static int number = 0;
        path_ = std::filesystem::temp_directory_path() /
                ("nppthemes-tests-" + std::to_string(::GetCurrentProcessId()) + "-" + std::to_string(++number));
        std::filesystem::create_directories(path_);
    }
    ~TemporaryFolder() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

  private:
    std::filesystem::path path_;
};

} // namespace nppthemes::testing

#define TEST(name)                                                                                                     \
    static void test_##name();                                                                                         \
    static const ::nppthemes::testing::Registration registration_##name(#name, test_##name);                           \
    static void test_##name()

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cout << __FILE__ << ":" << __LINE__ << ": " << #condition << '\n';                                    \
            ++::nppthemes::testing::failures;                                                                          \
        }                                                                                                              \
    } while (false)

#define CHECK_THROWS(expression)                                                                                       \
    do {                                                                                                               \
        bool thrown = false;                                                                                           \
        try {                                                                                                          \
            (void)(expression);                                                                                        \
        } catch (const std::exception&) {                                                                              \
            thrown = true;                                                                                             \
        }                                                                                                              \
        CHECK(thrown);                                                                                                 \
    } while (false)
