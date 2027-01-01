#pragma once
#include <string>
#include <string_view>

namespace IWXMVM::Types::PropNote
{
    inline constexpr std::size_t MAX_BYTES = 160;

    inline std::string Trim(std::string_view note)
    {
        auto length = note.find_first_of("\r\n\0", 0, 3);
        if (length == note.npos)
            length = note.size();
        if (length > MAX_BYTES)
        {
            length = MAX_BYTES;
            while (length > 0 && (static_cast<unsigned char>(note[length]) & 0xC0u) == 0x80u)
                --length;  // stay on a UTF-8 character boundary
        }
        return std::string(note.substr(0, length));
    }
}  // namespace IWXMVM::Types::PropNote
