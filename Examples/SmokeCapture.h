#pragma once

// Smoke-test screenshot helper: writes an uncompressed 24-bit BMP of a
// window's client area. Uses PrintWindow(PW_RENDERFULLCONTENT) so the capture
// works even when the window is occluded or behind other windows (it renders
// the window's own composited content, including hardware-accelerated D3D
// frames). Windows-only; include from example code behind an #ifdef.

#include <windows.h>

#include <cstdint>
#include <fstream>
#include <string>

namespace smoke
{
    inline bool WriteBmp(const std::string& Path, HWND Window)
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
} // namespace smoke