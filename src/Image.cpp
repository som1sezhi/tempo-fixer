#include "Image.h"
#include <cstdint>
#include <SDL3/SDL_opengl.h>

Image::Image(std::uint32_t width, uint32_t height, void* data)
    : width(0),
      height(0)  // These will be set in SetData(), forcing use of glTexImage2D
{
    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    SetData(width, height, data);
}

void Image::SetData(std::uint32_t newWidth, std::uint32_t newHeight,
                    void* data) {
    glBindTexture(GL_TEXTURE_2D, textureId);

    if (width == newWidth && height == newHeight) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, newWidth, newHeight, GL_RGBA,
                        GL_UNSIGNED_BYTE, data);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, newWidth, newHeight, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, data);
    }

    width = newWidth;
    height = newHeight;
}

void Image::Release() {
    glDeleteTextures(1, &textureId);
    textureId = 0;
}