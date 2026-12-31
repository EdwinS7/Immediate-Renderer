#include "WebGL.h"

#ifdef IMMEDIATE_WEBGL

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <vector>

#include <emscripten/html5.h>
#include <EGL/egl.h>
#include <GLES3/gl31.h>

#include "../Renderer.h"

namespace Immediate::WebGL
{
    bool PreserveDrawingBuffer = false;

    namespace
    {
        // GLSL ES 3.00 (WebGL 2). Identical math to the OpenGL backend's 330
        // core shaders: the transform maps top-left pixel space into clip
        // space with +Y up, matching OpenGL ES conventions.
        constexpr const char* VertexShader = R"(#version 300 es
            layout(location = 0) in vec2 aPosition;
            layout(location = 1) in vec2 aTexCoord;
            layout(location = 2) in vec4 aColor;
            uniform vec4 uTransform; // xy = scale, zw = translate
            out vec2 vTexCoord;
            out vec4 vColor;
            void main()
            {
                vTexCoord = aTexCoord;
                vColor = aColor;
                gl_Position = vec4(aPosition * uTransform.xy + uTransform.zw, 0.0, 1.0);
            }
        )";

        constexpr const char* FragmentShader = R"(#version 300 es
            precision mediump float;
            in vec2 vTexCoord;
            in vec4 vColor;
            uniform sampler2D uTexture;
            out vec4 FragColor;
            void main()
            {
                FragColor = vColor * texture(uTexture, vTexCoord);
            }
        )";
    } // namespace

    struct Renderer::Implementation
    {
        EMSCRIPTEN_WEBGL_CONTEXT_HANDLE Context = EMSCRIPTEN_WEBGL_CONTEXT_HANDLE(0);

        GLuint Program = 0;
        GLint TransformLocation = -1;
        GLint TextureLocation = -1;

        GLuint VertexBuffer = 0;
        GLuint IndexBuffer = 0;
        std::size_t VertexCapacity = 0;
        std::size_t IndexCapacity = 0;
        std::size_t CurrentVertexBytes = 0;
        std::size_t CurrentIndexBytes = 0;
        bool PointersDirty = true;

        std::unordered_map<std::uint32_t, GLuint> Textures;
        std::vector<std::uint32_t> FreeTextureIds;
        std::uint32_t NextTextureId = 1;
    };

    Renderer::Renderer() : State(std::make_unique<Implementation>()) {}

    Renderer::~Renderer()
    {
        Implementation& S = *State;
        if (S.Context)
            emscripten_webgl_destroy_context(S.Context);
    }

    std::unique_ptr<Renderer> Renderer::Create(const RendererDescription& Description)
    {
        // WebGL draws into the page's <canvas id="canvas"> element, so there is
        // no platform window handle to require; Description.Window is unused
        // and may be null.
        auto Instance = std::unique_ptr<Renderer>(new Renderer());
        if (!Instance->Initialize(Description))
            return nullptr;
        return Instance;
    }

    bool Renderer::CreateDevice(const RendererDescription& Description)
    {
        Implementation& S = *State;
        (void)Description;

        // Create a WebGL 2 context on the default canvas.
        EmscriptenWebGLContextAttributes Attrs;
        emscripten_webgl_init_context_attributes(&Attrs);
        Attrs.majorVersion = 2;
        Attrs.minorVersion = 0;
        Attrs.depth = EM_TRUE;
        Attrs.stencil = EM_FALSE;
        Attrs.antialias = EM_FALSE; // advisory; MSAA via the context is not required
        Attrs.alpha = EM_FALSE;
        Attrs.premultipliedAlpha = EM_FALSE;
        Attrs.preserveDrawingBuffer = PreserveDrawingBuffer ? EM_TRUE : EM_FALSE;

        S.Context = emscripten_webgl_create_context("#canvas", &Attrs);
        if (!S.Context)
            return false;
        if (emscripten_webgl_make_context_current(S.Context) != EMSCRIPTEN_RESULT_SUCCESS)
            return false;

        // Default framebuffer size from the canvas.
        int Width = 0;
        int Height = 0;
        emscripten_get_canvas_element_size("#canvas", &Width, &Height);
        if (Width <= 0 || Height <= 0)
        {
            Width = 1280;
            Height = 900;
        }
        SetSurfaceSize(static_cast<std::uint32_t>(Width), static_cast<std::uint32_t>(Height));

        if (!CreateProgram())
            return false;

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        glGenBuffers(1, &S.VertexBuffer);
        glGenBuffers(1, &S.IndexBuffer);

        return true;
    }

    bool Renderer::CreateProgram()
    {
        Implementation& S = *State;

        const GLuint Vertex = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(Vertex, 1, &VertexShader, nullptr);
        glCompileShader(Vertex);
        GLint Compiled = GL_FALSE;
        glGetShaderiv(Vertex, GL_COMPILE_STATUS, &Compiled);
        if (!Compiled)
        {
            glDeleteShader(Vertex);
            return false;
        }

        const GLuint Fragment = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(Fragment, 1, &FragmentShader, nullptr);
        glCompileShader(Fragment);
        glGetShaderiv(Fragment, GL_COMPILE_STATUS, &Compiled);
        if (!Compiled)
        {
            glDeleteShader(Vertex);
            glDeleteShader(Fragment);
            return false;
        }

        S.Program = glCreateProgram();
        glAttachShader(S.Program, Vertex);
        glAttachShader(S.Program, Fragment);
        glLinkProgram(S.Program);
        glDeleteShader(Vertex);
        glDeleteShader(Fragment);

        GLint Linked = GL_FALSE;
        glGetProgramiv(S.Program, GL_LINK_STATUS, &Linked);
        if (!Linked)
        {
            glDeleteProgram(S.Program);
            S.Program = 0;
            return false;
        }

        glUseProgram(S.Program);
        S.TransformLocation = glGetUniformLocation(S.Program, "uTransform");
        S.TextureLocation = glGetUniformLocation(S.Program, "uTexture");
        return true;
    }

    bool Renderer::ResizeSurface(std::uint32_t Width, std::uint32_t Height)
    {
        if (Width == 0 || Height == 0)
            return false;

        // Keep the drawing buffer in sync with the requested size.
        emscripten_set_canvas_element_size("#canvas", static_cast<int>(Width), static_cast<int>(Height));
        SetSurfaceSize(Width, Height);
        return true;
    }

    void Renderer::StartFrame()
    {
        Implementation& S = *State;
        if (!S.Program)
            return;

        const float Width = static_cast<float>(GetWidth() > 0 ? GetWidth() : 1);
        const float Height = static_cast<float>(GetHeight() > 0 ? GetHeight() : 1);

        glViewport(0, 0, static_cast<GLsizei>(Width), static_cast<GLsizei>(Height));
        glUseProgram(S.Program);

        // Same clip-space transform as the OpenGL backend: pixel row 0 maps to
        // NDC +Y (top), because OpenGL ES window Y grows upward.
        if (S.TransformLocation >= 0)
        {
            glUniform4f(S.TransformLocation, 2.f / Width, -2.f / Height, -1.f, 1.f);
        }
        if (S.TextureLocation >= 0)
            glUniform1i(S.TextureLocation, 0);

        glActiveTexture(GL_TEXTURE0);
        glDisable(GL_SCISSOR_TEST);
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        glClearColor(ClearColor.R / 255.f, ClearColor.G / 255.f, ClearColor.B / 255.f, ClearColor.A / 255.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    bool Renderer::UploadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels,
                                 std::uint32_t X, std::uint32_t Y)
    {
        Implementation& S = *State;

        auto Iter = S.Textures.find(Slot);
        GLuint Texture = 0;
        if (Iter == S.Textures.end())
        {
            if (!S.FreeTextureIds.empty())
            {
                Texture = S.FreeTextureIds.back();
                S.FreeTextureIds.pop_back();
            }
            else
            {
                Texture = S.NextTextureId++;
            }
            glGenTextures(1, &Texture);
            S.Textures.emplace(Slot, Texture);
        }
        else
        {
            Texture = Iter->second;
        }

        glBindTexture(GL_TEXTURE_2D, Texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        if (X == 0 && Y == 0)
        {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(Width), static_cast<GLsizei>(Height), 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, Pixels);
        }
        else
        {
            glTexSubImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(X), static_cast<GLint>(Y),
                            static_cast<GLsizei>(Width), static_cast<GLsizei>(Height), GL_RGBA, GL_UNSIGNED_BYTE,
                            Pixels);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        return true;
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        if (Width == 0 || Height == 0 || !Pixels)
            return false;
        UnloadTexture(Slot);
        return UploadTexture(Slot, Width, Height, Pixels, 0, 0);
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        Implementation& S = *State;
        auto Iter = S.Textures.find(Slot);
        if (Iter == S.Textures.end() || !Pixels || Width == 0 || Height == 0)
            return;
        UploadTexture(Slot, Width, Height, Pixels, X, Y);
    }

    void Renderer::UnloadTexture(std::uint32_t Slot)
    {
        Implementation& S = *State;
        auto Iter = S.Textures.find(Slot);
        if (Iter == S.Textures.end())
            return;
        if (Iter->second)
        {
            glDeleteTextures(1, &Iter->second);
            S.FreeTextureIds.push_back(Iter->second);
        }
        S.Textures.erase(Iter);
    }

    bool Renderer::ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes)
    {
        Implementation& S = *State;
        S.CurrentVertexBytes = VertexBytes;
        S.CurrentIndexBytes = IndexBytes;

        if (VertexBytes > S.VertexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(VertexBytes * 2, std::size_t(256 * 1024));
            glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(NewCapacity), nullptr, GL_STREAM_DRAW);
            S.VertexCapacity = NewCapacity;
        }
        if (IndexBytes > S.IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(NewCapacity), nullptr, GL_STREAM_DRAW);
            S.IndexCapacity = NewCapacity;
        }
        S.PointersDirty = true;
        return S.VertexBuffer != 0 && S.IndexBuffer != 0;
    }

    void Renderer::WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (!Data || Bytes == 0)
            return;
        glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
        const std::size_t CopyBytes = (std::min)(Bytes, S.VertexCapacity - Offset);
        if (CopyBytes > 0)
            glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(Offset), static_cast<GLsizeiptr>(CopyBytes), Data);
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (!Data || Bytes == 0)
            return;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
        const std::size_t CopyBytes = (std::min)(Bytes, S.IndexCapacity - Offset);
        if (CopyBytes > 0)
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>(Offset), static_cast<GLsizeiptr>(CopyBytes),
                            Data);
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        Implementation& S = *State;
        if (!S.Program || !S.VertexBuffer || !S.IndexBuffer)
            return;

        const std::int32_t Width = static_cast<std::int32_t>(GetWidth());
        const std::int32_t Height = static_cast<std::int32_t>(GetHeight());

        glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
        // POSITION float2, TEXCOORD normalized ushort2, COLOR normalized ubyte4
        // (mirrors the OpenGL backend; the IL answer to DX9's missing USHORT2N).
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(sizeof(GpuVertex)),
                              reinterpret_cast<const void*>(0));
        glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_TRUE, static_cast<GLsizei>(sizeof(GpuVertex)),
                              reinterpret_cast<const void*>(8));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, static_cast<GLsizei>(sizeof(GpuVertex)),
                              reinterpret_cast<const void*>(12));
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);

        for (const DrawBatch& Batch : Batches)
        {
            auto Iter = S.Textures.find(Batch.Texture);
            glBindTexture(GL_TEXTURE_2D, Iter != S.Textures.end() ? Iter->second : 0);

            if (Batch.HasScissor && !Batch.Scissor.IsEmpty())
            {
                glEnable(GL_SCISSOR_TEST);
                // GL scissors are bottom-left origin.
                glScissor(Batch.Scissor.Left, Height - Batch.Scissor.Bottom, Batch.Scissor.Right - Batch.Scissor.Left,
                          Batch.Scissor.Bottom - Batch.Scissor.Top);
            }
            else
            {
                glDisable(GL_SCISSOR_TEST);
            }

            const GLenum Mode = Batch.Topology == PrimitiveTopology::LineList ? GL_LINES : GL_TRIANGLES;
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
            glDrawElements(Mode, static_cast<GLsizei>(Batch.IndexCount), GL_UNSIGNED_INT,
                           reinterpret_cast<const void*>(static_cast<std::ptrdiff_t>(Batch.StartIndex) * 4));
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        (void)VSync;
        // WebGL/EGL present: hand the back buffer to the compositor.
        eglSwapBuffers(eglGetCurrentDisplay(), eglGetCurrentSurface(EGL_DRAW));
        return true;
    }
} // namespace Immediate::WebGL

#endif // IMMEDIATE_WEBGL