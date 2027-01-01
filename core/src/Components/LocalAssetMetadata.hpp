#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>
#include <map>
#include <string>
#include <utility>

namespace IWXMVM::Components::LocalAssetMetadata
{
    enum class Status { Ready, Missing, Unchecked };
    class Probe
    {
    public:
        // Check prefixes before the leaf. Never follow a symlink/mount/remote directory,
        // open file contents, enumerate a folder, or probe a Windows device/alternate stream.
        Status File(const std::filesystem::path& path)
        {
            auto prefix = path.root_path();
            const auto root = prefix.native();
            if (!path.is_absolute() || root.size() != 3 || root[1] != L':' ||
                (root[2] != L'\\' && root[2] != L'/') ||
                !((root[0] >= L'A' && root[0] <= L'Z') || (root[0] >= L'a' && root[0] <= L'z')))
                return Status::Unchecked;
            const auto [volume, freshVolume] = drives.try_emplace(prefix);
            if (freshVolume)
                volume->second = GetDriveTypeW(prefix.c_str());
            if (const auto drive = volume->second; drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE &&
                drive != DRIVE_CDROM && drive != DRIVE_RAMDISK)
                return Status::Unchecked;
            unsigned depth = 0;
            DWORD last = FILE_ATTRIBUTE_DIRECTORY;
            for (const auto& component : path.relative_path())
            {
                if (const auto& leaf = component.native(); ++depth > 32 || leaf.empty() || leaf.size() > 255 ||
                    leaf == L"." || leaf == L".." || leaf.find_first_of(L":\r\n") != leaf.npos ||
                    leaf.find(L'\0') != leaf.npos)
                    return Status::Unchecked;
                prefix /= component;
                auto item = entries.find(prefix);
                if (item == entries.end())
                {
                    if (entries.size() >= MetadataBudget)
                        return Status::Unchecked;
                    const DWORD attributes = GetFileAttributesW(prefix.c_str());
                    const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
                    item = entries.emplace(prefix, std::pair{attributes, error}).first;
                }
                const auto [attributes, error] = item->second;
                if (attributes == INVALID_FILE_ATTRIBUTES)
                    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Status::Missing
                                                                                        : Status::Unchecked;
                if (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_OFFLINE))
                    return Status::Unchecked;
                last = attributes;
            }
            return depth && !(last & FILE_ATTRIBUTE_DIRECTORY) ? Status::Ready : Status::Unchecked;
        }

    private:
        static constexpr unsigned MetadataBudget = 2048;
        std::map<std::filesystem::path, unsigned> drives;
        std::map<std::filesystem::path, std::pair<DWORD, DWORD>> entries;
    };
}
