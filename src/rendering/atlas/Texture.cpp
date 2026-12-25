//
// Created by noktemor on 29.03.2026.
//

#include "rendering/atlas/Texture.h"
#include "utils/logging/Logger.h"
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <memory>

Texture::Texture()
    : m_texture_id(0)
    , m_width(0)
    , m_height(0)
    , m_channels(0)
    , m_is_loaded(false)
{}

Texture::~Texture() {
    if (m_texture_id != 0) {
        glDeleteTextures(1, &m_texture_id);
    }
}

bool Texture::load_from_file(const std::string& path, bool flip_vertically, bool nearest,
                             bool upload_to_opengl) {
    // Vulkan asset initialization needs the atlas dimensions/UVs without ever
    // creating an OpenGL context or issuing a GL call.
    if (!upload_to_opengl) {
        int imageChannels = 0;
        if (!stbi_info(path.c_str(), &m_width, &m_height, &imageChannels)) {
            LOG_ERROR("Failed to read atlas metadata: " + path);
            return false;
        }
        m_channels = imageChannels;
        m_is_loaded = true;
        return true;
    }
    stbi_set_flip_vertically_on_load_thread(flip_vertically);

    int width=0,height=0,channels=0;
    unsigned char* data = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!data) {
        LOG_ERROR("Failed to load texture: " + path + " - " + stbi_failure_reason());
        return false;
    }

    // У атласа уже могут читать UV фоновые рабочие чанков. При ленивой
    // загрузке GL не переписываем опубликованные размеры и флаг готовности.
    const bool has_metadata = m_is_loaded && m_texture_id==0;
    if (has_metadata && (width!=m_width || height!=m_height)) {
        stbi_image_free(data);
        LOG_ERROR("Atlas dimensions changed after metadata load: " + path);
        return false;
    }
    if (!has_metadata) { m_width=width; m_height=height; m_channels=channels; }
    if(!m_world_palette.empty())
        World_Material_Palette::apply({data,size_t(width)*height*4},width,height,flip_vertically,m_world_palette);

    glGenTextures(1, &m_texture_id);
    glBindTexture(GL_TEXTURE_2D, m_texture_id);

    // Настройки фильтрации
    const GLint file_filter = nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, file_filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, file_filter);

    // Настройки обёртки (повторение)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    // Загрузка данных (RGBA)
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);

    glBindTexture(GL_TEXTURE_2D, 0);
    if(!flip_vertically) m_model_rgba.assign(data,data+size_t(m_width)*m_height*4);
    stbi_image_free(data);

    if (!has_metadata) m_is_loaded = true;
    LOG_INFO("Texture loaded: " + path + " (" + std::to_string(m_width) + "x" + std::to_string(m_height) + ")");
    return true;
}

bool Texture::load_from_memory(const unsigned char* data, int data_size, const std::string& debug_name,
                               bool flip_vertically, bool nearest) {
    stbi_set_flip_vertically_on_load_thread(flip_vertically);

    unsigned char* pixels = stbi_load_from_memory(data, data_size, &m_width, &m_height, &m_channels, 4);
    if (!pixels) {
        LOG_ERROR("Failed to load embedded texture: " + debug_name + " - " + stbi_failure_reason());
        return false;
    }

    glGenTextures(1, &m_texture_id);
    glBindTexture(GL_TEXTURE_2D, m_texture_id);

    if (nearest) {
        // Пиксель-арт: без размытия и без мипмапов (мипы «съедали» бы мелкие детали на расстоянии).
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (!nearest) glGenerateMipmap(GL_TEXTURE_2D);

    glBindTexture(GL_TEXTURE_2D, 0);
    if(!flip_vertically) m_model_rgba.assign(pixels,pixels+size_t(m_width)*m_height*4);
    stbi_image_free(pixels);

    m_is_loaded = true;
    LOG_INFO("Embedded texture loaded: " + debug_name + " (" + std::to_string(m_width) + "x" + std::to_string(m_height) + ")");
    return true;
}

void Texture::bind(unsigned int texture_unit) const {
    if (!m_is_loaded) return;
    glActiveTexture(GL_TEXTURE0 + texture_unit);
    glBindTexture(GL_TEXTURE_2D, m_texture_id);
}

void Texture::unbind() const {
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Texture::set_wrap_mode(int wrap_s, int wrap_t) {
    if (!m_is_loaded) return;
    glBindTexture(GL_TEXTURE_2D, m_texture_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_s);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_t);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Texture::set_filter_mode(int min_filter, int mag_filter) {
    if (!m_is_loaded) return;
    glBindTexture(GL_TEXTURE_2D, m_texture_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// These paths never touch GL, and preserve glTF's top-down UV convention.
bool Texture::load_model_from_file(const std::string& path, bool nearest) {
    if (m_is_loaded || m_texture_id) return false;
    stbi_set_flip_vertically_on_load_thread(0);
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load(path.c_str(), &m_width, &m_height, &m_channels, 4), stbi_image_free);
    if (!pixels) return false;
    m_model_rgba.assign(pixels.get(), pixels.get() + size_t(m_width)*m_height*4);
    m_model_nearest = nearest;
    m_model_mipmaps = false;
    m_is_loaded = true;
    return true;
}
bool Texture::load_model_from_memory(const unsigned char* data, int size, bool nearest) {
    if (m_is_loaded || m_texture_id || !data || size <= 0) return false;
    stbi_set_flip_vertically_on_load_thread(0);
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(data, size, &m_width, &m_height, &m_channels, 4), stbi_image_free);
    if (!pixels) return false;
    m_model_rgba.assign(pixels.get(), pixels.get() + size_t(m_width)*m_height*4);
    m_model_nearest = nearest;
    m_model_mipmaps = !nearest;
    m_is_loaded = true;
    return true;
}
bool Texture::upload_model_to_opengl() {
    if (m_texture_id) return true;
    if (!m_is_loaded || m_model_rgba.empty()) return false;
    glGenTextures(1, &m_texture_id);
    if (!m_texture_id) return false;
    glBindTexture(GL_TEXTURE_2D, m_texture_id);
    const GLint filter = m_model_nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, m_model_rgba.data());
    if (m_model_mipmaps) glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return true;
}
