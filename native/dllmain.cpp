// FreeCharacterSwitch native part: lets the player switch characters while the current one is incapacitated
// (stunned, knocked down, airborne, frozen, grabbed...).
//
// The game asks the outgoing character's action component whether it may switch out
// (UDsCharacterActionComponent, "CanSwitchOut"). That check refuses unless the current action set has
// UDsActionPropertyRange.bSwitchingRange (or a SwitchingRange anim notify is active), and hit reactions don't.
// Its second argument is the game's own IgnoreSwitchingRange (FDsKeyAction), used by signal switching.
// The mod forces that argument on.
//
// A second rule refuses the incoming character while the outgoing one is mesmerized (EMesmerizedType STUN,
// DOWN, HOLD or AIR): CanSwitchIn -> 0x1445c26b0 -> 0x14458a170, which the mod makes answer "not blocked".
// The same check greys out the switch icon in the HUD, so that follows too.
//
// Every other rule stays: PauseAction, a dead or inactive character, the cooldown, teleporting, the other
// "switching is disabled" checks and the switch-blocking buffs.
//
// Found by byte pattern; if a game update moves them, the log says so and the game is left untouched
// (or only the part that was found is applied).
// Debug mode (off by default): create an empty file "debug.txt" next to enabled.txt. It adds:
//  - End key: toggles the mod on/off in game (high beep = on, low beep = off; also logged), to compare with
//    the game's own rules;
//  - a log line for each switch the mod allows that the game would have refused, with the character's component;
//  - a trace line for each switch attempt: which entry point it came through, and the outcome of each check
//    (outgoing character's state, PauseAction, switch range, CanSwitchOut, the whole CanSwitchPC, the mounted
//    path). The game's own refusal reasons can't be used: CanSwitchPC hands its checks a reason slot that is
//    already marked as filled, so they never write one. If pressing the key logs no trace at all, the press is
//    stopped before it reaches the switch code.

#include <Mod/CppUserModBase.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <polyhook2/Detour/x64Detour.hpp>
#include <Unreal/UObject.hpp>

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <format>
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

    // bool IsSwitchInBlockedByMesmerize(UDsStatusComponent* outgoing_status, ADsPC* incoming)  @0x14458a170
    // (outgoing PC +0xdb8; true if the incoming PC's switch data flag +0x48 is set and the outgoing PC has any of
    // EMesmerizedType {AIR, DOWN, STUN, HOLD})
    constexpr Pattern P_MesmerizeBlock{"MesmerizeBlock", "40 53 48 83 EC 30 48 8B D9 48 8B CA E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 85 C0"};

    // Debug-mode trace hooks (read only: they call the original with the same arguments).
    // bool RequestSwitch(APlayerController* pc, uint8 slot, bool, uint8, bool)  @0x144667ca0 (Blueprint-callable
    // switch, 0x144682030; picks the mounted path or TrySwitchPC)
    constexpr Pattern P_RequestSwitchA{"RequestSwitchA", "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 44 0F BE 81 B9 0F 00 00 41 0F B6 F1"};
    // RequestSwitch2(APlayerController* pc, uint8 slot, uint8* out)  @0x144667d50 (other switch entry, same shape)
    constexpr Pattern P_RequestSwitchB{"RequestSwitchB",
            "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 48 8B D9 4D 8B F0 0F BE 89 B9 0F 00 00"};
    // void* TrySwitchPC(APlayerController* pc, uint8 slot)  @0x144667a80 (non-null = switch request sent)
    constexpr Pattern P_TrySwitchPC{"TrySwitchPC", "48 89 5C 24 08 48 89 6C 24 10 56 57 41 54 41 56 41 57 48 83 EC 60 48 8B F9"};
    // bool CanSwitchPCInner(APlayerController* pc, uint8 slot, FReason* reason, bool ignore_range)  @0x14464ce90
    constexpr Pattern P_CanSwitchPC{"CanSwitchPC",
            "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 0F B6 EA"};
    // bool CanSwitchPCMounted(APlayerController* pc, uint8 slot)  @0x14464d060 (used instead while riding)
    constexpr Pattern P_CanSwitchMounted{"CanSwitchMounted",
            "48 89 5C 24 18 57 48 83 EC 60 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 50 0F B6 FA"};

    using CanSwitchOutFn = bool (*)(void* comp, bool ignore_range, void* reason);
    using IsInSwitchRangeFn = bool (*)(void* comp);

    uint64_t t_can_switch_out{};
    uint64_t t_mesmerize_block{};
    std::unique_ptr<PLH::x64Detour> g_mesmerize_detour;
    IsInSwitchRangeFn g_in_range{};
    std::unique_ptr<PLH::x64Detour> g_detour;
    std::vector<std::unique_ptr<PLH::x64Detour>> g_trace_detours;
    uint64_t t_request_a{}, t_request_b{}, t_try_switch{}, t_can_switch_pc{}, t_can_switch_mounted{};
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

    // What the checks of one TrySwitchPC call did (debug trace). -1 = not reached.
    struct Trace
    {
        bool active{};
        int pause{-1}, in_range{-1}, out_ignore_in{-1}, out_result{-1};
        int pc_ignore{-1}, pc_result{-1}, mounted{-1}, mesmerized{-1};
    };
    thread_local Trace t_trace;
    std::wstring g_last_trace;
    ULONGLONG g_last_trace_time{};

    auto b(int v) -> const wchar_t* { return v < 0 ? L"-" : v ? L"yes" : L"no"; }

    auto pc_in_slot(void* controller, int slot) -> void*
    {
        if (!controller || slot < 0 || slot > 2) return nullptr;
        return *reinterpret_cast<void**>(static_cast<uint8_t*>(controller) + 0xfc8 + 8 * slot);
    }

    auto describe_pc(void* pc) -> std::wstring
    {
        if (!pc) return L"none";
        auto name = static_cast<Unreal::UObject*>(pc)->GetName();
        const int state = *(static_cast<uint8_t*>(pc) + 0xf84); // must be 3 to switch out
        return std::format(L"{} (state {})", std::wstring(name.begin(), name.end()), state);
    }

    // One line per attempt; the same line again within a second is dropped (some callers retry every tick).
    auto trace_log(const std::wstring& line) -> void
    {
        const ULONGLONG now = GetTickCount64();
        if (line == g_last_trace && now - g_last_trace_time < 1000) return;
        g_last_trace = line;
        g_last_trace_time = now;
        Output::send<LogLevel::Normal>(STR("[FreeCharacterSwitch] {}\n"), line);
    }

    auto hk_request_a(void* pc, uint8_t slot, bool a3, uint8_t a4, bool a5) -> bool
    {
        trace_log(std::format(L"switch request (Blueprint entry) to slot {}, mod {}", slot, g_enabled ? L"on" : L"off"));
        return PLH::FnCast(t_request_a, &hk_request_a)(pc, slot, a3, a4, a5);
    }

    auto hk_request_b(void* pc, uint8_t slot, uint8_t* out) -> bool
    {
        trace_log(std::format(L"switch request (second entry) to slot {}, mod {}", slot, g_enabled ? L"on" : L"off"));
        return PLH::FnCast(t_request_b, &hk_request_b)(pc, slot, out);
    }

    auto hk_try_switch(void* pc, uint8_t slot) -> void*
    {
        auto original = PLH::FnCast(t_try_switch, &hk_try_switch);
        if (t_trace.active) return original(pc, slot); // nested: the outer call logs
        const int from = pc ? *(static_cast<int8_t*>(pc) + 0xfb9) : -1;
        const std::wstring out_pc = describe_pc(pc_in_slot(pc, from));
        t_trace = Trace{};
        t_trace.active = true;
        void* result = original(pc, slot);
        const Trace t = t_trace;
        t_trace = Trace{};
        // CanSwitchPC decides; TrySwitchPC's own return value is null on some successful paths.
        const bool allowed = t.pc_result == 1 || t.mounted == 1;
        std::wstring line = std::format(L"TrySwitchPC {} -> {}: {}. Outgoing {}", from, slot, allowed ? L"allowed" : L"refused", out_pc);
        if (t.mounted >= 0) line += std::format(L"; mounted check {}", b(t.mounted));
        if (t.pc_result < 0 && t.mounted < 0) line += L"; refused before CanSwitchPC (buff/mode check in TrySwitchPC)";
        if (t.pc_result >= 0) line += std::format(L"; CanSwitchPC(ignoreRange {}) {}", b(t.pc_ignore), b(t.pc_result));
        if (t.out_result >= 0)
            line += std::format(L"; CanSwitchOut(ignoreRange in {}) {}: PauseAction {}, in switch range {}", b(t.out_ignore_in), b(t.out_result),
                                b(t.pause), b(t.in_range));
        else if (t.pc_result == 0)
            line += L"; CanSwitchOut not reached (bad slot, or outgoing state is not 3)";
        if (t.mesmerized >= 0)
            line += std::format(L"; outgoing stunned/down/held/airborne blocks switch-in: {}{}", b(t.mesmerized),
                                t.mesmerized == 1 && g_enabled ? L" (overridden)" : L"");
        if (t.out_result == 1 && t.pc_result == 0)
            line += L"; so the incoming character's CanSwitchIn refused (cooldown, dead, teleporting or switching disabled)";
        trace_log(line);
        return result;
    }

    auto hk_can_switch_pc(void* pc, uint8_t slot, void* reason, bool ignore_range) -> bool
    {
        const bool r = PLH::FnCast(t_can_switch_pc, &hk_can_switch_pc)(pc, slot, reason, ignore_range);
        if (t_trace.active) { t_trace.pc_ignore = ignore_range; t_trace.pc_result = r; }
        return r;
    }

    auto hk_can_switch_mounted(void* pc, uint8_t slot) -> bool
    {
        const bool r = PLH::FnCast(t_can_switch_mounted, &hk_can_switch_mounted)(pc, slot);
        if (t_trace.active) t_trace.mounted = r;
        return r;
    }

    auto hk_mesmerize_block(void* status, void* incoming) -> bool
    {
        auto original = PLH::FnCast(t_mesmerize_block, &hk_mesmerize_block);
        if (!g_debug) return !g_enabled && original(status, incoming);
        const bool blocked = original(status, incoming);
        if (t_trace.active) t_trace.mesmerized = blocked;
        return blocked && !g_enabled;
    }

    auto hk_can_switch_out(void* comp, bool ignore_range, void* reason) -> bool
    {
        auto original = PLH::FnCast(t_can_switch_out, &hk_can_switch_out);
        if (!g_debug) return original(comp, g_enabled || ignore_range, reason);

        const int in_range = comp && g_in_range ? g_in_range(comp) : -1;
        if (t_trace.active)
        {
            t_trace.out_ignore_in = ignore_range;
            t_trace.pause = comp ? *(static_cast<uint8_t*>(comp) + 0xca) != 0 : -1; // PauseAction refuses first
            t_trace.in_range = in_range;
        }
        const bool result = original(comp, g_enabled || ignore_range, reason);
        if (t_trace.active) t_trace.out_result = result;

        if (t_trace.active && g_enabled && result && !ignore_range && comp && in_range == 0)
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

    // Debug mode only: the trace hooks. Each one that is missing just leaves its part out of the trace.
    auto setup_trace(const Text& t) -> std::string
    {
        struct Item
        {
            const Pattern& p;
            uint64_t hook;
            uint64_t* tramp;
        };
        const Item items[] = {
                {P_RequestSwitchA, reinterpret_cast<uint64_t>(&hk_request_a), &t_request_a},
                {P_RequestSwitchB, reinterpret_cast<uint64_t>(&hk_request_b), &t_request_b},
                {P_TrySwitchPC, reinterpret_cast<uint64_t>(&hk_try_switch), &t_try_switch},
                {P_CanSwitchPC, reinterpret_cast<uint64_t>(&hk_can_switch_pc), &t_can_switch_pc},
                {P_CanSwitchMounted, reinterpret_cast<uint64_t>(&hk_can_switch_mounted), &t_can_switch_mounted},
        };
        std::string missing;
        for (const auto& it : items)
        {
            uint8_t* at = find_one(t, it.p);
            auto d = at ? std::make_unique<PLH::x64Detour>(reinterpret_cast<uint64_t>(at), it.hook, it.tramp) : nullptr;
            if (d && d->hook())
                g_trace_detours.push_back(std::move(d));
            else
                missing += std::string(missing.empty() ? "" : ", ") + it.p.name;
        }
        return missing.empty() ? "" : " (trace without: " + missing + ")";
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
        uint8_t* mesmerize = find_one(t, P_MesmerizeBlock);
        if (mesmerize)
        {
            g_mesmerize_detour = std::make_unique<PLH::x64Detour>(reinterpret_cast<uint64_t>(mesmerize),
                                                                  reinterpret_cast<uint64_t>(&hk_mesmerize_block), &t_mesmerize_block);
            if (!g_mesmerize_detour->hook()) g_mesmerize_detour.reset();
        }
        g_status = std::string("active") + (g_mesmerize_detour ? "" : " (switch range only: MesmerizeBlock not found, stunned/down/held/airborne still block)") + (g_debug ? ", debug mode on (End toggles, switch attempts traced)" : "") +
                   (g_debug && !g_in_range ? " (IsInSwitchRange not found)" : "") + (g_debug ? setup_trace(t) : "");
    }
} // namespace

class FreeCharacterSwitchNative : public CppUserModBase
{
  public:
    FreeCharacterSwitchNative() : CppUserModBase()
    {
        ModName = STR("FreeCharacterSwitch");
        ModVersion = STR("0.2.0");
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
        for (auto& d : g_trace_detours) d->unHook();
        g_trace_detours.clear();
        if (g_mesmerize_detour) g_mesmerize_detour->unHook();
        g_mesmerize_detour.reset();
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
