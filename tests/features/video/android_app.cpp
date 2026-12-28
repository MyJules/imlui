// The tests of the platform's decoder as an Android app, which has the Java VM that Android reads a URL with; a program
// run in a shell has none (docs/development.md, "Running tests on an Android emulator"). It starts in the folder the
// clips were pushed to, takes GoogleTest's arguments from the system property debug.imlui.tests, writes what the tests
// print to tests.txt in the app's external folder, and ends.
#include <SDL3/SDL_system.h>
#include <gtest/gtest.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/system_properties.h>
#include <unistd.h>

import std;

int main(int /*argc*/, char** /*argv*/) {
    const std::filesystem::path folder = SDL_GetAndroidExternalStoragePath();
    if (!freopen((folder / "tests.txt").c_str(), "w", stdout)) return 1;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setenv("TMPDIR", folder.c_str(), 1);
    if (chdir("/data/local/tmp/imlui") != 0) std::println("no /data/local/tmp/imlui: push the clips there");
    std::array<char, PROP_VALUE_MAX> given{};
    __system_property_get("debug.imlui.tests", given.data());
    std::vector<std::string> words{"tests"};
    std::istringstream line{given.data()};
    for (std::string word; line >> word;)
        words.push_back(word);
    std::vector<char*> arguments;
    for (std::string& word : words)
        arguments.push_back(word.data());
    arguments.push_back(nullptr);
    int count = static_cast<int>(words.size());
    ::testing::InitGoogleTest(&count, arguments.data());
    const int result = RUN_ALL_TESTS();
    std::println("exit {}", result);
    (void)fflush(stdout);
    _exit(result); // the next start is a new process
}
