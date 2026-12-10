#pragma once

#include <cstdint>

struct AppCommandLineResult {
    bool handled = false;
    std::int32_t exitCode = 0;
};

AppCommandLineResult RunAppCommandLineTools();
