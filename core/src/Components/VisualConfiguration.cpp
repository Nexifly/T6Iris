#include "StdInclude.hpp"
#include "VisualConfiguration.hpp"
#include "VisualsLogic.hpp"

#include <charconv>

namespace IWXMVM::Components
{
    namespace
    {
        constexpr std::string_view SPACE = " \t\r\v\f";
        constexpr std::size_t MAX_PRESET_BYTES = 128 * 1024;

        std::string_view Field(std::string_view& input)
        {
            const auto start = input.find_first_not_of(SPACE);
            if (start == input.npos)
            {
                input = {};
                return {};
            }
            input.remove_prefix(start);
            const auto end = input.find_first_of(SPACE);
            const auto result = input.substr(0, end);
            input.remove_prefix(end == input.npos ? input.size() : end);
            return result;
        }

        // Presets use the game's decimal notation, independent of the editor's locale.
        bool PresetNumber(std::string_view token, float& value)
        {
            if (token.size() > 1 && token.starts_with('"') && token.ends_with('"'))
                token = token.substr(1, token.size() - 2);
            if (token.starts_with('+'))
            {
                token.remove_prefix(1);
                if (token.starts_with('-'))
                    return false;
            }
            if (token.empty())
                return false;
            const auto end = token.data() + token.size();
            const auto converted = std::from_chars(token.data(), end, value, std::chars_format::general);
            return converted.ec == std::errc{} && converted.ptr == end && std::isfinite(value);
        }

        enum class PresetLine { Ignored, Applied, Invalid };

        PresetLine ReadStatement(std::string_view statement, VisualConfiguration::Settings& draft)
        {
            const auto lower = [](std::string_view token) {
                std::string result;
                for (const char ch : token)
                {
                    if (ch == '"') continue;
                    result += ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
                }
                return result;
            };
            auto name = lower(Field(statement));
            if (name == "set" || name == "seta" || name == "sets" || name == "setu")
                name = lower(Field(statement));
            const auto entry = VisualsLogic::FindSetting(name);
            if (!entry)
                return PresetLine::Ignored;

            // A legacy quote can wrap a whole RGB/vector value. Native files need no quotes.
            // Remove only the two outside quotes, never join pieces of a malformed number.
            const auto first = statement.find_first_not_of(SPACE);
            if (first == statement.npos)
                return PresetLine::Invalid;
            const auto last = statement.find_last_not_of(SPACE);
            statement = statement.substr(first, last - first + 1);
            if (statement.starts_with('"') && statement.ends_with('"') &&
                std::ranges::count(statement, '"') == 2)
                statement = statement.substr(1, statement.size() - 2);
            std::array<float, 4> values{};
            for (std::size_t i = 0; i < entry->valueCount; ++i)
            {
                auto field = Field(statement);
                if (field.empty() && entry->kind == VisualsLogic::Kind::Color && i == 3)
                    break;  // older game presets sometimes omit the unused alpha
                if (!PresetNumber(field, values[i]))
                    return PresetLine::Invalid;
            }
            if (!Field(statement).empty())
                return PresetLine::Invalid;
            entry->read(draft, values.data());
            return PresetLine::Applied;
        }
    }

    bool VisualConfiguration::Load(std::filesystem::path file, VisualConfiguration::Settings& visuals)
    {
        // Small local file only. Parse into a draft so a late bad line cannot partly
        // overwrite the editor state or make the Look panel show a false successful load.
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        if (error || size == 0 || size > MAX_PRESET_BYTES)
        {
            LOG_ERROR("Look preset is missing, empty or too large: {}", file.string());
            return false;
        }
        std::ifstream in(file, std::ios::binary);
        std::string content(static_cast<std::size_t>(size), '\0');
        if (!in.read(content.data(), static_cast<std::streamsize>(size)) ||
            in.peek() != std::char_traits<char>::eof() || in.bad() || content.find('\0') != content.npos)
        {
            LOG_ERROR("Could not read a text Look preset: {}", file.string());
            return false;
        }

        auto draft = visuals;
        bool applied = false;
        std::string_view text = content;
        if (text.starts_with("\xef\xbb\xbf"))
            text.remove_prefix(3);
        for (std::size_t lineNumber = 1; !text.empty(); ++lineNumber)
        {
            const auto newline = text.find('\n');
            auto line = text.substr(0, newline);
            text.remove_prefix(newline == text.npos ? text.size() : newline + 1);

            // Each line can contain multiple legacy commands separated by ';', then a
            // '//'-comment. Semicolons and slash pairs inside a quoted value are not delimiters.
            bool quoted = false;
            std::size_t start = 0;
            const auto apply = [&](std::string_view statement) {
                switch (ReadStatement(statement, draft))
                {
                    case PresetLine::Applied: applied = true; break;
                    case PresetLine::Ignored: break;
                    case PresetLine::Invalid:
                        LOG_ERROR("Invalid Look preset value on line {}: {}", lineNumber, file.string());
                        return false;
                }
                return true;
            };
            for (std::size_t i = 0; i < line.size(); ++i)
            {
                if (line[i] == '"')
                    quoted = !quoted;
                if (quoted)
                    continue;
                if (line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/')
                {
                    line = line.substr(0, i);
                    break;
                }
                if (line[i] == ';')
                {
                    if (!apply(line.substr(start, i - start)))
                        return false;
                    start = i + 1;
                }
            }
            if (!apply(line.substr(start)))
                return false;
        }

        if (!applied)
        {
            LOG_ERROR("No Look settings found in: {}", file.string());
            return false;
        }
        visuals = draft;
        return true;
    }


    bool VisualConfiguration::Save(std::filesystem::path file, const VisualConfiguration::Settings& settings)
    {
        std::ofstream out(file);
        if (!out.is_open())
        {
            LOG_ERROR("Failed to save config file: {}", file.string());
            return false;
        }

        for (const auto& entry : VisualsLogic::GetSettings())
        {
            std::array<float, 4> values{};
            entry.write(settings, values.data());

            out << entry.dvar;
            for (std::size_t i = 0; i < entry.valueCount; i++)
                out << " " << values[i];
            out << "\n";
        }

        out.close();
        if (!out)
        {
            LOG_ERROR("Failed to finish saving config file: {}", file.string());
            return false;
        }
        return true;
    }
}
