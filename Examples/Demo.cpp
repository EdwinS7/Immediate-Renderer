// Shape gallery demo: exercises every DrawList primitive so each one can be
// verified visually —
//   - solid quads (opaque + alpha-blended overlapping pair)
//   - rounded rects (radius 0 fallback, small/medium/large, clamped radius,
//     capsule, circle)
//   - lines (thickness 1..16, vertical, diagonal, zero-length dot, starburst)
//   - textured quads (checker full UV, tinted, partial UV sampling, gradient,
//     plus an UpdateTexture patch proving the write path)
//   - clipping (nested PushClip/PopClip, content overflowing the clip, and
//     marker quads positioned OUTSIDE the clip rects that must stay invisible)
//   - text (ASCII, UTF-8 multi-byte, two font sizes)
//
// Run without arguments for an interactive window (Esc or X closes).
// Run with --smoke to render, capture the window to screenshot.bmp and exit.

#include "ImmediateRenderer/ImmediateRenderer.h"
#include "ImmediateRenderer/Backends/Win32.h"

#if defined(IMMEDIATE_GLFW_WINDOW) && defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    std::string FindFont(const std::vector<std::string>& Candidates)
    {
        for (const auto& Candidate : Candidates)
        {
            if (std::filesystem::exists(Candidate))
                return Candidate;
        }
        return {};
    }

    // 64x64 checker with 8x8 cells, light/dark so tints multiply visibly.
    std::vector<std::uint8_t> MakeChecker(std::uint32_t Size, std::uint32_t Cells)
    {
        std::vector<std::uint8_t> Pixels(static_cast<std::size_t>(Size) * Size * 4);
        const float CellSize = static_cast<float>(Size) / static_cast<float>(Cells);
        for (std::uint32_t Y = 0; Y < Size; ++Y)
        {
            for (std::uint32_t X = 0; X < Size; ++X)
            {
                const bool Light = ((static_cast<int>(X / CellSize) + static_cast<int>(Y / CellSize)) % 2) == 0;
                std::uint8_t* Pixel = &Pixels[(static_cast<std::size_t>(Y) * Size + X) * 4];
                if (Light)
                {
                    Pixel[0] = 245; Pixel[1] = 245; Pixel[2] = 245;
                }
                else
                {
                    Pixel[0] = 60; Pixel[1] = 60; Pixel[2] = 66;
                }
                Pixel[3] = 255;
            }
        }
        return Pixels;
    }

    // 64x64 horizontal R -> G -> B ramp.
    std::vector<std::uint8_t> MakeGradient(std::uint32_t Size)
    {
        std::vector<std::uint8_t> Pixels(static_cast<std::size_t>(Size) * Size * 4);
        for (std::uint32_t Y = 0; Y < Size; ++Y)
        {
            for (std::uint32_t X = 0; X < Size; ++X)
            {
                const float T = static_cast<float>(X) / static_cast<float>(Size - 1);
                float R = 0.f, G = 0.f, B = 0.f;
                if (T < 0.5f)
                {
                    R = 255.f * (1.f - 2.f * T);
                    G = 255.f * (2.f * T);
                }
                else
                {
                    const float U = 2.f * T - 1.f;
                    G = 255.f * (1.f - U);
                    B = 255.f * U;
                }
                std::uint8_t* Pixel = &Pixels[(static_cast<std::size_t>(Y) * Size + X) * 4];
                Pixel[0] = static_cast<std::uint8_t>(R);
                Pixel[1] = static_cast<std::uint8_t>(G);
                Pixel[2] = static_cast<std::uint8_t>(B);
                Pixel[3] = 255;
            }
        }
        return Pixels;
    }

    // Writes an uncompressed 24-bit BMP of the window's client area. Uses
    // PrintWindow(PW_RENDERFULLCONTENT) so the capture works even when the
    // window is occluded or behind other windows (it renders the window's own
    // composited content, including hardware-accelerated D3D frames).
    bool WriteBmp(const std::string& Path, HWND Window)
    {
        RECT Client{0, 0, 0, 0};
        GetClientRect(Window, &Client);
        const int Width = Client.right - Client.left;
        const int Height = Client.bottom - Client.top;
        if (Width <= 0 || Height <= 0)
            return false;

        // Full-window bounds, to locate the client area inside the window.
        RECT WindowRect{0, 0, 0, 0};
        GetWindowRect(Window, &WindowRect);
        const int FullWidth = WindowRect.right - WindowRect.left;
        const int FullHeight = WindowRect.bottom - WindowRect.top;
        if (FullWidth <= 0 || FullHeight <= 0)
            return false;

        POINT ClientOrigin{0, 0};
        ClientToScreen(Window, &ClientOrigin);
        const int OffsetX = ClientOrigin.x - WindowRect.left;
        const int OffsetY = ClientOrigin.y - WindowRect.top;

        HDC ScreenDC = GetDC(nullptr);

        // Render the entire window (title bar included) into a bitmap.
        HDC FullDC = CreateCompatibleDC(ScreenDC);
        HBITMAP FullBitmap = CreateCompatibleBitmap(ScreenDC, FullWidth, FullHeight);
        HBITMAP PreviousFull = static_cast<HBITMAP>(SelectObject(FullDC, FullBitmap));
        PrintWindow(Window, FullDC, PW_RENDERFULLCONTENT);

        // Crop the client area out of the full-window render.
        HDC MemoryDC = CreateCompatibleDC(ScreenDC);
        HBITMAP Bitmap = CreateCompatibleBitmap(ScreenDC, Width, Height);
        HBITMAP PreviousBitmap = static_cast<HBITMAP>(SelectObject(MemoryDC, Bitmap));
        BitBlt(MemoryDC, 0, 0, Width, Height, FullDC, OffsetX, OffsetY, SRCCOPY);

        BITMAP BitmapInfo{};
        GetObject(Bitmap, sizeof(BITMAP), &BitmapInfo);
        const int Rows = BitmapInfo.bmHeight;
        const int Padding = (4 - (Width * 3) % 4) % 4;

        BITMAPINFO Header{};
        Header.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        Header.bmiHeader.biWidth = Width;
        Header.bmiHeader.biHeight = Rows;
        Header.bmiHeader.biPlanes = 1;
        Header.bmiHeader.biBitCount = 24;
        Header.bmiHeader.biCompression = BI_RGB;

        const int BytesPerRow = Width * 3 + Padding;
        const int PixelBytes = BytesPerRow * Rows;

        void* Pixels = HeapAlloc(GetProcessHeap(), 0, PixelBytes);
        GetDIBits(MemoryDC, Bitmap, 0, Rows, Pixels, &Header, DIB_RGB_COLORS);

        std::ofstream File(Path, std::ios::binary | std::ios::trunc);
        if (!File)
        {
            HeapFree(GetProcessHeap(), 0, Pixels);
            SelectObject(MemoryDC, PreviousBitmap);
            SelectObject(FullDC, PreviousFull);
            DeleteObject(Bitmap);
            DeleteObject(FullBitmap);
            DeleteDC(MemoryDC);
            DeleteDC(FullDC);
            ReleaseDC(nullptr, ScreenDC);
            return false;
        }

        const int FileSize = 14 + sizeof(BITMAPINFOHEADER) + PixelBytes;
        // BMP header
        const std::uint8_t Two[2]{'B', 'M'};
        File.write(reinterpret_cast<const char*>(Two), 2);
        const std::uint32_t Size = FileSize;
        File.write(reinterpret_cast<const char*>(&Size), 4);
        const std::uint16_t Zero = 0;
        File.write(reinterpret_cast<const char*>(&Zero), 2);
        File.write(reinterpret_cast<const char*>(&Zero), 2);
        const std::uint32_t PixelOffset = 14 + sizeof(BITMAPINFOHEADER);
        File.write(reinterpret_cast<const char*>(&PixelOffset), 4);
        File.write(reinterpret_cast<const char*>(&Header.bmiHeader), sizeof(BITMAPINFOHEADER));
        File.write(reinterpret_cast<const char*>(Pixels), PixelBytes);

        HeapFree(GetProcessHeap(), 0, Pixels);
        SelectObject(MemoryDC, PreviousBitmap);
        SelectObject(FullDC, PreviousFull);
        DeleteObject(Bitmap);
        DeleteObject(FullBitmap);
        DeleteDC(MemoryDC);
        DeleteDC(FullDC);
        ReleaseDC(nullptr, ScreenDC);
        return true;
    }
} // namespace

int main(int argc, char** argv)
{
    namespace win32 = Immediate::Win32;
    using namespace Immediate;

    bool Smoke = false;
    GraphicsApi Api = DefaultApi;
    bool ApiSpecified = false;
    bool UseGlfw = false;

    auto ParseApi = [](std::string_view Name) -> GraphicsApi {
        if (Name == "dx9" || Name == "d3d9")
            return GraphicsApi::DirectX9;
        if (Name == "dx10" || Name == "d3d10")
            return GraphicsApi::DirectX10;
        if (Name == "dx11" || Name == "d3d11")
            return GraphicsApi::DirectX11;
        if (Name == "dx12" || Name == "d3d12")
            return GraphicsApi::DirectX12;
        if (Name == "opengl" || Name == "gl")
            return GraphicsApi::OpenGL;
        if (Name == "vulkan" || Name == "vk")
            return GraphicsApi::Vulkan;
        if (Name == "metal")
            return GraphicsApi::Metal;
        if (Name == "webgl" || Name == "gl2")
            return GraphicsApi::WebGL;
        return GraphicsApi::DirectX11; // unreachable for valid input
    };

    for (int Index = 1; Index < argc; ++Index)
    {
        if (std::strcmp(argv[Index], "--smoke") == 0)
        {
            Smoke = true;
        }
        else if (std::strcmp(argv[Index], "--backend") == 0 && Index + 1 < argc)
        {
            Api = ParseApi(argv[++Index]);
            ApiSpecified = true;
        }
        else if (std::strcmp(argv[Index], "--glfw") == 0)
        {
            UseGlfw = true;
        }
    }

#if defined(IMMEDIATE_GLFW_WINDOW)
    std::unique_ptr<Immediate::GLFW::Window> GlfwWindow;
#endif
    std::unique_ptr<win32::Window> Win32Window;
    void* RendererWindow = nullptr;
    HWND ScreenshotWindow = nullptr;

    if (UseGlfw)
    {
#if defined(IMMEDIATE_GLFW_WINDOW)
        GlfwWindow = std::make_unique<Immediate::GLFW::Window>("Immediate-Renderer — shape gallery", 1280, 900);
        if (GlfwWindow->GetHandle())
        {
            // Graphics backends want the native window handle, not the GLFW
            // wrapper pointer.
            RendererWindow = static_cast<void*>(glfwGetWin32Window(GlfwWindow->GetHandle()));
            ScreenshotWindow = static_cast<HWND>(RendererWindow);
        }
#else
        std::cout << "The GLFW window layer is not compiled in (BACKEND_GLFW)" << std::endl;
        return 1;
#endif
    }
    else
    {
        Win32Window = std::make_unique<win32::Window>(win32::ToWide("Immediate-Renderer — shape gallery"), 1280,
                                                      900);
        if (Win32Window->GetHandle())
        {
            RendererWindow = static_cast<void*>(Win32Window->GetHandle());
            ScreenshotWindow = Win32Window->GetHandle();
        }
    }
    if (!RendererWindow)
    {
        std::cout << "Window creation failed" << std::endl;
        return 1;
    }

    auto Renderer = CreateRenderer(Api, {.Window = RendererWindow, .SampleCount = 1, .VSync = false});
    if (!Renderer)
    {
        std::cout << "Failed to create renderer" << (ApiSpecified ? " (requested backend not built in?)" : "")
                  << std::endl;
        return 1;
    }

    const std::string FontPath = FindFont({
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
        "C:\\Windows\\Fonts\\calibri.ttf",
    });
    std::unique_ptr<Font> BodyFont;
    std::unique_ptr<Font> TitleFont;
    if (!FontPath.empty())
    {
        BodyFont = Font::Load(*Renderer, {FontPath, 18, FontStyle::Normal});
        TitleFont = Font::Load(*Renderer, {FontPath, 28, FontStyle::Normal});
    }

    // Demo textures.
    const std::vector<std::uint8_t> CheckerPixels = MakeChecker(64, 8);
    const std::vector<std::uint8_t> GradientPixels = MakeGradient(64);
    const TextureHandle CheckerTexture = Renderer->CreateTexture(64, 64, CheckerPixels.data());
    const TextureHandle GradientTexture = Renderer->CreateTexture(64, 64, GradientPixels.data());
    const std::uint32_t CheckerSlot = Renderer->GetTextureSlot(CheckerTexture);
    const std::uint32_t GradientSlot = Renderer->GetTextureSlot(GradientTexture);

    // Prove UpdateTexture works: paint a blue patch into the middle of the
    // checker (visible inside every checker quad below).
    {
        std::vector<std::uint8_t> Patch(16 * 16 * 4);
        for (int Index = 0; Index < 16 * 16; ++Index)
        {
            Patch[Index * 4 + 0] = 40;
            Patch[Index * 4 + 1] = 120;
            Patch[Index * 4 + 2] = 230;
            Patch[Index * 4 + 3] = 255;
        }
        Renderer->UpdateTexture(CheckerTexture, 24, 24, 16, 16, Patch.data());
    }

    const Color Background{24, 24, 28};
    const Color Label{150, 150, 160};
    const Color Outline{110, 110, 120};

    DrawList DrawList;

    auto SmokeStart = std::chrono::steady_clock::now();
    auto SecondStart = SmokeStart;
    std::uint64_t SecondFrames = 0;
    int Fps = 0;

    auto IsRunning = [&]() -> bool
    {
#if defined(IMMEDIATE_GLFW_WINDOW)
        if (GlfwWindow)
            return GlfwWindow->IsRunning();
#endif
        return Win32Window ? Win32Window->IsRunning() : false;
    };
    auto PumpAll = [&]()
    {
#if defined(IMMEDIATE_GLFW_WINDOW)
        if (GlfwWindow)
        {
            GlfwWindow->PumpAllMessages();
            return;
        }
#endif
        if (Win32Window)
            Win32Window->PumpAllMessages();
    };
    auto QuerySize = [&]() -> std::pair<std::uint32_t, std::uint32_t>
    {
#if defined(IMMEDIATE_GLFW_WINDOW)
        if (GlfwWindow)
            return {GlfwWindow->GetWidth(), GlfwWindow->GetHeight()};
#endif
        if (Win32Window)
            return {Win32Window->GetWidth(), Win32Window->GetHeight()};
        return {0, 0};
    };

    while (IsRunning())
    {
        PumpAll();

        const auto [WindowWidth, WindowHeight] = QuerySize();
        Renderer->QueueResize(WindowWidth, WindowHeight);

        DrawList.Clear();
        Renderer->PrepareDrawList(DrawList);

        const auto Now = std::chrono::steady_clock::now();
        const float Time = static_cast<float>(std::chrono::duration<double>(Now - SmokeStart).count());
        SecondFrames++;
        const double Elapsed = std::chrono::duration<double>(Now - SecondStart).count();
        if (Elapsed >= 1.0)
        {
            Fps = static_cast<int>(SecondFrames / Elapsed);
            SecondFrames = 0;
            SecondStart = Now;
        }

        const float SurfaceWidth = static_cast<float>(Renderer->GetWidth());
        const float SurfaceHeight = static_cast<float>(Renderer->GetHeight());

        // Solid background (also exercises a full-surface quad).
        DrawList.AddSolidQuad({0.f, 0.f, SurfaceWidth, SurfaceHeight}, Background);

        // AddText positions are line-box tops; these Y values are baselines.
        auto LabelAt = [&](float X, float Y, std::string_view Text, Color Color) {
            if (BodyFont)
                DrawList.AddText(*BodyFont, {X, Y - static_cast<float>(BodyFont->GetAscender())}, Text, Color);
        };

        // ---- Title + FPS ----
        if (TitleFont)
            DrawList.AddText(*TitleFont, {24.f, 44.f - static_cast<float>(TitleFont->GetAscender())},
                             "Immediate-Renderer — shape gallery", {240, 240, 245});
        LabelAt(SurfaceWidth - 150.f, 44.f, "FPS: " + std::to_string(Fps), Label);

        // ---- Solid quads ----
        LabelAt(24.f, 84.f, "SolidQuads", Label);
        {
            const Color Colors[] = {
                {230, 70, 70}, {80, 200, 110}, {80, 130, 230}, {235, 200, 70},
                {70, 200, 210}, {210, 90, 200}, {240, 240, 240},
            };
            for (std::size_t Index = 0; Index < 7; ++Index)
            {
                const float X = 24.f + static_cast<float>(Index) * 60.f;
                DrawList.AddSolidQuad({X, 96.f, 48.f, 48.f}, Colors[Index]);
            }
            // Degenerate: zero/negative sizes must draw nothing (no crash).
            DrawList.AddSolidQuad({470.f, 96.f, 0.f, 48.f}, {255, 0, 0});
            DrawList.AddSolidQuad({470.f, 96.f, 48.f, -48.f}, {255, 0, 0});

            // Alpha-blended overlapping pair.
            DrawList.AddSolidQuad({540.f, 96.f, 64.f, 64.f}, {230, 70, 70, 160});
            DrawList.AddSolidQuad({572.f, 128.f, 64.f, 64.f}, {80, 130, 230, 160});
            LabelAt(540.f, 212.f, "alpha blend (a=160)", Label);
        }

        // ---- Rounded rects ----
        LabelAt(24.f, 212.f, "RoundedRects", Label);
        {
            const float Y = 224.f;
            const float H = 56.f;
            const Color Fill{120, 170, 240};
            struct Spec
            {
                float Radius;
                float Width;
                std::string_view Name;
            };
            const Spec Specs[] = {
                {0.f, 80.f, "r=0"},
                {8.f, 80.f, "r=8"},
                {20.f, 80.f, "r=20"},
                {28.f, 80.f, "r=28 cap"},
                {40.f, 80.f, "r=40 clamp"},
                {28.f, 56.f, "circle"},
            };
            float X = 24.f;
            for (const Spec& Spec : Specs)
            {
                DrawList.AddRoundedRect({X, Y, Spec.Width, H}, Spec.Radius, Fill);
                LabelAt(X, Y + H + 20.f, Spec.Name, Label);
                X += Spec.Width + 36.f;
            }
        }

        // ---- Lines ----
        LabelAt(24.f, 320.f, "Lines", Label);
        {
            // Horizontal, thickness 1..16.
            const float Ys[] = {336.f, 346.f, 360.f, 378.f, 400.f};
            const float Ts[] = {1.f, 2.f, 4.f, 8.f, 16.f};
            const Color LineColors[] = {
                {235, 235, 240}, {235, 235, 240}, {90, 210, 120}, {235, 200, 70}, {240, 140, 60},
            };
            for (std::size_t Index = 0; Index < 5; ++Index)
                DrawList.AddLine({24.f, Ys[Index]}, {330.f, Ys[Index]}, Ts[Index], LineColors[Index]);
            LabelAt(24.f, 432.f, "t = 1, 2, 4, 8, 16", Label);

            // Vertical.
            const float Xs[] = {360.f, 374.f, 392.f};
            const float Vs[] = {2.f, 4.f, 8.f};
            for (std::size_t Index = 0; Index < 3; ++Index)
                DrawList.AddLine({Xs[Index], 336.f}, {Xs[Index], 410.f}, Vs[Index], {70, 200, 210});

            // Diagonals in a box.
            DrawList.AddLine({430.f, 336.f}, {560.f, 410.f}, 2.f, {210, 90, 200});
            DrawList.AddLine({560.f, 336.f}, {430.f, 410.f}, 2.f, {210, 90, 200});

            // Zero-length line: a thickness-sized square.
            DrawList.AddLine({600.f, 373.f}, {600.f, 373.f}, 12.f, {230, 70, 70});

            // Starburst (slowly rotating, proves per-frame geometry updates).
            constexpr float PI = 3.14159265358979323846f;
            const Vector2 Center{690.f, 373.f};
            for (int Index = 0; Index < 16; ++Index)
            {
                const float Angle = Time * 0.3f + Index * (PI / 8.f);
                const Vector2 End = Center + Vector2{std::cos(Angle), std::sin(Angle)} * 44.f;
                DrawList.AddLine(Center, End, 2.f, {235, 235, 240});
            }
            DrawList.AddLine(Center, Center, 10.f, {235, 200, 70});
            LabelAt(620.f, 432.f, "dot / starburst", Label);
        }

        // ---- Textured quads ----
        LabelAt(24.f, 460.f, "TexturedQuads (blue patch = UpdateTexture)", Label);
        {
            const float Y = 472.f;
            const float S = 96.f;
            if (CheckerTexture.IsValid())
            {
                // Full UV, no tint.
                DrawList.AddTexturedQuad({24.f, Y, S, S}, CheckerSlot, {0.f, 0.f}, {1.f, 1.f}, {255, 255, 255});
                // Full UV, red tint.
                DrawList.AddTexturedQuad({136.f, Y, S, S}, CheckerSlot, {0.f, 0.f}, {1.f, 1.f}, {255, 90, 90});
                // Top-left quarter of the texture, stretched: 4x4 cells.
                DrawList.AddTexturedQuad({248.f, Y, S, S}, CheckerSlot, {0.f, 0.f}, {0.5f, 0.5f}, {255, 255, 255});
            }
            if (GradientTexture.IsValid())
            {
                DrawList.AddTexturedQuad({360.f, Y, S, S}, GradientSlot, {0.f, 0.f}, {1.f, 1.f}, {255, 255, 255});
                DrawList.AddTexturedQuad({472.f, Y, S, S}, GradientSlot, {0.f, 0.f}, {1.f, 1.f}, {120, 255, 160});
            }
            LabelAt(24.f, Y + S + 20.f, "checker", Label);
            LabelAt(136.f, Y + S + 20.f, "checker x red", Label);
            LabelAt(248.f, Y + S + 20.f, "checker 1/4 UV", Label);
            LabelAt(360.f, Y + S + 20.f, "gradient", Label);
            LabelAt(472.f, Y + S + 20.f, "gradient x tint", Label);
        }

        // ---- Clipping ----
        LabelAt(24.f, 624.f, "Clip (nested PushClip/PopClip; red+orange markers must stay invisible)", Label);
        {
            const Rect ClipA{24.f, 636.f, 240.f, 148.f};
            const Rect ClipB{72.f, 664.f, 140.f, 92.f};

            auto OutlineRect = [&](const Rect& R) {
                DrawList.AddSolidQuad({R.X, R.Y, R.Width, 1.f}, Outline);
                DrawList.AddSolidQuad({R.X, R.Y + R.Height - 1.f, R.Width, 1.f}, Outline);
                DrawList.AddSolidQuad({R.X, R.Y, 1.f, R.Height}, Outline);
                DrawList.AddSolidQuad({R.X + R.Width - 1.f, R.Y, 1.f, R.Height}, Outline);
            };
            OutlineRect(ClipA);
            OutlineRect(ClipB);

            DrawList.PushClip(ClipA);
            // Content overflowing ClipA on all sides.
            DrawList.AddRoundedRect({64.f, 616.f, 220.f, 140.f}, 28.f, {80, 130, 230, 180});
            DrawList.AddLine({0.f, 768.f}, {320.f, 628.f}, 5.f, {90, 210, 120});
            if (BodyFont)
                DrawList.AddText(*BodyFont, {40.f, 758.f}, "clipped text", {240, 240, 245});
            // Marker fully outside ClipA: must be invisible.
            DrawList.AddSolidQuad({270.f, 668.f, 16.f, 16.f}, {230, 70, 70});

            DrawList.PushClip(ClipB);
            // Green quad overflowing ClipB: visible only inside A intersect B.
            DrawList.AddSolidQuad({110.f, 644.f, 120.f, 130.f}, {90, 210, 120, 170});
            // Marker inside ClipA but outside ClipB: must be invisible.
            DrawList.AddSolidQuad({200.f, 648.f, 16.f, 16.f}, {240, 140, 60});
            DrawList.PopClip();

            DrawList.PopClip();
        }

        // ---- Text ----
        LabelAt(24.f, 812.f, "Text", Label);
        if (BodyFont)
        {
            LabelAt(24.f, 836.f, "The quick brown fox jumps", {240, 240, 245});
            LabelAt(320.f, 836.f, "Café — 123 — €4,50 — üñçödé", {200, 220, 255});
            LabelAt(640.f, 836.f, "UTF-8 multi-byte + symbols", {150, 150, 160});
        }

        Renderer->DrawFrame(DrawList, Background, false);

        if (Smoke && std::chrono::duration<double>(Now - SmokeStart).count() > 0.5)
        {
            const std::string PreviewPath = "screenshot.bmp";
            if (WriteBmp(PreviewPath, ScreenshotWindow))
                std::cout << "Preview saved to " << PreviewPath << std::endl;
            else
                std::cout << "Failed to save screenshot" << std::endl;
            return 0;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    return 0;
}