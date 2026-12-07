#ifndef RENDERING_SHADER_HPP
#define RENDERING_SHADER_HPP

#include <fstream>
#include <Graphics/GLCompat.hpp>

namespace eighty
{
    class Shader
    {
    private:
        std::string sourceCode_;
        GLenum type_;
        GLuint shaderId_ = 0;

    public:
        Shader(const std::string& sourceCode, GLenum type);
        ~Shader();
        // SHADER API
        [[nodiscard]] GLuint GetShaderId() const;
    private:
        void Compile();
    };
}

#endif