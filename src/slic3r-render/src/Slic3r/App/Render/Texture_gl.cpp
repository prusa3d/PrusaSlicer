#include "Slic3r/App/Render/Texture.hpp"
#include "Slic3r/App/Render/Context.hpp"
#include "Slic3r/App/Render/GL/commonGL.hpp"
#include "Slic3r/App/Render/GL/GLTypes.hpp"
#include "Slic3r/App/Render/GL/GLTextureInternal.hpp"
#include "Slic3r/App/Render/GL/GLDeviceInternal.hpp"

#include <algorithm>

namespace Slic3r::App::Render {

int Texture::width() const
{
    return m_width;
}

int Texture::height() const
{
    return m_height;
}

Texture::Texture(Device& device, TextureTarget target) :
    WithInternal::WithInternal(InternalType<GL::GLTextureInternal>(), target),
    m_device(device)
{
    DEBUG_ASSERT(target == TextureTarget::Texture2D || target == TextureTarget::Texture2DArray);
    glGenTextures(1, &get_internal_as<GL::GLTextureInternal>().m_id);
    glCheck();
}

Texture::~Texture()
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    glDeleteTextures(1, &get_internal_as<GL::GLTextureInternal>().m_id);
    glCheck();
    device.forget_texture(get_internal_as<GL::GLTextureInternal>().m_id);
}

void Texture::set_data(Domain::PixelFormat format, int level, int w, int h, const void* data, size_t data_size)
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);

    GLenum gl_internal_format = GL::texture_internal_format(format);
    GLenum gl_format = GL::texture_format(format);
    GLenum gl_type = GL::texture_format_type(format);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    DEBUG_ASSERT(gl_target == GL_TEXTURE_2D);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glCheck();
    if (GL::is_compressed(format)) {
        ASSERT(data_size > 0);
        glCompressedTexImage2D(gl_target, level, gl_format, w, h, 0, data_size, data);
    } else {
        glTexImage2D(gl_target, level, gl_internal_format, w, h, 0, gl_format, gl_type, data);
    }
    glCheck();
    glTexParameteri(gl_target, GL_TEXTURE_MAX_LEVEL, level);
    glCheck();

    if (level == 0) {
        m_width = w;
        m_height = h;
    }
}

void Texture::set_sub_data(
    Domain::PixelFormat format,
    int level,
    int offset_x,
    int offset_y,
    int w,
    int h,
    const void* data,
    bool unpack_row_length
)
{
    // TODO : add support for compressed textures

    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    DEBUG_ASSERT(gl_target == GL_TEXTURE_2D);

    GLenum gl_format = GL::texture_format(format);
    GLenum gl_type   = GL::texture_format_type(format);
    if (unpack_row_length) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, m_width);
        glCheck();
    }
    glTexSubImage2D(gl_target, 0, offset_x, offset_y, w, h, gl_format, gl_type, data);
    glCheck();
    if (unpack_row_length) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glCheck();
    }
}

void Texture::set_layered_data(
    const Domain::PixelFormat format,
    const int level,
    const int width,
    const int height,
    const int layer_count,
    const void* data
)
{
    DEBUG_ASSERT(!GL::is_compressed(format));

    GL::GLDeviceInternal& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);

    const GLenum gl_internal_format = GL::texture_internal_format(format);
    const GLenum gl_format          = GL::texture_format(format);
    const GLenum gl_type            = GL::texture_format_type(format);
    const GLenum gl_target          = get_internal_as<GL::GLTextureInternal>().m_target;
    DEBUG_ASSERT(gl_target == GL_TEXTURE_2D_ARRAY);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glCheck();
    glTexImage3D(
        gl_target,
        level,
        GLint(gl_internal_format),
        width,
        height,
        layer_count,
        0,
        gl_format,
        gl_type,
        data
    );
    glCheck();
    glTexParameteri(gl_target, GL_TEXTURE_MAX_LEVEL, level);
    glCheck();

    if (level == 0) {
        m_width  = width;
        m_height = height;
    }
}

void Texture::set_layer_sub_data(
    const Domain::PixelFormat format,
    const int level,
    const int offset_x,
    const int offset_y,
    const int layer,
    const int width,
    const int height,
    const void* data
)
{
    GL::GLDeviceInternal& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);

    const GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    const GLenum gl_format = GL::texture_format(format);
    const GLenum gl_type   = GL::texture_format_type(format);
    DEBUG_ASSERT(gl_target == GL_TEXTURE_2D_ARRAY);

    glTexSubImage3D(
        gl_target,
        level,
        offset_x,
        offset_y,
        layer,
        width,
        height,
        1,
        gl_format,
        gl_type,
        data
    );
    glCheck();
}

void Texture::set_filtering(TextureMinFilter min_filter, TextureMagFilter mag_filter)
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    glTexParameteri(gl_target, GL_TEXTURE_MIN_FILTER, GL::type(min_filter));
    glCheck();
    glTexParameteri(gl_target, GL_TEXTURE_MAG_FILTER, GL::type(mag_filter));
    glCheck();

    // Without the anisotropic filtering, textures seen at low angles look blurry/pixelated.
    const bool mipmapped = min_filter != TextureMinFilter::Nearest && min_filter != TextureMinFilter::Linear;
    if (mipmapped && (GLEW_ARB_texture_filter_anisotropic || GLEW_EXT_texture_filter_anisotropic)) {
        static const float max_anisotropy = [] {
            float v = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &v);
            glCheck();
            return std::min(v, 16.0f);
        }();
        glTexParameterf(gl_target, GL_TEXTURE_MAX_ANISOTROPY_EXT, max_anisotropy);
        glCheck();
    }
}

void Texture::set_object_name(const std::string& object_name)
{
#if SLIC3R_OPENGL_ES
    // glObjectLabel is not available in ES 3.0
    (void)object_name;
#else
    // glObjectLabel is OpenGL 4.3, OpenGL version @ Mac is 4.1
    if (glObjectLabel == nullptr)
        return;

    std::string object_name_gl = object_name;

    int max_label_length = 0;
    glGetIntegerv(GL_MAX_LABEL_LENGTH, reinterpret_cast<GLint*>(&max_label_length));
    glCheck();
    if (int(object_name.size()) > max_label_length) {
        object_name_gl.resize(max_label_length);
    }
    m_device.get_internal_as<GL::GLDeviceInternal>().bind_texture(0, *this);
    glObjectLabel(
        GL_TEXTURE,
        get_internal_as<GL::GLTextureInternal>().m_id,
        object_name_gl.size(),
        object_name_gl.data()
    );
    glCheck();
#endif
}

void Texture::set_wrap_s(TextureWrap wrap)
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    glTexParameteri(gl_target, GL_TEXTURE_WRAP_S, GL::type(wrap));
    glCheck();
}

void Texture::set_wrap_t(TextureWrap wrap)
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    glTexParameteri(gl_target, GL_TEXTURE_WRAP_T, GL::type(wrap));
    glCheck();
}

void Texture::set_wrap_r(TextureWrap wrap)
{
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    glTexParameteri(gl_target, GL_TEXTURE_WRAP_R, GL::type(wrap));
    glCheck();
}

void Texture::set_border_color(const std::array<float, 4>& color)
{
#if SLIC3R_OPENGL_ES
    // GL_TEXTURE_BORDER_COLOR is not available in ES 3.0
    (void)color;
#else
    auto& device = m_device.get_internal_as<GL::GLDeviceInternal>();
    device.bind_texture(0, *this);
    GLenum gl_target = get_internal_as<GL::GLTextureInternal>().m_target;
    glTexParameterfv(gl_target, GL_TEXTURE_BORDER_COLOR, color.data());
    glCheck();
#endif
}

} // namespace Slic3r::App::Render
