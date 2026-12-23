#pragma once

#include <cstdint>

struct RGBA8Color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

void BuildColorLUT();

RGBA8Color GetColorFromLUT(uint8_t i);