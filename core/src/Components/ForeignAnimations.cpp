#include "StdInclude.hpp"
#include "ForeignAnimations.hpp"

#include <cstring>

#include "Mod.hpp"
#include "Resources.hpp"
#include "Utilities/PathUtils.hpp"

#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <utility>
#include "nlohmann/json.hpp"

namespace IWXMVM::Components::ForeignAnimations
{
    namespace
    {
        constexpr const char* TOOL = "iwxanimpack.exe";
        constexpr const char* CHARACTER_TOOL = "T6iris-CharacterBuilder.exe";
        constexpr std::uintmax_t MAX_CHARACTER_PACK = 128u * 1024 * 1024;

        struct State
        {
            bool building = false;
            std::string progress;
            std::string result;
            bool failed = false;
        };
        std::mutex mutex;
        std::array<State, GAMES.size()> states;  // under mutex
        std::array<std::array<State, 3>, GAMES.size()> characterStates;
        std::array<std::filesystem::path, GAMES.size()> sourceFolders;
        bool characterBuilderRunning = false;
        std::optional<CharacterPart> requestedPart;
        std::filesystem::path activePart;
        bool partInstalling = false;
        bool partIndexRead = false;
        std::map<std::string, CharacterPart, std::less<>> modelParts;
        std::map<std::string, std::string, std::less<>> modelMaps;
        std::set<std::filesystem::path> attemptedParts;
        std::set<std::filesystem::path> loadedParts;
        std::array<std::array<bool, 3>, GAMES.size()> characterRestartRequired{};

        State& Of(Game game)
        {
            return states[static_cast<std::size_t>(game)];
        }

        State& CharacterState(Game game, CharacterGroup group)
        {
            return characterStates[static_cast<std::size_t>(game)][static_cast<std::size_t>(group)];
        }

        std::filesystem::path GameFolder()
        {
            return std::filesystem::path(PathUtils::GetCurrentGameDirectory());
        }

        // The tool, a file of the release beside the plugin (Plugins\T6iris\tools, or the iris folder's tools): the
        // plugin doesn't carry it inside itself or write it out, as a program that drops an executable and runs it
        // is what security software looks for; none where it isn't
        std::filesystem::path FindTool(const char* name = TOOL)
        {
            const std::array places = {GameFolder() / "Plugins" / "T6iris" / "tools" / name,
                                       PathUtils::GetModPath() / "tools" / name};
            std::error_code error;
            for (const auto& place : places)
            {
                if (std::filesystem::is_regular_file(place, error))
                    return place;
            }
            return {};
        }

        // Read common first. Black Ops also supplies actor clips from multiplayer and Zombies zones.
        std::vector<std::filesystem::path> AnimationZones(Game game, const std::filesystem::path& zones)
        {
            std::vector<std::filesystem::path> found;
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator(zones, error))
            {
                if (!entry.is_regular_file(error) || entry.path().extension() != ".ff")
                    continue;
                auto name = entry.path().stem().string();
                std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
                const bool multiplayer = name.starts_with("mp_") || name.ends_with("_mp");
                if ((game != Game::BO1 && multiplayer) || name.starts_with("localized_") || name.starts_with("ui") ||
                    name.starts_with("code_") || name.starts_with("patch") || name.starts_with("dlc") ||
                    name.ends_with("_load"))
                    continue;
                found.push_back(entry.path());
            }
            std::ranges::sort(found);
            const auto common = std::ranges::find_if(found, [](const auto& path) { return path.stem() == "common"; });
            if (common != found.end())
                std::rotate(found.begin(), common, common + 1);
            return found;
        }

        // Whether a zones' folder is the game's, by its common.ff: the games' zones start "IWff", then (after four
        // more characters) their version, 5 in Call of Duty 4, 276 or 277 in Modern Warfare 2 and 1 in Modern Warfare 3.
        // Another game's (2019's Modern Warfare has a common.ff too) isn't read at all
        bool IsGamesZones(Game game, const std::filesystem::path& zones)
        {
            std::ifstream file(zones / "common.ff", std::ios::binary);
            std::array<char, 12> header{};
            if (!file.read(header.data(), header.size()) || std::string_view(header.data(), 4) != "IWff")
                return false;
            std::uint32_t version = 0;
            std::memcpy(&version, header.data() + 8, 4);
            switch (game)
            {
                case Game::CoD4:
                    return version == 5;
                case Game::MW2:
                    return version == 276 || version == 277;
                case Game::MW3:
                    return version == 1;
                case Game::BO1:
                    return version == 473;
            }
            return false;
        }

        std::wstring Quoted(const std::filesystem::path& path)
        {
            auto value = path.wstring();
            const auto last = value.find_last_not_of(L'\\');
            value.append(last == std::wstring::npos ? value.size() : value.size() - last - 1, L'\\');
            return L"\"" + value + L"\"";
        }

        const char* CharacterGroupKey(CharacterGroup group)
        {
            switch (group)
            {
                case CharacterGroup::Campaign: return "campaign";
                case CharacterGroup::Multiplayer: return "multiplayer";
                case CharacterGroup::Zombies: return "zombies";
            }
            return "";
        }

        bool SupportsCharacters(Game game, CharacterGroup group)
        {
            return game == Game::BO1 || group == CharacterGroup::Multiplayer;
        }

        std::filesystem::path CharacterPackFile(Game game, CharacterGroup group)
        {
            std::string mode;
            if (game == Game::BO1 && group != CharacterGroup::Campaign)
                mode = group == CharacterGroup::Multiplayer ? "-mp" : "-zombies";
            return GameFolder() / "Plugins" / "T6iris" / "packs" /
                   std::format("T6iris-{}{}-characters.bin", GetKey(game), mode);
        }

        std::string BuilderProgress(const std::filesystem::path& path)
        {
            std::error_code error;
            if (std::filesystem::file_size(path, error) > 64 * 1024 || error)
                return {};
            std::ifstream stream(path, std::ios::binary);
            const auto status = nlohmann::json::parse(stream, nullptr, false);
            if (!status.is_object())
                return {};
            for (const auto* key : {"error", "message"})
                if (const auto entry = status.find(key); entry != status.end() && entry->is_string())
                {
                    const auto& message = entry->get_ref<const std::string&>();
                    if (!message.empty())
                        return message.substr(0, 512);
                }
            return {};
        }

        struct BuildFiles
        {
            std::filesystem::path folder;
            std::filesystem::path pack;
            std::filesystem::path progress;
            bool keep = false;
            ~BuildFiles()
            {
                std::error_code error;
                if (!keep)
                    std::filesystem::remove_all(folder, error);
            }
        };

        std::filesystem::path PartName(const std::filesystem::path& canonical, unsigned part)
        {
            return part == 1 ? canonical.filename()
                             : std::filesystem::path(std::format("{}.part{:02}.bin", canonical.stem().string(), part));
        }

        std::filesystem::path CharacterManifestName(const std::filesystem::path& canonical)
        {
            return std::filesystem::path(canonical.stem().string() + ".parts.json");
        }

        std::uint32_t CountPackModels(const std::filesystem::path& path)
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            if (error || size > MAX_CHARACTER_PACK)
                return 0;
            std::array<char, 8> magic{};
            std::uint32_t models = 0;
            std::ifstream stream(path, std::ios::binary);
            stream.read(magic.data(), magic.size());
            stream.read(reinterpret_cast<char*>(&models), sizeof(models));
            return stream && std::string_view(magic.data(), magic.size()) == "IRISXM01" ? models : 0;
        }

        std::optional<std::uint32_t> InstallCharacterPacks(const std::filesystem::path& destination, BuildFiles& files)
        {
            std::vector<std::filesystem::path> staged, existing;
            std::size_t backedUp = 0, installed = 0;
            std::uint32_t count = 0;
            bool gap = false;
            std::error_code error;
            for (unsigned part = 1; part <= 99; ++part)
            {
                const auto name = PartName(destination, part);
                if (std::filesystem::exists(destination.parent_path() / name))
                    existing.push_back(name);
                if (!std::filesystem::exists(files.folder / name))
                {
                    gap = true;
                    continue;
                }
                const auto models = CountPackModels(files.folder / name);
                if (gap || models == 0 || models > 1024)
                    return {};
                count += models;
                staged.push_back(name);
            }
            if (staged.empty())
                return {};
            const auto manifest = CharacterManifestName(destination);
            if (std::filesystem::exists(destination.parent_path() / manifest))
                existing.push_back(manifest);
            if (std::filesystem::exists(files.folder / manifest))
            {
                const auto size = std::filesystem::file_size(files.folder / manifest, error);
                if (error || size > 1024 * 1024)
                    return {};
                staged.push_back(manifest);
            }
            const auto backup = files.folder / "prior";
            std::filesystem::create_directory(backup);
            const auto rollback = [&] {
                bool recovered = true;
                for (const auto& name : std::span(staged).first(installed))
                    recovered = MoveFileExW((destination.parent_path() / name).c_str(), (files.folder / name).c_str(),
                                            MOVEFILE_WRITE_THROUGH) && recovered;
                for (const auto& name : std::span(existing).first(backedUp))
                    recovered = MoveFileExW((backup / name).c_str(), (destination.parent_path() / name).c_str(),
                                            MOVEFILE_WRITE_THROUGH) && recovered;
                files.keep = !recovered;
            };
            for (const auto& name : existing)
            {
                if (!MoveFileExW((destination.parent_path() / name).c_str(), (backup / name).c_str(),
                                 MOVEFILE_WRITE_THROUGH))
                {
                    rollback();
                    return {};
                }
                ++backedUp;
            }
            for (const auto& name : staged)
            {
                if (!MoveFileExW((files.folder / name).c_str(), (destination.parent_path() / name).c_str(),
                                 MOVEFILE_WRITE_THROUGH))
                {
                    rollback();
                    return {};
                }
                ++installed;
            }
            return count;
        }

        void FinishCharacters(Game game, CharacterGroup group, std::string result, bool failed)
        {
            if (failed)
                LOG_WARN("{} character builder: {}", GetName(game), result);
            else
                LOG_INFO("{} character builder: {}", GetName(game), result);
            std::lock_guard lock(mutex);
            auto& state = CharacterState(game, group);
            state = {.result = std::move(result), .failed = failed};
            characterBuilderRunning = false;
            if (!failed)
            {
                partIndexRead = false;
                modelParts.clear();
                modelMaps.clear();
                characterRestartRequired[static_cast<std::size_t>(game)][static_cast<std::size_t>(group)] = true;
            }
        }

        void RunCharacterBuilder(Game game, CharacterGroup group, const std::filesystem::path& tool,
                                 const std::filesystem::path& folder)
        {
            const auto destination = CharacterPackFile(game, group);
            std::filesystem::create_directories(destination.parent_path());
            const auto suffix = std::format(".{}.{}", GetCurrentProcessId(),
                                            std::chrono::steady_clock::now().time_since_epoch().count());
            const auto staging = destination.parent_path() / (".characters" + suffix);
            if (!std::filesystem::create_directory(staging))
                return FinishCharacters(game, group, "Couldn't create a staging folder.", true);
            BuildFiles files{staging, staging / destination.filename(), staging / "progress.json"};
            const auto donorName = "T6iris-mp-characters.bin";
            auto donor = destination.parent_path() / donorName;
            std::error_code error;
            if (!std::filesystem::is_regular_file(donor, error))
                donor = GameFolder() / donorName;
            if (!std::filesystem::is_regular_file(donor, error))
                return FinishCharacters(game, group, "Install the BO2 multiplayer character rig pack first.", true);
            auto command = Quoted(tool) + L" --game " + std::filesystem::path(GetKey(game)).wstring() +
                           L" --group " + std::filesystem::path(CharacterGroupKey(group)).wstring() +
                           L" --game-root " + Quoted(folder) + L" --donor " + Quoted(donor) +
                           L" --output " + Quoted(files.pack) + L" --progress " + Quoted(files.progress);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, FALSE,
                                CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, tool.parent_path().c_str(),
                                &startup, &process))
                return FinishCharacters(game, group, std::format("Couldn't start the character builder (Windows error {}).",
                                                                 GetLastError()), true);
            CloseHandle(process.hThread);
            DWORD wait = WAIT_TIMEOUT;
            while ((wait = WaitForSingleObject(process.hProcess, 500)) == WAIT_TIMEOUT)
            {
                auto progress = BuilderProgress(files.progress);
                if (!progress.empty())
                {
                    std::lock_guard lock(mutex);
                    CharacterState(game, group).progress = std::move(progress);
                }
            }
            DWORD exitCode = 1;
            const bool completed = wait == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &exitCode);
            CloseHandle(process.hProcess);
            if (!completed || exitCode != 0)
            {
                auto result = BuilderProgress(files.progress);
                if (result.empty())
                    result = std::format("Character builder exited with code {}.", exitCode);
                return FinishCharacters(game, group, std::move(result), true);
            }
            const auto models = InstallCharacterPacks(destination, files);
            if (!models)
                return FinishCharacters(game, group, files.keep ? std::format("Pack installation needs recovery from {}.",
                                                                             PathUtils::ToUtf8(staging))
                                                               : "Pack installation failed. The prior pack was kept.", true);
            FinishCharacters(game, group, std::format("Built {} characters. Restart BO2, then open a demo and go to Look > Character.",
                                                      *models), false);
        }

        void SetProgress(Game game, std::string progress)
        {
            std::lock_guard lock(mutex);
            Of(game).progress = std::move(progress);
        }

        void Finish(Game game, std::string result, bool failed)
        {
            if (failed)
                LOG_WARN("{}'s animations: {}", GetName(game), result);
            else
                LOG_INFO("{}'s animations: {}", GetName(game), result);
            std::lock_guard lock(mutex);
            auto& state = Of(game);
            state.building = false;
            state.progress.clear();
            state.result = std::move(result);
            state.failed = failed;
        }

        void Run(Game game, std::filesystem::path tool, std::filesystem::path zones)
        {
            auto files = AnimationZones(game, zones);
            if (files.empty())
                return Finish(game, std::format("no zones in {}", zones.string()), true);
            const auto pack = GetPackFile(game);
            auto building = pack;
            building += ".building";
            // (the zones in a list file: a command line of them all can be longer than Windows starts one with)
            auto list = pack;
            list += ".zones.txt";
            std::vector<std::string> crashedZones;
            std::string last;
            DWORD code = 1;
            std::error_code error;
            // The tool runs once; when it crashes on a zone (a zone it can't read: a mod's, a different version's) that
            // zone is left out and it runs again on the rest, so one bad zone doesn't leave the game with none.
            for (int attempt = 0;; ++attempt)
            {
                std::filesystem::remove(building, error);
                {
                    std::ofstream out(list, std::ios::trunc);
                    for (const auto& file : files)
                        out << file.string() << "\n";
                    if (!out)
                        return Finish(game, std::format("couldn't write {}", list.string()), true);
                }
                const std::wstring command = Quoted(tool) + L" " + Quoted(building) + L" " +
                                             std::filesystem::path(GetKey(game)).wstring() + L" \"@" + list.wstring() +
                                             L"\"";
                std::wstring commandLine = command;

                // (what it says read through a pipe: a line a zone, "<file>: <n> animations")
                SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
                HANDLE read = nullptr, write = nullptr;
                if (!CreatePipe(&read, &write, &inherit, 0))
                    return Finish(game, "couldn't start the tool (no pipe)", true);
                SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
                STARTUPINFOW startup{};
                startup.cb = sizeof(startup);
                startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
                startup.hStdOutput = write;
                startup.hStdError = write;
                startup.wShowWindow = SW_HIDE;
                PROCESS_INFORMATION process{};
                LOG_INFO("{}'s animations: {} zones of {}", GetName(game), files.size(), zones.string());
                const auto started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                                                    CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr,
                                                    &startup, &process);
                CloseHandle(write);
                if (!started)
                {
                    const auto failure = GetLastError();
                    CloseHandle(read);
                    std::filesystem::remove(list, error);
                    return Finish(game, std::format("couldn't start {} (error {})", tool.string(), failure), true);
                }
                LOG_INFO("{}'s animations: building {} from {} zones of {}", GetName(game), pack.string(), files.size(),
                         zones.string());
                std::string pending, reading;
                bool crashed = false;
                last.clear();
                std::size_t done = 0;
                std::array<char, 4096> buffer{};
                DWORD got = 0;
                while (ReadFile(read, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr) && got > 0)
                {
                    pending.append(buffer.data(), got);
                    for (auto end = pending.find('\n'); end != std::string::npos; end = pending.find('\n'))
                    {
                        auto line = pending.substr(0, end);
                        pending.erase(0, end + 1);
                        if (!line.empty() && line.back() == '\r')
                            line.pop_back();
                        if (line.ends_with(" animations"))
                        {
                            ++done;
                            const auto next = done < files.size() ? files[done].filename().string() : std::string();
                            SetProgress(game, next.empty() ? std::format("Writing the pack")
                                                           : std::format("Reading {} ({} of {})", next, done + 1,
                                                                         files.size()));
                        }
                        if (line.ends_with(": reading"))
                            reading = line.substr(0, line.size() - std::strlen(": reading"));
                        if (line.find("crashed: exception") != std::string::npos)
                            crashed = true;
                        if (!line.empty())
                        {
                            LOG_DEBUG("{}: {}", TOOL, line);
                            last = line;
                        }
                    }
                }
                CloseHandle(read);
                WaitForSingleObject(process.hProcess, INFINITE);
                code = 1;
                GetExitCodeProcess(process.hProcess, &code);
                CloseHandle(process.hProcess);
                CloseHandle(process.hThread);
                if (code == 0 && std::filesystem::is_regular_file(building, error))
                    break;
                // (a crash while it read a zone: that zone left out, the rest read again)
                const auto crashedAt = std::find_if(files.begin(), files.end(), [&](const auto& file) {
                    return !reading.empty() && file.string() == reading;
                });
                if (!crashed || crashedAt == files.end() || (game != Game::BO1 && attempt >= 12) || files.size() <= 1)
                    break;
                LOG_WARN("{}'s animations: the tool crashed reading {}: it's left out and the rest are read again",
                         GetName(game), reading);
                crashedZones.push_back(crashedAt->filename().string());
                files.erase(crashedAt);
            }
            std::filesystem::remove(list, error);
            if (code != 0 || !std::filesystem::is_regular_file(building, error))
            {
                std::filesystem::remove(building, error);
                return Finish(game,
                              std::format("no {} animations were found in {}{} (the tool ended with code {:#x})",
                                          GetName(game), zones.string(), last.empty() ? "" : " (" + last + ")",
                                          static_cast<unsigned long>(code)),
                              true);
            }
            if (!MoveFileExW(building.c_str(), pack.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                const auto failure = GetLastError();
                std::filesystem::remove(building, error);
                return Finish(game, std::format("couldn't replace {} (error {})", pack.string(), failure), true);
            }
            // (the tool's last line: "<n> animations written to ...")
            const auto count = last.substr(0, last.find(' '));
            std::string leftOut;
            for (const auto& zone : crashedZones)
                leftOut += (leftOut.empty() ? "" : ", ") + zone;
            Finish(game,
                   std::format("{} animations ready. They're in the animation browser from the next demo you open "
                               "(search {}){}",
                               count, GetKey(game),
                               leftOut.empty() ? std::string()
                                               : std::format(". The tool crashed reading {}, so {} left out",
                                                             leftOut, crashedZones.size() == 1 ? "it was" : "they were")),
                   false);
        }
    }  // namespace

    const char* GetName(Game game)
    {
        switch (game)
        {
            case Game::CoD4:
                return "Call of Duty 4";
            case Game::MW2:
                return "Modern Warfare 2";
            case Game::MW3:
                return "Modern Warfare 3";
            case Game::BO1:
                return "Black Ops";
        }
        return "";
    }

    const char* GetKey(Game game)
    {
        switch (game)
        {
            case Game::CoD4:
                return "cod4";
            case Game::MW2:
                return "mw2";
            case Game::MW3:
                return "mw3";
            case Game::BO1:
                return "bo1";
        }
        return "";
    }

    const char* GetFullName(Game game)
    {
        switch (game)
        {
            case Game::CoD4:
                return "Call of Duty 4: Modern Warfare (2007)";
            case Game::MW2:
                return "Modern Warfare 2 (2009)";
            case Game::MW3:
                return "Modern Warfare 3 (2011)";
            case Game::BO1:
                return "Call of Duty: Black Ops (2010)";
        }
        return "";
    }

    std::filesystem::path GetPackFile(Game game)
    {
        return GameFolder() / std::format("T6iris-{}-animations.bin", GetKey(game));
    }

    Status GetStatus(Game game)
    {
        Status status;
        std::error_code error;
        const auto pack = GetPackFile(game);
        status.built = std::filesystem::is_regular_file(pack, error);
        status.size = status.built ? std::filesystem::file_size(pack, error) : 0;
        std::lock_guard lock(mutex);
        const auto& state = Of(game);
        status.building = state.building;
        status.progress = state.progress;
        status.result = state.result;
        status.failed = state.failed;
        return status;
    }

    const char* GetCharacterGroupName(CharacterGroup group)
    {
        switch (group)
        {
            case CharacterGroup::Campaign: return "Campaign";
            case CharacterGroup::Multiplayer: return "Multiplayer";
            case CharacterGroup::Zombies: return "Zombies";
        }
        return "";
    }

    Status GetCharacterStatus(Game game, CharacterGroup group)
    {
        Status status;
        std::error_code error;
        auto pack = CharacterPackFile(game, group);
        if (!std::filesystem::is_regular_file(pack, error))
            pack = GameFolder() / pack.filename();
        const auto size = std::filesystem::file_size(pack, error);
        if (!error)
        {
            status.built = true;
            status.size = size;
        }
        std::lock_guard lock(mutex);
        const auto& state = CharacterState(game, group);
        status.building = state.building;
        status.progress = state.progress;
        status.result = state.result;
        status.failed = state.failed;
        return status;
    }

    std::filesystem::path GetSourceFolder(Game game)
    {
        std::lock_guard lock(mutex);
        return sourceFolders[static_cast<std::size_t>(game)];
    }

    bool SelectSourceFolder(Game game, const std::filesystem::path& folder)
    {
        const auto zones = FindZones(folder);
        const bool correct = zones && IsGamesZones(game, *zones);
        std::lock_guard lock(mutex);
        auto& state = Of(game);
        if (state.building || characterBuilderRunning)
            return false;
        state.failed = !correct;
        if (!correct)
        {
            state.result = std::format("Choose the installation folder for {} (containing its zone folder).", GetFullName(game));
            return false;
        }
        auto root = zones->parent_path().filename() == "zone" ? zones->parent_path().parent_path()
                                                              : zones->filename() == "zone" ? zones->parent_path() : folder;
        sourceFolders[static_cast<std::size_t>(game)] = std::move(root);
        state.result.clear();
        return true;
    }

    void BuildCharacters(Game game, CharacterGroup group)
    {
        if (!SupportsCharacters(game, group))
            return;
        const auto folder = GetSourceFolder(game);
        const auto tool = FindTool(CHARACTER_TOOL);
        {
            std::lock_guard lock(mutex);
            auto& state = CharacterState(game, group);
            if (characterBuilderRunning || partInstalling || requestedPart)
            {
                if (!state.building)
                    state = {.result = "Another character pack is building.", .failed = true};
                return;
            }
            if (folder.empty() || tool.empty())
            {
                state = {.result = folder.empty() ? "Choose the installed game's folder first."
                                                  : "Character builder is missing from Plugins\\T6iris\\tools.",
                         .failed = true};
                return;
            }
            state = {.building = true, .progress = "Starting character builder"};
            characterBuilderRunning = true;
        }
        try
        {
            std::thread([game, group, tool, folder] {
                try
                {
                    RunCharacterBuilder(game, group, tool, folder);
                }
                catch (const std::exception& error)
                {
                    FinishCharacters(game, group, error.what(), true);
                }
            }).detach();
        }
        catch (const std::exception& error)
        {
            FinishCharacters(game, group, error.what(), true);
        }
    }

    std::optional<CharacterPart> GetNextCharacterPart(Game game, CharacterGroup group)
    {
        std::lock_guard lock(mutex);
        if (characterRestartRequired[static_cast<std::size_t>(game)][static_cast<std::size_t>(group)])
            return {};
        const auto canonical = CharacterPackFile(game, group);
        for (unsigned number = 2; number <= 99; ++number)
        {
            const auto part = canonical.parent_path() / PartName(canonical, number);
            std::error_code error;
            if (!std::filesystem::is_regular_file(part, error))
                return {};
            if (!loadedParts.contains(part))
                return CharacterPart{game, group, part, number};
        }
        return {};
    }

    bool RequestCharacterPart(CharacterPart part)
    {
        if (!SupportsCharacters(part.game, part.group) || part.number < 1 || part.number > 99)
            return false;
        const auto canonical = CharacterPackFile(part.game, part.group);
        if (part.file != canonical.parent_path() / PartName(canonical, part.number))
            return false;
        std::lock_guard lock(mutex);
        if ((requestedPart && requestedPart->file == part.file) || activePart == part.file)
            return true;
        if (characterBuilderRunning || partInstalling || requestedPart || loadedParts.contains(part.file) ||
            characterRestartRequired[static_cast<std::size_t>(part.game)][static_cast<std::size_t>(part.group)])
            return false;
        CharacterState(part.game, part.group) = {.building = true, .progress = part.waitForPause ? "Waiting for a paused demo"
                                                                                                : "Restoring saved character"};
        requestedPart = std::move(part);
        return true;
    }

    std::optional<CharacterPart> TakeCharacterPart(bool paused)
    {
        std::lock_guard lock(mutex);
        if (characterBuilderRunning || partInstalling || !requestedPart || (requestedPart->waitForPause && !paused))
            return {};
        partInstalling = true;
        auto part = std::exchange(requestedPart, std::nullopt);
        attemptedParts.insert(part->file);
        activePart = part->file;
        return part;
    }

    void FinishCharacterPart(const CharacterPart& part, std::string result, bool loaded)
    {
        std::lock_guard lock(mutex);
        partInstalling = false;
        activePart.clear();
        if (loaded)
            loadedParts.insert(part.file);
        CharacterState(part.game, part.group) = {.result = std::move(result), .failed = !loaded};
    }

    static void ReadCharacterPartIndex()
    {
        if (partIndexRead)
            return;
        partIndexRead = true;
        for (const auto game : GAMES)
            for (const auto group : {CharacterGroup::Campaign, CharacterGroup::Multiplayer, CharacterGroup::Zombies})
            {
                if (!SupportsCharacters(game, group))
                    continue;
                const auto canonical = CharacterPackFile(game, group);
                const auto manifest = canonical.parent_path() / CharacterManifestName(canonical);
                std::error_code error;
                if (std::filesystem::file_size(manifest, error) > 1024 * 1024 || error)
                    continue;
                std::ifstream stream(manifest, std::ios::binary);
                const auto document = nlohmann::json::parse(stream, nullptr, false);
                if (const auto maps = document.find("mapsByModel");
                    maps != document.end() && maps->is_object() && maps->size() <= 4096)
                {
                    const auto prefix = std::format("iris_{}_", GetKey(game));
                    for (const auto& [model, mapNames] : maps->items())
                    {
                        if (model.size() > 255 || !model.starts_with(prefix) || !mapNames.is_array())
                            continue;
                        std::string note;
                        unsigned count = 0;
                        for (const auto& name : mapNames)
                        {
                            if (count >= 12)
                                break;
                            if (!name.is_string())
                                continue;
                            const auto& map = name.get_ref<const std::string&>();
                            if (map.empty() || map.size() > 48 || !std::ranges::all_of(map, [](unsigned char c) {
                                    return std::isalnum(c) || c == '_';
                                }))
                                continue;
                            if (!note.empty())
                                note += ", ";
                            note += map;
                            ++count;
                        }
                        if (!note.empty())
                            modelMaps.try_emplace(model, std::move(note));
                    }
                }
                const auto entries = document.find("parts");
                if (entries == document.end() || !entries->is_array() || entries->size() > 99)
                    continue;
                for (const auto& entry : *entries)
                {
                    const auto file = entry.find("file");
                    const auto models = entry.find("models");
                    if (file == entry.end() || !file->is_string() || models == entry.end() ||
                        !models->is_array() || models->size() > 1024)
                        continue;
                    for (unsigned number = 1; number <= 99; ++number)
                    {
                        const auto name = PartName(canonical, number);
                        if (name.string() != file->get_ref<const std::string&>())
                            continue;
                        const auto path = canonical.parent_path() / name;
                        if (!std::filesystem::is_regular_file(path, error))
                            break;
                        for (const auto& value : *models)
                            if (value.is_string())
                            {
                                const auto& key = value.get_ref<const std::string&>();
                                if (key.size() <= 255 && key.starts_with(std::format("iris_{}_", GetKey(game))))
                                    modelParts.try_emplace(key, CharacterPart{game, group, path, number});
                            }
                        break;
                    }
                }
            }
    }

    std::string GetCharacterModelMaps(std::string_view model)
    {
        std::lock_guard lock(mutex);
        if (characterBuilderRunning)
            return {};
        ReadCharacterPartIndex();
        const auto found = modelMaps.find(model);
        return found == modelMaps.end() ? std::string() : found->second;
    }

    std::vector<std::string> GetIndexedCharacterModels()
    {
        std::lock_guard lock(mutex);
        if (!characterBuilderRunning)
            ReadCharacterPartIndex();
        std::vector<std::string> models;
        models.reserve(modelParts.size());
        for (const auto& [model, part] : modelParts)
            models.push_back(model);
        return models;
    }

    bool IsCharacterModelPending(std::string_view model)
    {
        std::lock_guard lock(mutex);
        const auto found = modelParts.find(model);
        if (found == modelParts.end())
            return false;
        return found->second.file == activePart || (requestedPart && requestedPart->file == found->second.file);
    }

    bool RequestCharacterModelPart(std::string_view model, bool retry)
    {
        std::optional<CharacterPart> part;
        {
            std::lock_guard lock(mutex);
            if (characterBuilderRunning)
                return false;
            ReadCharacterPartIndex();
            if (const auto found = modelParts.find(model); found != modelParts.end() &&
                (retry || !attemptedParts.contains(found->second.file)) && !loadedParts.contains(found->second.file))
                part = found->second;
        }
        if (part)
        {
            part->waitForPause = false;
            part->requestedModel = model;
            return RequestCharacterPart(std::move(*part));
        }
        return false;
    }

    bool IsAvailable()
    {
        return Mod::GetGameInterface()->GetGame() == Types::Game::T6;
    }

    std::optional<std::filesystem::path> FindZones(const std::filesystem::path& folder)
    {
        std::error_code error;
        const auto has = [&](const std::filesystem::path& zones) {
            return std::filesystem::is_regular_file(zones / "common.ff", error);
        };
        if (has(folder))
            return folder;
        // (<game>\zone\<language>, or the zone folder itself picked)
        for (const auto& zone : {folder / "zone", folder})
        {
            if (has(zone / "english"))
                return zone / "english";
            for (const auto& entry : std::filesystem::directory_iterator(zone, error))
                if (entry.is_directory(error) && has(entry.path()))
                    return entry.path();
        }
        return std::nullopt;
    }

    void Build(Game game, const std::filesystem::path& folder)
    {
        const auto tool = FindTool();
        const auto zones = FindZones(folder);
        {
            std::lock_guard lock(mutex);
            auto& state = Of(game);
            if (state.building)
                return;
            state.result.clear();
            state.failed = false;
            if (tool.empty() || !zones)
            {
                state.failed = true;
                state.result = tool.empty() ? std::format("{} isn't in Plugins\\T6iris\\tools: copy it there from the release",
                                                          TOOL)
                                            : std::format("{} has no zone folder with a common.ff: pick the folder {} is "
                                                          "installed in",
                                                          folder.string(), GetName(game));
                return;
            }
            if (!IsGamesZones(game, *zones))
            {
                state.failed = true;
                state.result = std::format("{} is another game's folder, not {}'s: pick the folder {} is installed in",
                                           folder.string(), GetName(game), GetFullName(game));
                return;
            }
            state.building = true;
            state.progress = "Reading common.ff";
        }
        std::thread([game, tool, zones = *zones] {
            try
            {
                Run(game, tool, zones);
            }
            catch (const std::exception& e)
            {
                Finish(game, e.what(), true);
            }
        }).detach();
    }

    void Remove(Game game)
    {
        std::error_code error;
        std::filesystem::remove(GetPackFile(game), error);
        std::lock_guard lock(mutex);
        auto& state = Of(game);
        state.failed = static_cast<bool>(error);
        state.result = error ? std::format("couldn't remove it: {}", error.message())
                             : "Removed. Gone from the animation browser from the next demo you open";
    }
}  // namespace IWXMVM::Components::ForeignAnimations
