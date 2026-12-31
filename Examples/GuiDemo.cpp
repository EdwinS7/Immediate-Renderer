// GUI demo: the immediate-mode window layer in action. Builds the same
// showcase as the retained renderer's example — every control, tabbed groups,
// lists, charts, popups, keybinds and the stats overlay — but the window
// draws itself into the DrawList each frame instead of holding a scene graph.
//
// Run without arguments for an interactive window (Esc or X closes).
// Run with --backend <api> to pick a graphics backend.

#include "ImmediateRenderer/ImmediateRenderer.h"
#include "ImmediateRenderer/Backends/Win32.h"
#include "SmokeCapture.h"

#ifdef IMMEDIATE_GUI
#include "ImmediateRenderer/GUI/Gui.h"
#endif

#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef IMMEDIATE_GUI
int main()
{
    std::cout << "The GUI isn't built in: configure with -DIMMEDIATE_GUI=ON" << std::endl;
    return 1;
}
#else

namespace
{
    using namespace Immediate;

    std::string FindFile(const std::vector<std::string>& Candidates)
    {
        for (const auto& Candidate : Candidates)
        {
            if (std::filesystem::exists(Candidate))
                return Candidate;
        }
        return {};
    }

    constexpr std::size_t SampleCount = 30;
    constexpr double SampleSeconds = 1.0;

    class Showcase
    {
    public:
        void Build(Gui::Window& Window)
        {
            BuildControls(Window.AddPage(Gui::WindowTab::Demo, "Elements", "Every control"));
            BuildCharts(Window.AddPage(Gui::WindowTab::Demo, "Graphs", "Charts and data"));

            for (const Gui::WindowTab Tab :
                 {Gui::WindowTab::Debug, Gui::WindowTab::Settings, Gui::WindowTab::Search})
            {
                Window.AddPage(Tab, "General", "Main options");
                Window.AddPage(Tab, "Skins", "Change looks");
            }
            Window.SetActiveTab(Gui::WindowTab::Demo);
        }

        void Update(std::uint64_t RenderedFrames)
        {
            HotkeyState->SetText(Hotkey->IsActive() ? "Key is on" : "Key is off");

            const auto Now = std::chrono::steady_clock::now();
            const double Elapsed = std::chrono::duration<double>(Now - LastSample).count();
            if (Elapsed < SampleSeconds)
                return;

            const auto Frames = static_cast<double>(RenderedFrames - LastFrames);
            LastSample = Now;
            LastFrames = RenderedFrames;

            Samples.erase(Samples.begin());
            Samples.push_back(static_cast<float>(Frames / Elapsed));
            FrameRate->SetValues({Samples}, false); // streaming data snaps
        }

    private:
        void BuildControls(Gui::Page& Page)
        {
            Page.SetColumns(3);

            Gui::Group& Toggles = Page.AddGroup("Checkboxes", 0);
            Toggles.AddCheckbox("Enabled", true);
            Toggles.AddCheckbox("Disabled");

            Gui::Checkbox& Tinted = Toggles.AddCheckbox("With a color", true);
            Tinted.AddColorPicker({150, 132, 222});

            Gui::Checkbox& Bound = Toggles.AddCheckbox("With a key", true);
            Hotkey = &Bound.AddKeybind('F', Gui::KeybindMode::Toggle);
            Bound.SetTooltip("Click the key box and press a key. Right-click it to choose how the key acts.");
            HotkeyState = &Toggles.AddLabel("Key is off");

            // cog settings stay out of the way until clicked
            Gui::Checkbox& Tuned = Toggles.AddCheckbox("With settings", true);
            Gui::ElementList& Tuning = Tuned.AddSettings();
            Tuning.AddSlider("Strength", 0.f, 100.f, 60.f, 1.f, "%");
            Tuning.AddCheckbox("Smooth edges", true).AddColorPicker({51, 140, 237});
            Tuning.AddDropdown("Falloff", {"Linear", "Soft", "Sharp"}, 1);
            Tuning.AddLabel("Peek").AddKeybind('H', Gui::KeybindMode::Hold);
            Toggles.AddSeparator();
            Gui::Label& Colors = Toggles.AddLabel("Two colors");
            Colors.AddColorPicker({0, 168, 136});
            Colors.AddColorPicker({231, 102, 36, 160});
            Toggles.AddLabel("Menu key").AddKeybind(Input::KeyInsert, Gui::KeybindMode::Press);

            Gui::Group& Sliders = Page.AddGroup("Sliders", 1);
            Gui::ElementList& SliderOptions = Sliders.AddSettings();
            SliderOptions.AddCheckbox("Snap to steps", true);
            SliderOptions.AddCheckbox("Show values", true);

            Sliders.AddSlider("Opacity", 0.f, 100.f, 77.f, 1.f, "%");
            Gui::Slider& Scale = Sliders.AddSlider("Scale", 0.5f, 2.f, 1.f, 0.1f, "x");
            Scale.OnChange = [this](float Value) { Progress->SetValue(Value * 0.4f); };

            Gui::ProgressBar& Bar = Sliders.AddProgressBar("Progress", 0.4f);
            Progress = &Bar;
            Gui::Slider& Driver = Sliders.AddSlider("Set progress", 0.f, 100.f, 40.f, 1.f, "%");
            Driver.OnChange = [this](float Value) { Progress->SetValue(Value * 0.01f); };

            Sliders.AddSlider("Glow", 0.f, 100.f, 35.f, 1.f, "%").AddColorPicker({226, 77, 139});

            Gui::Group& Choices = Page.AddGroup("Dropdowns", 1);
            Gui::Dropdown& Quality = Choices.AddDropdown("Quality", {"Low", "Medium", "High", "Ultra"}, 2);
            Quality.OnChange = [this](std::size_t Option) {
                Report(std::format("Quality: {}", Option == 0 ? "Low" : Option == 1 ? "Medium"
                                                                                    : Option == 2 ? "High" : "Ultra"));
            };

            Gui::Dropdown& Multi = Choices.AddMultiDropdown("Line style", {"Solid", "Dashed", "Dotted"}, {0, 2});
            Multi.OnChange = [this](std::size_t) { Report("Line style changed"); };

            Gui::Group& Logs = Page.AddGroup("Tabs", 2);
            Gui::ElementList& Screen = Logs.AddTab("Screen");
            Screen.AddCheckbox("Messages", true);
            Screen.AddCheckbox("Warnings", true);
            Screen.AddCheckbox("Hints");
            Gui::ElementList& Console = Logs.AddTab("Console");
            Console.AddCheckbox("Timestamps", true);
            Console.AddSlider("Lines kept", 10.f, 500.f, 200.f, 10.f);
            Console.AddDropdown("Level", {"Errors", "Warnings", "Everything"}, 1);
            Console.AddButton("Clear console").OnClick = [this] { Report("Console cleared"); };

            Gui::Group& Editor = Page.AddGroup("Profile", 0);
            Profiles = &Editor.AddList(
                "Saved profiles", {"Default", "Compact", "Streaming", "Night", "Presentation", "Testing", "Minimal"},
                5);
            Profiles->Select(0);
            ProfileName = &Editor.AddTextInput("Name", "My profile", "Type a name");
            Gui::Button& Save = Editor.AddButton("Save as new");
            Save.OnClick = [this] {
                const std::string Name = ProfileName->GetValue();
                if (Name.empty())
                    return Report("Type a name first");
                Profiles->AddItem(Name);
                Profiles->Select(Profiles->GetItems().size() - 1);
                Report("Profile saved");
            };
            Editor.AddButton("Delete selected").OnClick = [this] {
                if (const auto Selected = Profiles->GetSelected())
                {
                    Profiles->RemoveItem(*Selected);
                    Report("Profile deleted");
                }
            };
            Gui::Button& Extras = Editor.AddButton("Extras");
            Extras.AddColorPicker({210, 142, 5});
            Extras.AddKeybind(0, Gui::KeybindMode::Hold);
            Extras.OnClick = [this] { Report("Button clicked"); };
            LastEvent = &Editor.AddLabel("Ready");

            Profiles->OnChange = [this](std::size_t Index) { ProfileName->SetValue(Profiles->GetItems()[Index]); };
        }

        void BuildCharts(Gui::Page& Page)
        {
            const std::vector<std::string> Months = {"May", "Jun", "Jul", "Aug", "Sep", "Oct",
                                                     "Nov", "Dec", "Jan", "Feb", "Mar"};
            std::vector<Gui::ChartSeries> Departments = {
                {"Payroll", {26e3f, 74e3f, 123e3f, 84e3f, 98e3f, 136e3f, 78e3f, 131e3f, 120e3f, 174e3f, 101e3f}},
                {"Support", {9e3f, 40e3f, 50e3f, 50e3f, 43e3f, 83e3f, 116e3f, 77e3f, 77e3f, 94e3f, 60e3f}},
                {"Facilities", {13e3f, 37e3f, 62e3f, 42e3f, 49e3f, 68e3f, 39e3f, 65e3f, 60e3f, 87e3f, 51e3f}},
                {"Engineering", {4e3f, 20e3f, 25e3f, 25e3f, 22e3f, 41e3f, 58e3f, 39e3f, 38e3f, 47e3f, 30e3f}},
                {"IT", {12e3f, 15e3f, 11e3f, 49e3f, 21e3f, 38e3f, 31e3f, 17e3f, 18e3f, 19e3f, 12e3f}},
                {"Finance", {6e3f, 7e3f, 6e3f, 24e3f, 11e3f, 19e3f, 16e3f, 8e3f, 9e3f, 9e3f, 6e3f}}};

            Gui::LineChart& Costs =
                Page.AddLineChart("Operations cost by department (sample data)", Months, std::move(Departments));
            Costs.SetAxisTitles("Month", "Cost in USD");

            std::vector<std::string> Times;
            for (std::size_t Index = 0; Index < SampleCount; ++Index)
                Times.push_back(std::format("-{:.0f}s", static_cast<double>(SampleCount - 1 - Index) * SampleSeconds));
            Times.back() = "now";
            Samples.assign(SampleCount, 0.f);

            FrameRate = &Page.AddLineChart("Live frame rate", std::move(Times), {{"Frames per second", Samples}},
                                           Gui::Page::FullWidth, 100.f);
        }

        void Report(const std::string& Event)
        {
            LastEvent->SetText(Event);
        }

        Gui::Keybind* Hotkey = nullptr;
        Gui::Label* HotkeyState = nullptr;
        Gui::ProgressBar* Progress = nullptr;
        Gui::ListBox* Profiles = nullptr;
        Gui::TextInput* ProfileName = nullptr;
        Gui::Label* LastEvent = nullptr;
        Gui::LineChart* FrameRate = nullptr;
        std::vector<float> Samples;
        std::chrono::steady_clock::time_point LastSample = std::chrono::steady_clock::now();
        std::uint64_t LastFrames = 0;
    };
} // namespace

int main(int argc, char** argv)
{
    namespace win32 = Immediate::Win32;
    using namespace Immediate;

    GraphicsApi Api = GraphicsApi::DirectX11;
    bool ApiSpecified = false;
    bool Smoke = false;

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
    }

    win32::Window Win32Window(win32::ToWide("Immediate-Renderer — GUI demo"), 1280, 900);
    if (!Win32Window.GetHandle())
    {
        std::cout << "Window creation failed" << std::endl;
        return 1;
    }

    auto Renderer =
        CreateRenderer(Api, {.Window = static_cast<void*>(Win32Window.GetHandle()), .SampleCount = 1, .VSync = false});
    if (!Renderer)
    {
        std::cout << "Failed to create renderer" << (ApiSpecified ? " (requested backend not built in?)" : "")
                  << std::endl;
        return 1;
    }

    // Fonts: the same faces and sizes the retained renderer's example uses.
    const std::string SystemFont = FindFile({
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
    });
    const std::string SemiBold = FindFile({"C:\\Windows\\Fonts\\seguisb.ttf"});
    const std::string Lucide = FindFile({
        "lucide.ttf",
        "Thirdparty/Lucide/lucide.ttf",
        "..\\..\\Thirdparty\\Lucide\\lucide.ttf",
    });
    if (SystemFont.empty() || Lucide.empty())
    {
        std::cout << "Fonts not found (need a system font and lucide.ttf)" << std::endl;
        return 1;
    }

    auto Load = [&Renderer](const std::string& File, int Size, FontStyle Style) {
        return Font::Load(*Renderer, {File, Size, Style});
    };

    auto TitleFont = Load(SystemFont.empty() ? SemiBold : SystemFont, 14, FontStyle::Bold);
    auto DescriptionFont = Load(SystemFont, 12, FontStyle::Normal);
    auto HeadingFont = Load(SemiBold.empty() ? SystemFont : SemiBold, 12, FontStyle::Bold);
    auto TextFont = Load(SystemFont, 12, FontStyle::Normal);
    auto IconFont = Load(Lucide, 20, FontStyle::Normal);
    auto GlyphFont = Load(Lucide, 13, FontStyle::Bold);
    if (!TitleFont || !DescriptionFont || !HeadingFont || !TextFont || !IconFont || !GlyphFont)
    {
        std::cout << "Font loading failed" << std::endl;
        return 1;
    }

    const Gui::Fonts Typefaces{
        .Title = *TitleFont,
        .Description = *DescriptionFont,
        .Heading = *HeadingFont,
        .Text = *TextFont,
        .Icons = *IconFont,
        .Glyphs = *GlyphFont,
    };

    Gui::Context Interface(Typefaces);
    Showcase Demo;
    Demo.Build(Interface.AddWindow("Immediate-Renderer", {140.f, 90.f}, {780.f, 560.f},
                                   {static_cast<float>(Win32Window.GetWidth()),
                                    static_cast<float>(Win32Window.GetHeight())}));

    Gui::StatsOverlay Statistics(*TextFont, *IconFont);

    const Color Background{24, 24, 28};
    const auto Start = std::chrono::steady_clock::now();
    while (Win32Window.IsRunning())
    {
        if (!Win32Window.PumpMessage())
            break;

        if (Input::WasKeyPressed(Input::KeyEscape))
            break;

        const Vector2 Viewport{static_cast<float>(Win32Window.GetWidth()),
                               static_cast<float>(Win32Window.GetHeight())};
        Interface.Update(Viewport);
        win32::UpdateCursor();
        Input::EndFrame();

        Demo.Update(Renderer->GetRenderedFrameCount());

        DrawList DrawList;
        Renderer->PrepareDrawList(DrawList);
        Interface.Draw(DrawList);

        Gui::FrameStatistics Stats;
        Stats.RenderedFrames = Renderer->GetRenderedFrameCount();
        Statistics.Update(Stats, Viewport.X);
        Statistics.Draw(DrawList);

        Renderer->DrawFrame(DrawList, Background, false);

        // Smoke mode: let animations settle and the chart fill, then capture
        // and exit so the output can be verified pixel by pixel.
        if (Smoke && std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count() > 1.0)
        {
            if (smoke::WriteBmp("screenshot.bmp", Win32Window.GetHandle()))
                std::cout << "Preview saved to screenshot.bmp" << std::endl;
            else
                std::cout << "Failed to save screenshot" << std::endl;
            return 0;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    return 0;
}

#endif // IMMEDIATE_GUI