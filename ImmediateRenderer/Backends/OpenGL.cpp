#include "OpenGL.h"

#ifdef IMMEDIATE_OPENGL

#include <GL/gl.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

// Entry points added after OpenGL 1.1. gl.h only declares 1.1; everything
// newer is resolved through wglGetProcAddress at runtime.
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

// WGL extension tokens.
#ifndef WGL_DRAW_TO_WINDOW_ARB
#define WGL_DRAW_TO_WINDOW_ARB 0x2001
#endif
#ifndef WGL_SUPPORT_OPENGL_ARB
#define WGL_SUPPORT_OPENGL_ARB 0x2010
#endif
#ifndef WGL_DOUBLE_BUFFER_ARB
#define WGL_DOUBLE_BUFFER_ARB 0x2011
#endif
#ifndef WGL_PIXEL_TYPE_ARB
#define WGL_PIXEL_TYPE_ARB 0x2013
#endif
#ifndef WGL_COLOR_BITS_ARB
#define WGL_COLOR_BITS_ARB 0x2014
#endif
#ifndef WGL_ALPHA_BITS_ARB
#define WGL_ALPHA_BITS_ARB 0x2022
#endif
#ifndef WGL_SAMPLE_BUFFERS_ARB
#define WGL_SAMPLE_BUFFERS_ARB 0x2041
#endif
#ifndef WGL_SAMPLES_ARB
#define WGL_SAMPLES_ARB 0x2042
#endif

namespace Immediate::OpenGL
{
    namespace
    {
        using GLsizeiptrLocal = std::intptr_t;
        using GLintptrLocal = std::intptr_t;

        // ---- Function pointer types for the post-1.1 subset we use. ----
        using PFNGLGENBUFFERS = void (*)(GLsizei, GLuint*);
        using PFNGLDELETEBUFFERS = void (*)(GLsizei, const GLuint*);
        using PFNGLBINDBUFFER = void (*)(GLenum, GLuint);
        using PFNGLBUFFERDATA = void (*)(GLenum, GLsizeiptrLocal, const void*, GLenum);
        using PFNGLBUFFERSUBDATA = void (*)(GLenum, GLintptrLocal, GLsizeiptrLocal, const void*);
        using PFNGLCREATESHADER = GLuint (*)(GLenum);
        using PFNGLSHADERSOURCE = void (*)(GLuint, GLsizei, const char* const*, const GLint*);
        using PFNGLCOMPILESHADER = void (*)(GLuint);
        using PFNGLGETSHADERIV = void (*)(GLuint, GLenum, GLint*);
        using PFNGLGETSHADERINFOLOG = void (*)(GLuint, GLsizei, GLsizei*, char*);
        using PFNGLDELETESHADER = void (*)(GLuint);
        using PFNGLCREATEPROGRAM = GLuint (*)(void);
        using PFNGLATTACHSHADER = void (*)(GLuint, GLuint);
        using PFNGLLINKPROGRAM = void (*)(GLuint);
        using PFNGLGETPROGRAMIV = void (*)(GLuint, GLenum, GLint*);
        using PFNGLGETPROGRAMINFOLOG = void (*)(GLuint, GLsizei, GLsizei*, char*);
        using PFNGLDELETEPROGRAM = void (*)(GLuint);
        using PFNGLUSEPROGRAM = void (*)(GLuint);
        using PFNGLBINDATTRIBLOCATION = void (*)(GLuint, GLuint, const char*);
        using PFNGLGETUNIFORMLOCATION = GLint(*)(GLuint, const char*);
        using PFNGLUNIFORM1I = void (*)(GLint, GLint);
        using PFNGLUNIFORM4F = void (*)(GLint, float, float, float, float);
        using PFNGLVERTEXATTRIBPOINTER = void (*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
        using PFNGLENABLEVERTEXATTRIBARRAY = void (*)(GLuint);
        using PFNGLGENVERTEXARRAYS = void (*)(GLsizei, GLuint*);
        using PFNGLBINDVERTEXARRAY = void (*)(GLuint);
        using PFNGLDELETEVERTEXARRAYS = void (*)(GLsizei, const GLuint*);
        using PFNWGLSWAPINTERVALEXT = int (*)(PROC*, int);

        struct GlFunctions
        {
            PFNGLGENBUFFERS glGenBuffers = nullptr;
            PFNGLDELETEBUFFERS glDeleteBuffers = nullptr;
            PFNGLBINDBUFFER glBindBuffer = nullptr;
            PFNGLBUFFERDATA glBufferData = nullptr;
            PFNGLBUFFERSUBDATA glBufferSubData = nullptr;
            PFNGLCREATESHADER glCreateShader = nullptr;
            PFNGLSHADERSOURCE glShaderSource = nullptr;
            PFNGLCOMPILESHADER glCompileShader = nullptr;
            PFNGLGETSHADERIV glGetShaderiv = nullptr;
            PFNGLGETSHADERINFOLOG glGetShaderInfoLog = nullptr;
            PFNGLDELETESHADER glDeleteShader = nullptr;
            PFNGLCREATEPROGRAM glCreateProgram = nullptr;
            PFNGLATTACHSHADER glAttachShader = nullptr;
            PFNGLLINKPROGRAM glLinkProgram = nullptr;
            PFNGLGETPROGRAMIV glGetProgramiv = nullptr;
            PFNGLGETPROGRAMINFOLOG glGetProgramInfoLog = nullptr;
            PFNGLDELETEPROGRAM glDeleteProgram = nullptr;
            PFNGLUSEPROGRAM glUseProgram = nullptr;
            PFNGLBINDATTRIBLOCATION glBindAttribLocation = nullptr;
            PFNGLGETUNIFORMLOCATION glGetUniformLocation = nullptr;
            PFNGLUNIFORM1I glUniform1i = nullptr;
            PFNGLUNIFORM4F glUniform4f = nullptr;
            PFNGLVERTEXATTRIBPOINTER glVertexAttribPointer = nullptr;
            PFNGLENABLEVERTEXATTRIBARRAY glEnableVertexAttribArray = nullptr;
            PFNGLGENVERTEXARRAYS glGenVertexArrays = nullptr;
            PFNGLBINDVERTEXARRAY glBindVertexArray = nullptr;
            PFNGLDELETEVERTEXARRAYS glDeleteVertexArrays = nullptr;
            PFNWGLSWAPINTERVALEXT wglSwapIntervalEXT = nullptr;
        };

        // wglGetProcAddress returns nullptr (or a small integer token) for
        // names it cannot resolve; treat anything <= 3 as failure.
        void* LoadProc(const char* Name)
        {
            void* Procedure = reinterpret_cast<void*>(wglGetProcAddress(Name));
            const std::uintptr_t Value = reinterpret_cast<std::uintptr_t>(Procedure);
            return Value <= 3 ? nullptr : Procedure;
        }

        template <typename T>
        T LoadTyped(const char* Name)
        {
            return reinterpret_cast<T>(LoadProc(Name));
        }

        void LoadFunctions(GlFunctions& Out)
        {
            Out.glGenBuffers = LoadTyped<PFNGLGENBUFFERS>("glGenBuffers");
            Out.glDeleteBuffers = LoadTyped<PFNGLDELETEBUFFERS>("glDeleteBuffers");
            Out.glBindBuffer = LoadTyped<PFNGLBINDBUFFER>("glBindBuffer");
            Out.glBufferData = LoadTyped<PFNGLBUFFERDATA>("glBufferData");
            Out.glBufferSubData = LoadTyped<PFNGLBUFFERSUBDATA>("glBufferSubData");
            Out.glCreateShader = LoadTyped<PFNGLCREATESHADER>("glCreateShader");
            Out.glShaderSource = LoadTyped<PFNGLSHADERSOURCE>("glShaderSource");
            Out.glCompileShader = LoadTyped<PFNGLCOMPILESHADER>("glCompileShader");
            Out.glGetShaderiv = LoadTyped<PFNGLGETSHADERIV>("glGetShaderiv");
            Out.glGetShaderInfoLog = LoadTyped<PFNGLGETSHADERINFOLOG>("glGetShaderInfoLog");
            Out.glDeleteShader = LoadTyped<PFNGLDELETESHADER>("glDeleteShader");
            Out.glCreateProgram = LoadTyped<PFNGLCREATEPROGRAM>("glCreateProgram");
            Out.glAttachShader = LoadTyped<PFNGLATTACHSHADER>("glAttachShader");
            Out.glLinkProgram = LoadTyped<PFNGLLINKPROGRAM>("glLinkProgram");
            Out.glGetProgramiv = LoadTyped<PFNGLGETPROGRAMIV>("glGetProgramiv");
            Out.glGetProgramInfoLog = LoadTyped<PFNGLGETPROGRAMINFOLOG>("glGetProgramInfoLog");
            Out.glDeleteProgram = LoadTyped<PFNGLDELETEPROGRAM>("glDeleteProgram");
            Out.glUseProgram = LoadTyped<PFNGLUSEPROGRAM>("glUseProgram");
            Out.glBindAttribLocation = LoadTyped<PFNGLBINDATTRIBLOCATION>("glBindAttribLocation");
            Out.glGetUniformLocation = LoadTyped<PFNGLGETUNIFORMLOCATION>("glGetUniformLocation");
            Out.glUniform1i = LoadTyped<PFNGLUNIFORM1I>("glUniform1i");
            Out.glUniform4f = LoadTyped<PFNGLUNIFORM4F>("glUniform4f");
            Out.glVertexAttribPointer = LoadTyped<PFNGLVERTEXATTRIBPOINTER>("glVertexAttribPointer");
            Out.glEnableVertexAttribArray = LoadTyped<PFNGLENABLEVERTEXATTRIBARRAY>("glEnableVertexAttribArray");
            Out.glGenVertexArrays = LoadTyped<PFNGLGENVERTEXARRAYS>("glGenVertexArrays");
            Out.glBindVertexArray = LoadTyped<PFNGLBINDVERTEXARRAY>("glBindVertexArray");
            Out.glDeleteVertexArrays = LoadTyped<PFNGLDELETEVERTEXARRAYS>("glDeleteVertexArrays");
            Out.wglSwapIntervalEXT = LoadTyped<PFNWGLSWAPINTERVALEXT>("wglSwapIntervalEXT");
        }

        // GLSL 120: OpenGL 2.x through 4.x compatibility profiles.
        constexpr const char* VertexShader120 = R"(
            #version 120
            attribute vec2 aPosition;
            attribute vec2 aTexCoord;
            attribute vec4 aColor;
            uniform vec4 uTransform; // xy = scale, zw = translate
            varying vec2 vTexCoord;
            varying vec4 vColor;
            void main()
            {
                vTexCoord = aTexCoord;
                vColor = aColor;
                gl_Position = vec4(aPosition * uTransform.xy + uTransform.zw, 0.0, 1.0);
            }
        )";

        constexpr const char* FragmentShader120 = R"(
            #version 120
            varying vec2 vTexCoord;
            varying vec4 vColor;
            uniform sampler2D uTexture;
            void main()
            {
                gl_FragColor = vColor * texture2D(uTexture, vTexCoord);
            }
        )";

        // GLSL 330 core: OpenGL 3.2+ core profiles (and anything newer).
        constexpr const char* VertexShader330 = R"(
            #version 330 core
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

        constexpr const char* FragmentShader330 = R"(
            #version 330 core
            in vec2 vTexCoord;
            in vec4 vColor;
            out vec4 FragColor;
            uniform sampler2D uTexture;
            void main()
            {
                FragColor = vColor * texture(uTexture, vTexCoord);
            }
        )";

        bool CompileShader(const GlFunctions& Gl, GLuint Shader, const char* Source)
        {
            Gl.glShaderSource(Shader, 1, &Source, nullptr);
            Gl.glCompileShader(Shader);
            GLint Status = GL_FALSE;
            Gl.glGetShaderiv(Shader, GL_COMPILE_STATUS, &Status);
            return Status == GL_TRUE;
        }

        void PrintShaderLog(const GlFunctions& Gl, GLuint Shader)
        {
            GLint Length = 0;
            Gl.glGetShaderiv(Shader, GL_INFO_LOG_LENGTH, &Length);
            if (Length > 1)
            {
                std::vector<char> Log(static_cast<std::size_t>(Length));
                Gl.glGetShaderInfoLog(Shader, Length, nullptr, Log.data());
                Log[static_cast<std::size_t>(Length) - 1] = '\0';
                // Kept quiet on purpose: shader logs are only interesting when
                // nothing renders. Enable with a debugger if needed.
                (void)Log.data();
            }
        }

        GLuint BuildProgram(const GlFunctions& Gl, const char* VertexSource, const char* FragmentSource)
        {
            const GLuint Vertex = Gl.glCreateShader(GL_VERTEX_SHADER);
            const GLuint Fragment = Gl.glCreateShader(GL_FRAGMENT_SHADER);
            if (!Vertex || !Fragment)
                return 0;

            const bool VertexOk = CompileShader(Gl, Vertex, VertexSource);
            const bool FragmentOk = CompileShader(Gl, Fragment, FragmentSource);
            if (!VertexOk || !FragmentOk)
            {
                if (!VertexOk)
                    PrintShaderLog(Gl, Vertex);
                if (!FragmentOk)
                    PrintShaderLog(Gl, Fragment);
                Gl.glDeleteShader(Vertex);
                Gl.glDeleteShader(Fragment);
                return 0;
            }

            const GLuint Program = Gl.glCreateProgram();
            if (!Program)
            {
                Gl.glDeleteShader(Vertex);
                Gl.glDeleteShader(Fragment);
                return 0;
            }

            Gl.glAttachShader(Program, Vertex);
            Gl.glAttachShader(Program, Fragment);
            // Explicit attribute locations keep the vertex layout stable.
            Gl.glBindAttribLocation(Program, 0, "aPosition");
            Gl.glBindAttribLocation(Program, 1, "aTexCoord");
            Gl.glBindAttribLocation(Program, 2, "aColor");
            Gl.glLinkProgram(Program);

            Gl.glDeleteShader(Vertex);
            Gl.glDeleteShader(Fragment);

            GLint Status = GL_FALSE;
            Gl.glGetProgramiv(Program, GL_LINK_STATUS, &Status);
            if (Status != GL_TRUE)
            {
                Gl.glGetProgramInfoLog(Program, 0, nullptr, nullptr);
                Gl.glDeleteProgram(Program);
                return 0;
            }
            return Program;
        }
    } // namespace

    struct Renderer::Implementation
    {
        HWND Window = nullptr;
        HDC DeviceContext = nullptr;
        HGLRC Context = nullptr;

        bool LegacyMode = false; // OpenGL 1.x fixed function
        std::uint32_t MajorVersion = 0;
        std::uint32_t MinorVersion = 0;

        GlFunctions Gl;
        bool HasVertexArrays = false;
        GLuint VertexArray = 0;

        GLuint Program = 0;
        GLint TransformLocation = -1;
        GLint TextureLocation = -1;

        GLuint VertexBuffer = 0;
        GLuint IndexBuffer = 0;
        std::size_t VertexCapacity = 0; // bytes
        std::size_t IndexCapacity = 0;  // bytes (uint32-sized)
        bool PointersDirty = true;
        bool IndicesDirty = true;
        GLenum IndexType = GL_UNSIGNED_SHORT;

        // CPU copies of the frame's index data: pre-3.0 GL only accepts
        // 16-bit indices in glDrawElements, so the 32-bit stream is narrowed
        // when every index fits. Legacy mode draws from client arrays.
        std::vector<std::uint32_t> IndexMirror;
        std::vector<std::uint16_t> IndexMirror16;
        std::vector<std::uint16_t> LegacyIndexMirror;

        // Legacy (OpenGL 1.x) client-array mirrors.
        std::vector<std::uint8_t> LegacyVertexMirror;
        std::vector<Vector2> LegacyUvMirror;

        std::unordered_map<std::uint32_t, GLuint> Textures;

        std::int32_t CurrentSwapInterval = -1;
    };

    Renderer::Renderer()
    {
        State = std::make_unique<Implementation>();
    }

    std::unique_ptr<Renderer> Renderer::Create(const RendererDescription& Description)
    {
        if (!Description.Window)
            return nullptr;

        auto Instance = std::unique_ptr<Renderer>(new Renderer());
        if (!Instance->Initialize(Description))
            return nullptr;
        return Instance;
    }

    Renderer::~Renderer()
    {
        if (State)
        {
            auto& Gl = State->Gl;
            if (State->Context)
            {
                wglMakeCurrent(nullptr, nullptr);

                for (const auto& [Slot, Texture] : State->Textures)
                    if (Texture)
                        glDeleteTextures(1, &Texture);
                State->Textures.clear();

                if (State->Program && Gl.glDeleteProgram)
                    Gl.glDeleteProgram(State->Program);
                if (State->VertexArray && Gl.glDeleteVertexArrays && State->HasVertexArrays)
                    Gl.glDeleteVertexArrays(1, &State->VertexArray);
                if (State->VertexBuffer && Gl.glDeleteBuffers)
                    Gl.glDeleteBuffers(1, &State->VertexBuffer);
                if (State->IndexBuffer && Gl.glDeleteBuffers)
                    Gl.glDeleteBuffers(1, &State->IndexBuffer);

                wglDeleteContext(State->Context);
                State->Context = nullptr;
            }
            if (State->DeviceContext)
            {
                ReleaseDC(State->Window, State->DeviceContext);
                State->DeviceContext = nullptr;
            }
        }
    }

    bool Renderer::CreateDevice(const RendererDescription& Description)
    {
        Implementation& S = *State;
        S.Window = reinterpret_cast<HWND>(Description.Window);

        S.DeviceContext = GetDC(S.Window);
        if (!S.DeviceContext)
            return false;


        PIXELFORMATDESCRIPTOR Descriptor{};
        Descriptor.nSize = sizeof(Descriptor);
        Descriptor.nVersion = 1;
        Descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        Descriptor.iPixelType = PFD_TYPE_RGBA;
        Descriptor.cColorBits = 32;
        Descriptor.cAlphaBits = 8;
        Descriptor.iLayerType = PFD_MAIN_PLANE;

        // Multisampling is best effort: try an ARB pixel format with the
        // requested sample count, fall back to the plain format.
        bool FormatChosen = false;
        if (Description.SampleCount > 1)
        {
            using PFNCHOOSEPIXELFORMATARB = BOOL(WINAPI*)(HDC, const int*, const FLOAT*, INT, INT*, UINT*);
            const auto ChoosePixelFormatARB =
                reinterpret_cast<PFNCHOOSEPIXELFORMATARB>(LoadProc("wglChoosePixelFormatARB"));
            if (ChoosePixelFormatARB)
            {
                const INT Attributes[] = {
                    WGL_DRAW_TO_WINDOW_ARB, 1,
                    WGL_SUPPORT_OPENGL_ARB, 1,
                    WGL_DOUBLE_BUFFER_ARB,  1,
                    WGL_PIXEL_TYPE_ARB,     PFD_TYPE_RGBA,
                    WGL_COLOR_BITS_ARB,     32,
                    WGL_ALPHA_BITS_ARB,     8,
                    WGL_SAMPLE_BUFFERS_ARB, 1,
                    WGL_SAMPLES_ARB,        static_cast<INT>(Description.SampleCount),
                    0};
                INT Format = 0;
                UINT Count = 0;
                if (ChoosePixelFormatARB(S.DeviceContext, Attributes, nullptr, 1, &Format, &Count) && Count > 0)
                {
                    if (SetPixelFormat(S.DeviceContext, Format, &Descriptor))
                        FormatChosen = true;
                    // Otherwise fall through: an already-set format is kept.
                }
            }
        }
        if (!FormatChosen)
        {
            const INT Format = ChoosePixelFormat(S.DeviceContext, &Descriptor);
            if (!Format)
                return false;
            if (!SetPixelFormat(S.DeviceContext, Format, &Descriptor))
            {
                // SetPixelFormat fails when the window's device context
                // already carries a pixel format (the GLFW window layer sets
                // one at window creation). That format is OpenGL-compatible,
                // so keep it instead of failing.
                if (GetPixelFormat(S.DeviceContext) == 0)
                    return false;
            }
        }

        S.Context = wglCreateContext(S.DeviceContext);
        if (!S.Context)
            return false;

        if (!wglMakeCurrent(S.DeviceContext, S.Context))
            return false;

        // Track the client size from the start; QueueResize updates it later.
        {
            RECT Client{0, 0, 0, 0};
            if (GetClientRect(S.Window, &Client))
                SetSurfaceSize(static_cast<std::uint32_t>(Client.right - Client.left),
                               static_cast<std::uint32_t>(Client.bottom - Client.top));
        }


        LoadFunctions(S.Gl);

        // Detect the context version.
        const char* VersionString = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        if (!VersionString)
            return false;

        S.MajorVersion = 0;
        S.MinorVersion = 0;
        {
            const char* Cursor = VersionString;
            S.MajorVersion = static_cast<std::uint32_t>(std::strtoul(Cursor, const_cast<char**>(&Cursor), 10));
            if (*Cursor == '.')
            {
                ++Cursor;
                S.MinorVersion = static_cast<std::uint32_t>(std::strtoul(Cursor, const_cast<char**>(&Cursor), 10));
            }
        }

        if (S.MajorVersion >= 2 && S.Gl.glCreateShader && S.Gl.glCreateProgram && S.Gl.glLinkProgram)
        {
            // GLSL 120 covers 2.x and compatibility profiles; 330 core covers
            // 3.2+ core profiles where 120 was removed.
            S.Program = BuildProgram(S.Gl, VertexShader120, FragmentShader120);
            if (!S.Program)
                S.Program = BuildProgram(S.Gl, VertexShader330, FragmentShader330);
            if (!S.Program)
            return false;


            S.TransformLocation = S.Gl.glGetUniformLocation(S.Program, "uTransform");
            S.TextureLocation = S.Gl.glGetUniformLocation(S.Program, "uTexture");

            if (S.Gl.glGenVertexArrays)
            {
                S.HasVertexArrays = true;
                S.Gl.glGenVertexArrays(1, &S.VertexArray);
            }
        }
        else
        {
            // OpenGL 1.x: fixed function with client-side arrays.
            S.LegacyMode = true;
        }

        // Shared state.
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_DITHER);

        if (S.LegacyMode)
        {
            glEnable(GL_TEXTURE_2D);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        }

        return true;
    }

    bool Renderer::ResizeSurface(std::uint32_t, std::uint32_t)
    {
        // The viewport is refreshed every frame in StartFrame; OpenGL needs no
        // other resize work.
        return true;
    }

    void Renderer::StartFrame()
    {
        Implementation& S = *State;
        const std::uint32_t Width = GetWidth();
        const std::uint32_t Height = GetHeight();
        if (Width > 0 && Height > 0)
            glViewport(0, 0, static_cast<GLsizei>(Width), static_cast<GLsizei>(Height));

        if (!S.LegacyMode && S.Program)
        {
            S.Gl.glUseProgram(S.Program);
            if (S.TextureLocation >= 0)
                S.Gl.glUniform1i(S.TextureLocation, 0);
        }
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        glClearColor(ClearColor.R / 255.f, ClearColor.G / 255.f, ClearColor.B / 255.f, ClearColor.A / 255.f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        UnloadTexture(Slot);
        if (Width == 0 || Height == 0)
            return false;

        GLuint Texture = 0;
        glGenTextures(1, &Texture);
        if (!Texture)
            return false;

        glBindTexture(GL_TEXTURE_2D, Texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        // Canonical RGBA8 source; GL reads it in order, no channel swap.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(Width), static_cast<GLsizei>(Height), 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, Pixels);
        glBindTexture(GL_TEXTURE_2D, 0);

        State->Textures.emplace(Slot, Texture);
        return true;
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        const auto Iter = State->Textures.find(Slot);
        if (Iter == State->Textures.end() || !Pixels || Width == 0 || Height == 0)
            return;

        glBindTexture(GL_TEXTURE_2D, Iter->second);
        glTexSubImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(X), static_cast<GLint>(Y),
                        static_cast<GLsizei>(Width), static_cast<GLsizei>(Height), GL_RGBA, GL_UNSIGNED_BYTE,
                        Pixels);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void Renderer::UnloadTexture(std::uint32_t Slot)
    {
        const auto Iter = State->Textures.find(Slot);
        if (Iter != State->Textures.end())
        {
            if (Iter->second)
                glDeleteTextures(1, &Iter->second);
            State->Textures.erase(Iter);
        }
    }

    bool Renderer::ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes)
    {
        Implementation& S = *State;
        auto& Gl = S.Gl;

        if (VertexBytes > S.VertexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(VertexBytes * 2, std::size_t(256 * 1024));
            if (S.VertexBuffer && Gl.glDeleteBuffers)
                Gl.glDeleteBuffers(1, &S.VertexBuffer);
            S.VertexBuffer = 0;
            if (!Gl.glGenBuffers)
                return false;
            Gl.glGenBuffers(1, &S.VertexBuffer);
            if (!S.VertexBuffer)
                return false;
            Gl.glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
            Gl.glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptrLocal>(NewCapacity), nullptr, GL_DYNAMIC_DRAW);
            S.VertexCapacity = NewCapacity;
            S.PointersDirty = true;
        }

        if (IndexBytes > S.IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));
            if (S.IndexBuffer && Gl.glDeleteBuffers)
                Gl.glDeleteBuffers(1, &S.IndexBuffer);
            S.IndexBuffer = 0;
            if (!Gl.glGenBuffers)
                return false;
            Gl.glGenBuffers(1, &S.IndexBuffer);
            if (!S.IndexBuffer)
                return false;
            Gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
            Gl.glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptrLocal>(NewCapacity), nullptr,
                            GL_DYNAMIC_DRAW);
            S.IndexCapacity = NewCapacity;
        }

        return true;
    }

    void Renderer::WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;

        if (S.LegacyMode)
        {
            // Client arrays read from CPU memory: keep a mirror and extract
            // the 16-bit UVs into normalized floats (GL 1.x texture pointers
            // have no normalized-integer variant).
            const std::uint8_t* Source = static_cast<const std::uint8_t*>(Data);
            const std::size_t VertexCount = Bytes / sizeof(GpuVertex);

            const std::size_t BaseVertex = Offset / sizeof(GpuVertex);
            if (S.LegacyVertexMirror.size() < BaseVertex + VertexCount)
                S.LegacyVertexMirror.resize(BaseVertex + VertexCount);
            std::memcpy(S.LegacyVertexMirror.data() + BaseVertex * sizeof(GpuVertex), Source, Bytes);

            if (S.LegacyUvMirror.size() < BaseVertex + VertexCount)
                S.LegacyUvMirror.resize(BaseVertex + VertexCount);
            for (std::size_t Index = 0; Index < VertexCount; ++Index)
            {
                const GpuVertex& Vertex = reinterpret_cast<const GpuVertex*>(Source)[Index];
                S.LegacyUvMirror[BaseVertex + Index] = {Vertex.U / 65535.f, Vertex.V / 65535.f};
            }
            return;
        }

        if (S.Gl.glBindBuffer && S.VertexBuffer)
        {
            S.Gl.glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
            S.Gl.glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptrLocal>(Offset),
                                 static_cast<GLsizeiptrLocal>(Bytes), Data);
        }
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        const std::uint32_t* Source = static_cast<const std::uint32_t*>(Data);
        const std::size_t Count = Bytes / sizeof(std::uint32_t);
        const std::size_t BaseIndex = Offset / sizeof(std::uint32_t);

        if (S.IndexMirror.size() < BaseIndex + Count)
            S.IndexMirror.resize(BaseIndex + Count);
        std::memcpy(S.IndexMirror.data() + BaseIndex, Source, Bytes);
        S.IndicesDirty = true;
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        Implementation& S = *State;
        const std::uint32_t Width = GetWidth();
        const std::uint32_t Height = GetHeight();
        if (Width == 0 || Height == 0 || Batches.empty())
            return;

        auto& Gl = S.Gl;

        if (S.LegacyMode)
        {
            // Narrow the index stream to 16 bits when possible (GL 1.x only
            // accepts GL_UNSIGNED_SHORT in glDrawElements).
            S.LegacyIndexMirror.clear();
            bool FitsIn16 = true;
            S.LegacyIndexMirror.reserve(S.IndexMirror.size());
            for (const std::uint32_t Index : S.IndexMirror)
            {
                if (Index > 0xFFFFu)
                {
                    FitsIn16 = false;
                    break;
                }
                S.LegacyIndexMirror.push_back(static_cast<std::uint16_t>(Index));
            }
            if (!FitsIn16)
                return; // indices beyond 16 bits need OpenGL 3.0+

            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
            glVertexPointer(2, GL_FLOAT, static_cast<GLsizei>(sizeof(GpuVertex)),
                            S.LegacyVertexMirror.empty() ? nullptr : S.LegacyVertexMirror.data());
            glTexCoordPointer(2, GL_FLOAT, static_cast<GLsizei>(sizeof(Vector2)),
                              S.LegacyUvMirror.empty() ? nullptr : S.LegacyUvMirror.data());
            glColorPointer(4, GL_UNSIGNED_BYTE, static_cast<GLsizei>(sizeof(GpuVertex)),
                           S.LegacyVertexMirror.empty() ? nullptr
                                                        : S.LegacyVertexMirror.data() + 12);

            for (const DrawBatch& Batch : Batches)
            {
                const auto Iter = S.Textures.find(Batch.Texture);
                glBindTexture(GL_TEXTURE_2D, Iter != S.Textures.end() ? Iter->second : 0);

                if (Batch.HasScissor && !Batch.Scissor.IsEmpty())
                {
                    glEnable(GL_SCISSOR_TEST);
                    // GL scissors are bottom-left origin.
                    glScissor(Batch.Scissor.Left,
                              static_cast<GLint>(Height) - Batch.Scissor.Bottom,
                              Batch.Scissor.Right - Batch.Scissor.Left,
                              Batch.Scissor.Bottom - Batch.Scissor.Top);
                }
                else
                {
                    glDisable(GL_SCISSOR_TEST);
                }

                const GLenum Mode = Batch.Topology == PrimitiveTopology::LineList ? GL_LINES : GL_TRIANGLES;
                glDrawElements(Mode, static_cast<GLsizei>(Batch.IndexCount), GL_UNSIGNED_SHORT,
                               S.LegacyIndexMirror.empty()
                                   ? nullptr
                                   : static_cast<const void*>(S.LegacyIndexMirror.data() + Batch.StartIndex));
            }

            glDisableClientState(GL_COLOR_ARRAY);
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
            return;
        }

        // Shader path: upload the (possibly narrowed) index stream.
        if (S.IndicesDirty && !S.IndexMirror.empty())
        {
            std::uint32_t MaxIndex = 0;
            for (const std::uint32_t Index : S.IndexMirror)
                MaxIndex = (std::max)(MaxIndex, Index);

            if (MaxIndex <= 0xFFFFu)
            {
                S.IndexMirror16.resize(S.IndexMirror.size());
                for (std::size_t Index = 0; Index < S.IndexMirror.size(); ++Index)
                    S.IndexMirror16[Index] = static_cast<std::uint16_t>(S.IndexMirror[Index]);
                S.IndexType = GL_UNSIGNED_SHORT;
                Gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
                Gl.glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0,
                                   static_cast<GLsizeiptrLocal>(S.IndexMirror16.size() * 2),
                                   S.IndexMirror16.data());
            }
            else if (S.MajorVersion >= 3)
            {
                S.IndexType = GL_UNSIGNED_INT;
                Gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
                Gl.glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0,
                                   static_cast<GLsizeiptrLocal>(S.IndexMirror.size() * 4), S.IndexMirror.data());
            }
            else
            {
                return; // 32-bit indices need OpenGL 3.0+
            }
            S.IndicesDirty = false;
        }

        if (S.HasVertexArrays)
            Gl.glBindVertexArray(S.VertexArray);

        if (S.PointersDirty)
        {
            Gl.glBindBuffer(GL_ARRAY_BUFFER, S.VertexBuffer);
            // POSITION: float2. TEXCOORD0: normalized ushort2 (the GL answer
            // to DX9's missing USHORT2N). COLOR0: normalized ubyte4.
            Gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(sizeof(GpuVertex)),
                                     reinterpret_cast<const void*>(0));
            Gl.glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_TRUE, static_cast<GLsizei>(sizeof(GpuVertex)),
                                     reinterpret_cast<const void*>(8));
            Gl.glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, static_cast<GLsizei>(sizeof(GpuVertex)),
                                     reinterpret_cast<const void*>(12));
            Gl.glEnableVertexAttribArray(0);
            Gl.glEnableVertexAttribArray(1);
            Gl.glEnableVertexAttribArray(2);
            Gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
            S.PointersDirty = false;
        }

        if (S.TransformLocation >= 0)
        {
            Gl.glUniform4f(S.TransformLocation, 2.f / static_cast<float>(Width), -2.f / static_cast<float>(Height),
                           -1.f, 1.f);
        }

        const std::size_t IndexStride = S.IndexType == GL_UNSIGNED_INT ? 4 : 2;

        for (const DrawBatch& Batch : Batches)
        {
            const auto Iter = S.Textures.find(Batch.Texture);
            glBindTexture(GL_TEXTURE_2D, Iter != S.Textures.end() ? Iter->second : 0);

            if (Batch.HasScissor && !Batch.Scissor.IsEmpty())
            {
                glEnable(GL_SCISSOR_TEST);
                // GL scissors are bottom-left origin.
                glScissor(Batch.Scissor.Left, static_cast<GLint>(Height) - Batch.Scissor.Bottom,
                          Batch.Scissor.Right - Batch.Scissor.Left, Batch.Scissor.Bottom - Batch.Scissor.Top);
            }
            else
            {
                glDisable(GL_SCISSOR_TEST);
            }

            const GLenum Mode = Batch.Topology == PrimitiveTopology::LineList ? GL_LINES : GL_TRIANGLES;
            Gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, S.IndexBuffer);
            glDrawElements(Mode, static_cast<GLsizei>(Batch.IndexCount), S.IndexType,
                           reinterpret_cast<const void*>(Batch.StartIndex * IndexStride));
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        Implementation& S = *State;

        const std::int32_t Desired = VSync ? 1 : 0;
        if (S.Gl.wglSwapIntervalEXT && Desired != S.CurrentSwapInterval)
        {
            S.Gl.wglSwapIntervalEXT(nullptr, Desired);
            S.CurrentSwapInterval = Desired;
        }

        return SwapBuffers(S.DeviceContext) ? true : false;
    }
} // namespace Immediate::OpenGL

#endif // IMMEDIATE_OPENGL