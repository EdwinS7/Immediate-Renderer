// Emscripten / WebGL smoke test.
//
// Builds a fixed scene (solid quads, an alpha-blended pair, a line, a textured
// quad and a clipped region), draws it through the WebGL backend, then reads
// key pixels back with glReadPixels and reports PASS/FAIL per check. Results go
// to stdout (console) and document.title so a headless-browser run can capture
// them. The scene keeps rendering so a screenshot can be captured too.
//
// Build under Emscripten with BACKEND_WEBGL=ON (see CMakeLists.txt).

#include "ImmediateRenderer/ImmediateRenderer.h"
#include "ImmediateRenderer/Backends/WebGL.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl31.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace Immediate;

namespace
{
    constexpr std::uint32_t SurfaceWidth = 1280;
    constexpr std::uint32_t SurfaceHeight = 900;

    Renderer* GRenderer = nullptr;
    std::uint32_t GCheckerSlot = 0;
    bool GCheckerValid = false;
    bool GChecksDone = false;
    std::uint64_t GFrame = 0;

    // 64x64 checker with 8x8 cells; the top-left cell is light.
    std::vector<std::uint8_t> MakeChecker(std::uint32_t Size, std::uint32_t Cells)
    {
        std::vector<std::uint8_t> Pixels(static_cast<std::size_t>(Size) * Size * 4);
        const float CellSize = static_cast<float>(Size) / static_cast<float>(Cells);
        for (std::uint32_t Y = 0; Y < Size; ++Y)
        {
            for (std::uint32_t X = 0; X < Size; ++X)
            {
                const bool Light = ((static_cast<int>(X / CellSize) + static_cast<int>(Y / CellSize)) % 2) == 0;
                const std::uint8_t V = Light ? 245 : 60;
                std::uint8_t* P = &Pixels[(static_cast<std::size_t>(Y) * Size + X) * 4];
                P[0] = V;
                P[1] = V;
                P[2] = V;
                P[3] = 255;
            }
        }
        return Pixels;
    }

    void BuildScene(DrawList& List)
    {
        const Color Background{24, 24, 28};
        List.AddSolidQuad({0.f, 0.f, static_cast<float>(SurfaceWidth), static_cast<float>(SurfaceHeight)}, Background);

        // Solid quads.
        List.AddSolidQuad({100.f, 100.f, 80.f, 80.f}, {230, 70, 70}); // probe (140,140)
        List.AddSolidQuad({220.f, 100.f, 80.f, 80.f}, {80, 200, 110}); // probe (260,140)

        // Alpha-blended overlapping pair; overlap ~ (372..404, 132..164).
        List.AddSolidQuad({340.f, 100.f, 64.f, 64.f}, {230, 70, 70, 160});
        List.AddSolidQuad({372.f, 132.f, 64.f, 64.f}, {80, 130, 230, 160});

        // Line.
        List.AddLine({100.f, 260.f}, {400.f, 260.f}, 4.f, {235, 235, 240}); // probe (250,260)

        // Textured quad (checker); its top-left cell is light.
        if (GCheckerValid)
            List.AddTexturedQuad({100.f, 320.f, 96.f, 96.f}, GCheckerSlot, {0.f, 0.f}, {1.f, 1.f}, {255, 255, 255});

        // Clipping: only the blue quad inside the clip rect should be visible.
        List.PushClip({600.f, 100.f, 200.f, 150.f});
        List.AddSolidQuad({620.f, 120.f, 160.f, 110.f}, {80, 130, 230}); // inside  -> probe (700,175)
        List.AddSolidQuad({560.f, 120.f, 20.f, 20.f}, {230, 70, 70});    // outside -> probe (570,130)
        List.PopClip();
    }

    // Reads one pixel given top-left coordinates; glReadPixels is bottom-left.
    void ReadTopLeft(std::uint32_t X, std::uint32_t Y, std::uint8_t R[3])
    {
        const std::int32_t GlY = static_cast<std::int32_t>(SurfaceHeight) - 1 - static_cast<std::int32_t>(Y);
        std::uint8_t Pixel[4] = {0, 0, 0, 0};
        glReadPixels(static_cast<GLint>(X), static_cast<GLint>(GlY), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, Pixel);
        R[0] = Pixel[0];
        R[1] = Pixel[1];
        R[2] = Pixel[2];
    }

    bool Near(std::uint8_t A, std::uint8_t E, int Tolerance = 24)
    {
        const int Diff = static_cast<int>(A) - static_cast<int>(E);
        return Diff >= -Tolerance && Diff <= Tolerance;
    }

    void RunChecks()
    {
        struct Check
        {
            const char* Name;
            bool Ok;
        };
        std::vector<Check> Results;

        std::uint8_t R[3];
        auto CheckColor = [&](const char* Name, std::uint32_t X, std::uint32_t Y, std::uint8_t ER, std::uint8_t EG,
                              std::uint8_t EB, int Tolerance = 24) {
            ReadTopLeft(X, Y, R);
            const bool Ok = Near(R[0], ER, Tolerance) && Near(R[1], EG, Tolerance) && Near(R[2], EB, Tolerance);
            Results.push_back({Name, Ok});
            std::printf("  %-22s (%4u,%4u) got(%3u,%3u,%3u) want(%3u,%3u,%3u) %s\n", Name, X, Y, R[0], R[1], R[2],
                        ER, EG, EB, Ok ? "PASS" : "FAIL");
        };

        CheckColor("background", 50, 50, 24, 24, 28);
        CheckColor("solid red", 140, 140, 230, 70, 70);
        CheckColor("solid green", 260, 140, 80, 200, 110);

        // Alpha overlap: a blended colour, clearly not the background.
        ReadTopLeft(388, 148, R);
        const bool AlphaOk = R[0] > 90 && R[2] > 90;
        Results.push_back({"alpha overlap", AlphaOk});
        std::printf("  %-22s (%4u,%4u) got(%3u,%3u,%3u) %s\n", "alpha overlap", 388u, 148u, R[0], R[1], R[2],
                    AlphaOk ? "PASS" : "FAIL");

        CheckColor("line", 250, 260, 235, 235, 240);
        CheckColor("checker light", 106, 326, 245, 245, 245, 48);
        CheckColor("clip inside blue", 700, 175, 80, 130, 230);
        CheckColor("clip outside marker", 570, 130, 24, 24, 28);

        bool Overall = true;
        for (const Check& C : Results)
            Overall = Overall && C.Ok;
        std::printf("OVERALL=%s\n", Overall ? "PASS" : "FAIL");
        std::fflush(stdout);

        // Mirror the result into the DOM so a --dump-dom capture can read it.
        std::string Summary = "WEBGL_SMOKE OVERALL=" + std::string(Overall ? "PASS" : "FAIL") + " | ";
        for (const Check& C : Results)
            Summary += std::string(C.Name) + "=" + (C.Ok ? "PASS" : "FAIL") + " ";
        EM_ASM(document.title = UTF8ToString($0), Summary.c_str());
    }

    void Frame(void*)
    {
        GFrame++;
        DrawList List;
        GRenderer->PrepareDrawList(List);
        BuildScene(List);
        GRenderer->DrawFrame(List, {24, 24, 28}, false);

        if (!GChecksDone && GFrame >= 2)
        {
            GChecksDone = true;
            std::printf("webgl smoke: surface %ux%u after %llu frame(s)\n", GRenderer->GetWidth(),
                        GRenderer->GetHeight(), static_cast<unsigned long long>(GFrame));
            RunChecks();
        }
    }
} // namespace

int main()
{
    std::printf("webgl smoke: starting (emscripten)\n");
    std::fflush(stdout);

    // Keep the drawing buffer so glReadPixels returns the rendered frame.
    Immediate::WebGL::PreserveDrawingBuffer = true;

    auto Renderer = CreateRenderer(GraphicsApi::WebGL, {.Window = nullptr, .SampleCount = 1, .VSync = false});
    if (!Renderer)
    {
        std::printf("webgl smoke: FAILED to create renderer\n");
        std::fflush(stdout);
        EM_ASM(document.title = "WEBGL_SMOKE OVERALL=FAIL (no renderer)");
        return 1;
    }
    GRenderer = Renderer.get();

    const std::vector<std::uint8_t> Checker = MakeChecker(64, 8);
    const TextureHandle CheckerTexture = GRenderer->CreateTexture(64, 64, Checker.data());
    GCheckerValid = CheckerTexture.IsValid();
    GCheckerSlot = GRenderer->GetTextureSlot(CheckerTexture);

    // Exercise the UpdateTexture (WriteTexture) path: paint a blue patch.
    if (GCheckerValid)
    {
        std::vector<std::uint8_t> Patch(16 * 16 * 4, 0);
        for (int Index = 0; Index < 16 * 16; ++Index)
        {
            Patch[Index * 4 + 0] = 40;
            Patch[Index * 4 + 1] = 120;
            Patch[Index * 4 + 2] = 230;
            Patch[Index * 4 + 3] = 255;
        }
        GRenderer->UpdateTexture(CheckerTexture, 24, 24, 16, 16, Patch.data());
    }

    GRenderer->QueueResize(SurfaceWidth, SurfaceHeight);

    // 0 fps = drive the loop with requestAnimationFrame.
    emscripten_set_main_loop_arg(Frame, nullptr, 0, 1);
    return 0; // unreachable with simulate_infinite_loop
}