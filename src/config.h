#pragma once

#include <string>

#include "renderer.h"

namespace appcfg {

struct Config {
    ch::Shape shape = ch::Shape::Cross;
    int color = 0x39FF14;
    bool outline = true;
    int outlineColor = 0x000000;
    int opacity = 90;
    int size = 10;
    int thickness = 2;
    int gap = 20;
    bool visible = true;
    std::wstring monitorDevice;
};

Config Defaults();
void Validate(Config& config);
Config Load();
bool Save(const Config& config);
std::wstring ConfigFilePath();

} // namespace appcfg
