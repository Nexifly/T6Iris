#pragma once

#include "Utilities/AtomicJsonFile.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace IWXMVM::UI::ScoreboardImage
{
    struct Values
    {
        std::string home = "HOME";
        std::string away = "AWAY";
        int homeScore = 0;
        int awayScore = 0;
    };

    inline std::wstring Wide(std::string_view text)
    {
        if (text.empty())
            return {};
        const auto count = static_cast<int>(text.size());
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), count, nullptr, 0);
        if (!length)
            throw std::runtime_error("A team label contains invalid text.");
        std::wstring result(length, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), count, result.data(), length);
        return result;
    }

    inline bool IsScoreboard(const std::filesystem::path& image)
    {
        return image.filename().native().starts_with(L"Iris Scoreboard ") && image.extension() == L".bmp";
    }

    inline std::optional<Values> Read(const std::filesystem::path& image)
    {
        if (!IsScoreboard(image))
            return std::nullopt;
        auto metadata = image;
        metadata.replace_extension(L".json");
        try
        {
            std::ifstream input(metadata);
            const auto data = nlohmann::json::parse(input);
            return Values{data.at("home").get<std::string>(), data.at("away").get<std::string>(),
                          data.at("homeScore").get<int>(), data.at("awayScore").get<int>()};
        }
        catch (const std::exception&)
        {
            return std::nullopt;
        }
    }

    inline std::filesystem::path Write(const std::filesystem::path& film, const Values& values)
    {
        if (film.parent_path().empty())
            throw std::runtime_error("Open a saved film before placing a scoreboard.");
        const auto home = Wide(values.home);
        const auto away = Wide(values.away);
        constexpr int WIDTH = 1024;
        constexpr int HEIGHT = 448;
        constexpr DWORD IMAGE_SIZE = WIDTH * HEIGHT * 4;
        auto dir = film.parent_path() / "Iris Scoreboards" / film.stem();
        std::filesystem::create_directories(dir);
        static std::atomic_uint32_t counter;
        const auto revision = std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + "-" +
                              std::to_string(counter++);
        auto image = dir / ("Iris Scoreboard " + revision + ".bmp");

        struct Canvas
        {
            HDC dc = CreateCompatibleDC(nullptr);
            HBITMAP image{};
            HGDIOBJ previous{};
            ~Canvas()
            {
                if (previous) SelectObject(dc, previous);
                if (image) DeleteObject(image);
                if (dc) DeleteDC(dc);
            }
        } canvas;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = WIDTH;
        info.bmiHeader.biHeight = -HEIGHT;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        info.bmiHeader.biSizeImage = IMAGE_SIZE;
        void* pixels{};
        if (!canvas.dc || !(canvas.image = CreateDIBSection(canvas.dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0)))
            throw std::runtime_error("Windows could not create the scoreboard image.");
        canvas.previous = SelectObject(canvas.dc, canvas.image);

        const auto fill = [&](RECT rect, COLORREF color)
        {
            const auto brush = CreateSolidBrush(color);
            if (!brush)
                throw std::runtime_error("Windows could not draw the scoreboard background.");
            FillRect(canvas.dc, &rect, brush);
            DeleteObject(brush);
        };
        const auto label = [&](const std::wstring& text, RECT rect, int size, COLORREF color)
        {
            const auto font = CreateFontW(-size, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                          DEFAULT_PITCH, L"Arial");
            if (!font)
                throw std::runtime_error("Windows could not draw the scoreboard labels.");
            const auto previous = SelectObject(canvas.dc, font);
            SetTextColor(canvas.dc, color);
            DrawTextW(canvas.dc, text.c_str(), static_cast<int>(text.size()), &rect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SelectObject(canvas.dc, previous);
            DeleteObject(font);
        };
        SetBkMode(canvas.dc, TRANSPARENT);
        fill({0, 0, WIDTH, HEIGHT}, RGB(10, 16, 24));
        fill({18, 18, 504, 430}, RGB(18, 32, 48));
        fill({520, 18, 1006, 430}, RGB(48, 26, 24));
        fill({18, 18, 504, 26}, RGB(75, 174, 250));
        fill({520, 18, 1006, 26}, RGB(249, 114, 95));
        label(home, {34, 45, 488, 142}, 58, RGB(210, 228, 255));
        label(away, {536, 45, 990, 142}, 58, RGB(255, 218, 208));
        label(std::to_wstring(std::clamp(values.homeScore, 0, 999)), {34, 157, 488, 402}, 206, RGB(244, 248, 255));
        label(std::to_wstring(std::clamp(values.awayScore, 0, 999)), {536, 157, 990, 402}, 206, RGB(255, 246, 244));
        GdiFlush();
        auto* rgba = static_cast<DWORD*>(pixels);
        for (std::size_t i = 0; i < WIDTH * HEIGHT; ++i)
            rgba[i] |= 0xff000000u;

        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        file.bfSize = file.bfOffBits + IMAGE_SIZE;
        AtomicJsonFile::WriteStream(image, [&](std::ostream& out)
        {
            out.write(reinterpret_cast<const char*>(&file), sizeof(file));
            out.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
            out.write(static_cast<const char*>(pixels), IMAGE_SIZE);
        });
        auto metadata = image;
        metadata.replace_extension(L".json");
        try
        {
            AtomicJsonFile::Write(metadata, {{"home", values.home}, {"away", values.away},
                                           {"homeScore", values.homeScore}, {"awayScore", values.awayScore}});
        }
        catch (...)
        {
            std::error_code cleanup;
            std::filesystem::remove(image, cleanup);
            throw;
        }
        return image;
    }
}
