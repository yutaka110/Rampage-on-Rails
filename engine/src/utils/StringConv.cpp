#include <cstdint>
#include "utils/StringConv.h"
#include <Windows.h>

namespace ge3 {

std::wstring Utf8ToUtf16(const std::string& utf8) {
    if (utf8.empty()) return L"";
    const std::int32_t length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring utf16(length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, utf16.data(), length);
    utf16.resize(length ? length - 1 : 0);
    return utf16;
}

std::string Utf16ToUtf8(const std::wstring& utf16) {
    if (utf16.empty()) return "";
    const std::int32_t length = WideCharToMultiByte(CP_UTF8, 0, utf16.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string utf8(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16.c_str(), -1, utf8.data(), length, nullptr, nullptr);
    utf8.resize(length ? length - 1 : 0);
    return utf8;
}

} // namespace ge3
