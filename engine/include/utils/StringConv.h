#pragma once
#include <string>

namespace ge3 {

std::wstring Utf8ToUtf16(const std::string& utf8);
std::string Utf16ToUtf8(const std::wstring& utf16);

} // namespace ge3
