#pragma once

#include <cstdint>
#include <Windows.h>

class AppMain {
public:
    bool Initialize(HINSTANCE hInstance);
    std::int32_t Run();
    void Finalize();

private:
    HINSTANCE hInstance_ = nullptr;
};
