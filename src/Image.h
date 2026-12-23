#pragma once

#include <cstdint>
#include <SDL3/SDL_opengl.h>

class Image {
   public:
    Image(std::uint32_t width, std::uint32_t height, void* data = nullptr);
    ~Image() { Release(); }

    // Allocate memory and set the image's data.
    void SetData(std::uint32_t newWidth, std::uint32_t newHeight, void* data);

    GLuint GetID() const { return textureId; }
    GLuint GetWidth() const { return width; }
    GLuint GetHeight() const { return height; }

    // Forbid copying of OpenGL wrapper objects
    // https://www.khronos.org/opengl/wiki/Common_Mistakes#RAII_and_hidden_destructor_calls

    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    Image(Image&& other) noexcept
        : textureId(other.textureId), width(other.width), height(other.height) {
        other.textureId = 0;  // Use the "null" texture for the old object.
    }

    Image& operator=(Image&& other) noexcept {
        if (this != &other)  // ALWAYS check for self-assignment
        {
            Release();  // set id to 0
            textureId = other.textureId;
            width = other.width;
            height = other.height;
            other.textureId = 0;
            other.width = 0;
            other.height = 0;
        }
        return *this;
    }

   private:
    void Release();
    GLuint textureId = 0;
    std::uint32_t width, height;
};