// FreeCharacterSwitch native part: lets the player switch characters while the current one is incapacitated
// (stunned, knocked down, airborne, frozen, grabbed...).
//
// The game asks the outgoing character's action component whether it may switch out
// (UDsCharacterActionComponent, "CanSwitchOut"). That check refuses unless the current action set has
// UDsActionPropertyRange.bSwitchingRange (or a SwitchingRange anim notify is active), and hit reactions don't.
// Its second argument is the game's own IgnoreSwitchingRange (FDsKeyAction), used by signal switching.
// The mod forces that argument on, so every other rule stays: PauseAction, a dead or inactive character,
// the cooldown, switch-blocking buffs and the checks on the incoming character.
//
// Found by byte pattern; if a game update moves it, the log says so and the game is left untouched.
// Debug mode (off by default): create an empty file "debug.txt" next to enabled.txt. It adds:
//  - End key: toggles the mod on/off in game (high beep = on, low beep = off; also logged), to compare with
//    the game's own rules;
//  - a log line for each switch the mod allows that the game would have refused, with the character's component.

#include <Mod/CppUserModBase.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <polyhook2/Detour/x64Detour.hpp>
#include <Unreal/UObject.hpp>

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace RC;

namespace
{
    struct Pattern
    {
        const char* name;
        const char* bytes;
    };

    // Game build of 2026-12-10 (DSClient-Win64-Shipping.exe), see FINDINGS.md.
    // bool CanSwitchOut(UDsCharacterActionComponent* comp, bool ignore_switching_range, FReason* reason)  @0x144544830
    constexpr Pattern P_CanSwitchOut{"CanSwitchOut", "48 89 5C 24 08 48 89 6C 24 10 56 57 41 56 48 83 EC 70 49 8B E8 0F B6 F2"};
    // bool IsInSwitchRange(UDsCharacterActionComponent* comp)  @0x14451f510 (read only; used for the debug log)
    constexpr Pattern P_IsInSwitchRange{"IsInSwitchRange",
            "48 83 EC 28 80 B9 B7 00 00 00 00 75 ?? 66 83 B9 74 03 00 00 00 7C ?? 48 83 B9 08 04 00 00 00"};

    using CanSwitchOutFn = bool (*)(void* comp, bool ignore_range, void* reason);
    using IsInSwitchRangeFn = bool (*)(void* comp);

    uint64_t t_can_switch_out{};
    IsInSwitchRangeFn g_in_range{};
    std::unique_ptr<PLH::x64Detour> g_detour;
    std::string g_status{"not started"};
    bool g_debug{};
    bool g_enabled{true}; // End key toggles; off = the game's own rules
    ULONGLONG g_last_log{};

    struct Text
    {
        uint8_t* begin{};
        uint8_t* end{};
    };

    auto main_text() -> Text
    {
        auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        auto sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
        {
            if (memcmp(sec->Name, ".text", 5) == 0) return {base + sec->VirtualAddress, base + sec->VirtualAddress + sec->Misc.VirtualSize};
        }
        return {};
    }

    auto parse(const char* s) -> std::vector<int>
    {
        std::vector<int> out;
        while (*s)
        {
            if (*s == ' ') { ++s; continue; }
            if (s[0] == '?') { out.push_back(-1); s += (s[1] == '?') ? 2 : 1; continue; }
            out.push_back(static_cast<int>(strtoul(std::string(s, 2).c_str(), nullptr, 16)));
            s += 2;
        }
        return out;
    }

    // The single match of a pattern, or null if it is missing or ambiguous.
    auto find_one(const Text& t, const Pattern& p) -> uint8_t*
    {
        auto pat = parse(p.bytes);
        if (pat.empty() || !t.begin) return nullptr;
        const size_t n = pat.size();
        uint8_t* hit{};
        for (uint8_t* cur = t.begin; cur + n <= t.end; ++cur)
        {
            if (pat[0] >= 0 && *cur != pat[0]) continue;
            size_t k = 1;
            while (k < n && (pat[k] < 0 || cur[k] == pat[k])) ++k;
            if (k != n) continue;
            if (hit) return nullptr;
            hit = cur;
        }
        return hit;
    }

    // Mods/FreeCharacterSwitch/, from this DLL's own path (Mods/FreeCharacterSwitch/dlls/main.dll).
    auto mod_dir() -> std::filesystem::path
    {
        HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&mod_dir), &self);
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(self, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path().parent_path();
    }

    auto hk_can_switch_out(void* comp, bool ignore_range, void* reason) -> bool
    {
        auto original = PLH::FnCast(t_can_switch_out, &hk_can_switch_out);
        if (!g_enabled) return original(comp, ignore_range, reason);
        if (!g_debug || ignore_range || !comp) return original(comp, true, reason);

        const bool game_would_allow = g_in_range && g_in_range(comp);
        const bool result = original(comp, true, reason);
        if (result && !game_would_allow)
        {
            const ULONGLONG now = GetTickCount64();
            if (now - g_last_log > 500)
            {
                g_last_log = now;
                auto obj = static_cast<Unreal::UObject*>(comp);
                Output::send<LogLevel::Normal>(STR("[FreeCharacterSwitch] allowed a switch the game would refuse (not in switch range): {}\n"),
                                               obj->GetFullName());
            }
        }
        return result;
    }

    auto setup() -> void
    {
        g_debug = std::filesystem::exists(mod_dir() / "debug.txt");
        Text t = main_text();
        uint8_t* can_switch_out = find_one(t, P_CanSwitchOut);
        g_in_range = reinterpret_cast<IsInSwitchRangeFn>(find_one(t, P_IsInSwitchRange));
        if (!can_switch_out)
        {
            g_status = "pattern CanSwitchOut not found (game updated?): mod inactive";
            return;
        }
        g_detour = std::make_unique<PLH::x64Detour>(reinterpret_cast<uint64_t>(can_switch_out),
                                                    reinterpret_cast<uint64_t>(&hk_can_switch_out), &t_can_switch_out);
        if (!g_detour->hook())
        {
            g_detour.reset();
            g_status = "could not hook CanSwitchOut: mod inactive";
            return;
        }
        g_status = std::string("active") + (g_debug ? ", debug mode on (End toggles)" : "") + (g_debug && !g_in_range ? " (IsInSwitchRange not found)" : "");
    }
} // namespace

class FreeCharacterSwitchNative : public CppUserModBase
{
  public:
    FreeCharacterSwitchNative() : CppUserModBase()
    {
        ModName = STR("FreeCharacterSwitch");
        ModVersion = STR("0.1");
        ModDescription = STR("Switch characters while stunned, downed, airborne or grabbed");
        ModAuthors = STR("FreeCharacterSwitch");
        setup();
        Output::send<LogLevel::Normal>(STR("[FreeCharacterSwitch] {}\n"), std::wstring(g_status.begin(), g_status.end()));
        if (!g_debug || !g_detour) return;
        register_keydown_event(Input::Key::END, [] {
            g_enabled = !g_enabled;
            Output::send<LogLevel::Normal>(STR("[FreeCharacterSwitch] {} (End key)\n"), g_enabled ? STR("ON") : STR("OFF: game rules"));
            Beep(g_enabled ? 880 : 440, 120); // audible feedback while in game
        });
    }

    ~FreeCharacterSwitchNative() override
    {
        if (g_detour) g_detour->unHook();
        g_detour.reset();
    }
};

#define FCS_API __declspec(dllexport)
extern "C"
{
    FCS_API CppUserModBase* start_mod() { return new FreeCharacterSwitchNative(); }
    FCS_API void uninstall_mod(CppUserModBase* mod) { delete mod; }
}
