#include "config.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include <string>

namespace appcfg {
namespace {

constexpr wchar_t kSection[] = L"Crosshair";
constexpr wchar_t kFileName[] = L"settings.ini";
constexpr wchar_t kFolderName[] = L"CrosshairOverlay";

std::wstring ConfigDirectory() {
    wchar_t appData[32768] = {};
    const DWORD length = GetEnvironmentVariableW(
        L"APPDATA", appData, static_cast<DWORD>(std::size(appData)));

    std::wstring base;
    if (length > 0 && length < std::size(appData)) {
        base.assign(appData, length);
    } else {
        base = L".";
    }

    std::wstring directory = base + L"\\" + kFolderName;
    CreateDirectoryW(directory.c_str(), nullptr);
    return directory;
}

int ReadInt(const std::wstring& path, const wchar_t* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(kSection, key, fallback, path.c_str()));
}

std::wstring ReadString(const std::wstring& path, const wchar_t* key) {
    wchar_t buffer[1024] = {};
    GetPrivateProfileStringW(
        kSection, key, L"", buffer, static_cast<DWORD>(std::size(buffer)), path.c_str());
    return std::wstring(buffer);
}

std::string NarrowAscii(const std::wstring& text) {
    std::string result;
    result.reserve(text.size());
    for (wchar_t ch : text) {
        if (ch < 0x80) {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

std::wstring WidenAscii(const char* text) {
    std::wstring result;
    while (text != nullptr && *text != '\0') {
        result.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*text)));
        ++text;
    }
    return result;
}

std::wstring ColorToHex(int color) {
    wchar_t buffer[16] = {};
    std::swprintf(buffer, std::size(buffer), L"%06X",
                  static_cast<unsigned int>(color) & 0x00FFFFFFu);
    return buffer;
}

int ParseColor(const std::wstring& value, int fallback) {
    if (value.empty()) {
        return fallback;
    }
    wchar_t* end = nullptr;
    const unsigned long parsed = std::wcstoul(value.c_str(), &end, 16);
    if (end == value.c_str()) {
        return fallback;
    }
    return static_cast<int>(parsed & 0x00FFFFFFu);
}

} // namespace

std::wstring ConfigFilePath() {
    return ConfigDirectory() + L"\\" + kFileName;
}

Config Defaults() {
    return Config{};
}

void Validate(Config& c) {
    const int shapeValue = static_cast<int>(c.shape);
    if (shapeValue < 0 || shapeValue >= static_cast<int>(ch::Shape::Count)) {
        c.shape = ch::Shape::Cross;
    }
    c.color &= 0x00FFFFFF;
    c.outlineColor &= 0x00FFFFFF;
    c.opacity = std::max(10, std::min(100, c.opacity));
    c.size = std::max(4, std::min(80, c.size));
    c.thickness = std::max(1, std::min(12, c.thickness));
    c.gap = std::max(0, std::min(80, c.gap));
}

Config Load() {
    Config c = Defaults();
    const std::wstring path = ConfigFilePath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return c;
    }

    c.shape = ch::ShapeFromKey(NarrowAscii(ReadString(path, L"Shape")).c_str());
    c.color = ParseColor(ReadString(path, L"Color"),
                         static_cast<int>(c.color) & 0x00FFFFFF);
    c.outline = ReadInt(path, L"Outline", c.outline ? 1 : 0) != 0;
    c.outlineColor = ParseColor(ReadString(path, L"OutlineColor"), c.outlineColor);
    c.opacity = ReadInt(path, L"Opacity", c.opacity);
    c.size = ReadInt(path, L"Size", c.size);
    c.thickness = ReadInt(path, L"Thickness", c.thickness);
    c.gap = ReadInt(path, L"Gap", c.gap);
    c.visible = ReadInt(path, L"Visible", c.visible ? 1 : 0) != 0;
    c.monitorDevice = ReadString(path, L"Monitor");

    Validate(c);
    return c;
}

bool Save(const Config& config) {
    Config c = config;
    Validate(c);

    const std::wstring path = ConfigFilePath();
    const std::wstring shape = WidenAscii(ch::ShapeKey(c.shape));
    const std::wstring color = ColorToHex(c.color);
    const std::wstring outlineColor = ColorToHex(c.outlineColor);
    const std::wstring opacity = std::to_wstring(c.opacity);
    const std::wstring size = std::to_wstring(c.size);
    const std::wstring thickness = std::to_wstring(c.thickness);
    const std::wstring gap = std::to_wstring(c.gap);
    const std::wstring outline = c.outline ? L"1" : L"0";
    const std::wstring visible = c.visible ? L"1" : L"0";

    bool ok = true;
    const auto write = [&](const wchar_t* key, const std::wstring& value) {
        if (WritePrivateProfileStringW(kSection, key, value.c_str(), path.c_str()) == FALSE) {
            ok = false;
        }
    };

    write(L"Version", L"1");
    write(L"Shape", shape);
    write(L"Color", color);
    write(L"Outline", outline);
    write(L"OutlineColor", outlineColor);
    write(L"Opacity", opacity);
    write(L"Size", size);
    write(L"Thickness", thickness);
    write(L"Gap", gap);
    write(L"Visible", visible);
    write(L"Monitor", c.monitorDevice);
    return ok;
}

} // namespace appcfg
