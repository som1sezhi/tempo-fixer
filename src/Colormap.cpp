#include "Colormap.h"
#include <tinycolormap.hpp>
#include <array>
#include <cmath>

static std::array<RGBA8Color, 256> lut;

void BuildColorLUT() {
    for (int i = 0; i < 256; i++) {
        double x = static_cast<double>(i) / 255.0;
        tinycolormap::Color color = tinycolormap::GetViridisColor(x);
        lut[i] = {static_cast<uint8_t>(std::round(color.r() * 255.0)),
                  static_cast<uint8_t>(std::round(color.g() * 255.0)),
                  static_cast<uint8_t>(std::round(color.b() * 255.0)), 255};
    }
}

RGBA8Color GetColorFromLUT(uint8_t i) { return lut[i]; }
