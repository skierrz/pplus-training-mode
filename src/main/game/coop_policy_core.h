#pragma once

#include <types.h>

// Pure C++03 4-Player Co-Op backend policy cores (zero Brawl/Wii headers,
// zero heap allocation, zero mutable global state):
//  1. Multi-port controller ownership, authority policy, menu-owner disconnect
//     transfer, and per-port taunt-strip isolation.
//  2. Dynamic 2/3/4-side Recording slot partitioning inside FighterTechqniq
//     (1,153,632 B usable, 34,964 B per Slot) with bounds-checked linear indices.
//  3. 1P..4P Training, Co-Op Training, and Opted-in Offline VS eligibility gate
//     and multi-port Human/CPU roster classification preserving 2v2 teamId[4].
namespace tm {
namespace game {
    enum {
        kCoopMaxPlayers = 4,
        kCoopMaxPorts = 8,
        kCoopNoPort = 0xFFu,
        kCoopNoTeam = 0xFFu,
        kCoopNoSide = 0xFFu,
        // D-pad bits matching gfPadButtons / ipPadButton (Left, Right, Down, Up).
        kCoopDpadMask = 0x0000000Fu,
        // FighterTechqniq usable free budget and sizeof(tm::record::Slot).
        kFtqUsableBytes = 1153632u,
        kRecSlotBytes = 34964u
    };

    enum CoopAuthority {
        kCoopHostP1Only = 0,
        kCoopAnyHumanPort = 1,
        kCoopShortcutsHostOnly = 2,
        kCoopAuthorityCount = 3
    };

    enum CoopPlayerRole {
        kCoopRoleAbsent = 0,
        kCoopRoleHuman = 1,
        kCoopRoleCpu = 2
    };

    enum CoopMatchMode {
        kCoopMatchBlocked = 0,
        kCoopMatchTraining = 1,
        kCoopMatchCoopTraining = 2,
        kCoopMatchOfflineVsHud = 3
    };

    // ---- 1. Co-Op Port Ownership & Authority Policy ------------------------

    struct CoopPortMask {
        u8 humanPortMask;
        u8 connectedMask;
        u8 hostPort;
        u8 authority;
        u8 activeMenuOwnerPort;
        bool menuOpen;
    };

    struct CoopPadDecision {
        bool canOpenMenu;
        bool canNavigateMenu;
        bool canToggleFrameAdvance;
        bool canUseSavestateShortcut;
        bool canUseRecordShortcut;
        bool stripAppealTaunt;
    };

    inline bool coopPortValid(int port)
    {
        return port >= 0 && port < kCoopMaxPorts;
    }

    inline u8 coopSanitizeAuthority(u8 authority)
    {
        return authority < static_cast<u8>(kCoopAuthorityCount)
                   ? authority
                   : static_cast<u8>(kCoopHostP1Only);
    }

    inline u8 coopPortBit(int port)
    {
        return coopPortValid(port) ? static_cast<u8>(1u << static_cast<u32>(port)) : static_cast<u8>(0u);
    }

    inline bool coopIsActiveHumanPort(u8 humanPortMask, u8 connectedMask, int port)
    {
        u8 bit = coopPortBit(port);
        return bit != 0u && ((humanPortMask & connectedMask & bit) != 0u);
    }

    inline void coopPortMaskInit(CoopPortMask& state, u8 humanPortMask, u8 connectedMask, u8 preferredHostPort,
                                 CoopAuthority authority)
    {
        state.humanPortMask = humanPortMask;
        state.connectedMask = connectedMask;
        state.hostPort = preferredHostPort < static_cast<u8>(kCoopMaxPorts)
                             ? preferredHostPort
                             : static_cast<u8>(kCoopNoPort);
        state.authority = coopSanitizeAuthority(static_cast<u8>(authority));
        state.activeMenuOwnerPort = static_cast<u8>(kCoopNoPort);
        state.menuOpen = false;
    }

    // Resolves the designated host port: returns preferredHostPort if it is an
    // active connected human port, else deterministically fails over to the
    // lowest-numbered connected human port (0..7), or kCoopNoPort (0xFF) if none.
    inline u8 coopResolveHostPort(u8 humanPortMask, u8 connectedMask, u8 preferredHostPort)
    {
        u8 active = static_cast<u8>(humanPortMask & connectedMask);
        if (active == 0u)
        {
            return static_cast<u8>(kCoopNoPort);
        }
        if (preferredHostPort < static_cast<u8>(kCoopMaxPorts))
        {
            u8 prefBit = static_cast<u8>(1u << static_cast<u32>(preferredHostPort));
            if ((active & prefBit) != 0u)
            {
                return preferredHostPort;
            }
        }
        for (int p = 0; p < kCoopMaxPorts; p++)
        {
            if ((active & static_cast<u8>(1u << static_cast<u32>(p))) != 0u)
            {
                return static_cast<u8>(p);
            }
        }
        return static_cast<u8>(kCoopNoPort);
    }

    inline bool coopPortCanOpenMenuByPolicy(const CoopPortMask& state, int port)
    {
        if (!coopIsActiveHumanPort(state.humanPortMask, state.connectedMask, port))
        {
            return false;
        }
        u8 auth = coopSanitizeAuthority(state.authority);
        if (auth == static_cast<u8>(kCoopHostP1Only))
        {
            u8 host = coopResolveHostPort(state.humanPortMask, state.connectedMask, state.hostPort);
            return host != static_cast<u8>(kCoopNoPort) && port == static_cast<int>(host);
        }
        return true;
    }

    inline bool coopPortShortcutAuthorized(const CoopPortMask& state, int port)
    {
        if (!coopIsActiveHumanPort(state.humanPortMask, state.connectedMask, port))
        {
            return false;
        }
        u8 auth = coopSanitizeAuthority(state.authority);
        if (auth == static_cast<u8>(kCoopAnyHumanPort))
        {
            return true;
        }
        u8 host = coopResolveHostPort(state.humanPortMask, state.connectedMask, state.hostPort);
        return host != static_cast<u8>(kCoopNoPort) && port == static_cast<int>(host);
    }

    // Pure helper resolving the effective menu owner without mutating state.
    inline u8 coopResolveMenuOwner(const CoopPortMask& state)
    {
        if (!state.menuOpen)
        {
            return static_cast<u8>(kCoopNoPort);
        }
        if (state.activeMenuOwnerPort < static_cast<u8>(kCoopMaxPorts)
            && coopPortCanOpenMenuByPolicy(state, static_cast<int>(state.activeMenuOwnerPort)))
        {
            return state.activeMenuOwnerPort;
        }
        return coopResolveHostPort(state.humanPortMask, state.connectedMask, state.hostPort);
    }

    inline bool coopAcquireMenuOwner(CoopPortMask& state, int requestingPort)
    {
        if (!coopPortCanOpenMenuByPolicy(state, requestingPort))
        {
            return false;
        }
        if (state.menuOpen)
        {
            u8 curOwner = coopResolveMenuOwner(state);
            if (curOwner != static_cast<u8>(kCoopNoPort) && static_cast<int>(curOwner) != requestingPort)
            {
                return false;
            }
        }
        state.activeMenuOwnerPort = static_cast<u8>(requestingPort);
        state.menuOpen = true;
        return true;
    }

    inline void coopReleaseMenuOwner(CoopPortMask& state)
    {
        state.activeMenuOwnerPort = static_cast<u8>(kCoopNoPort);
        state.menuOpen = false;
    }

    // Reconciles menu ownership after disconnects or policy changes: transfers
    // cleanly to the next eligible connected human port (designated host if
    // connected, else lowest connected human port), or closes the menu cleanly
    // when zero human ports remain connected.
    inline bool coopReconcileMenuOwner(CoopPortMask& state)
    {
        if (!state.menuOpen)
        {
            state.activeMenuOwnerPort = static_cast<u8>(kCoopNoPort);
            return false;
        }
        u8 nextOwner = coopResolveMenuOwner(state);
        if (nextOwner == static_cast<u8>(kCoopNoPort))
        {
            state.activeMenuOwnerPort = static_cast<u8>(kCoopNoPort);
            state.menuOpen = false;
            return false;
        }
        state.activeMenuOwnerPort = nextOwner;
        return true;
    }

    inline CoopPadDecision coopEvaluatePort(const CoopPortMask& state, int port, bool dpadBound, bool faActive,
                                            bool minusBoundToFa)
    {
        CoopPadDecision dec;
        dec.canOpenMenu = false;
        dec.canNavigateMenu = false;
        dec.canToggleFrameAdvance = false;
        dec.canUseSavestateShortcut = false;
        dec.canUseRecordShortcut = false;
        dec.stripAppealTaunt = false;

        if (!coopIsActiveHumanPort(state.humanPortMask, state.connectedMask, port))
        {
            return dec;
        }

        if (state.menuOpen)
        {
            u8 owner = coopResolveMenuOwner(state);
            dec.canNavigateMenu = (owner != static_cast<u8>(kCoopNoPort) && port == static_cast<int>(owner));
            return dec;
        }

        dec.canOpenMenu = coopPortCanOpenMenuByPolicy(state, port);
        bool shortcutAuth = coopPortShortcutAuthorized(state, port);
        dec.canToggleFrameAdvance = shortcutAuth;
        dec.canUseSavestateShortcut = shortcutAuth;
        dec.canUseRecordShortcut = shortcutAuth;
        if (shortcutAuth && dpadBound)
        {
            // On Wii ports (4..7), Sideways Wiimote `-` maps to appeal/taunt and
            // acts as the D-pad modifier only when `-` is not currently owned by
            // active Frame Advance. GCC ports (0..3) have no `-` conflict.
            bool wiiMinusTakenByFa = (port >= 4) && faActive && minusBoundToFa;
            dec.stripAppealTaunt = !wiiMinusTakenByFa;
        }
        return dec;
    }

    // Exact D-pad bit mask to strip from ipPadButton for `port`: ONLY live,
    // shortcut-authorized ports lose bound D-pad taunts; non-authorized ports
    // keep bare D-pad taunts completely unmasked.
    inline u32 coopStripTauntMask(const CoopPortMask& state, int port, u32 boundDpadBits)
    {
        u32 dpad = boundDpadBits & static_cast<u32>(kCoopDpadMask);
        if (dpad == 0u || state.menuOpen)
        {
            return 0u;
        }
        return coopPortShortcutAuthorized(state, port) ? dpad : 0u;
    }

    // ---- 2. Dynamic 2/3/4-Side Recording Slot Partition Core ---------------

    struct RecordPartitionPlan {
        u8 sides;
        u8 userSlotsPerSide;
        u8 runLogSlots;
        u8 totalSlots;
        u32 totalBytes;
        u32 spareBytes;
    };

    inline void coopClearRecordPartition(RecordPartitionPlan& out)
    {
        out.sides = 0u;
        out.userSlotsPerSide = 0u;
        out.runLogSlots = 0u;
        out.totalSlots = 0u;
        out.totalBytes = 0u;
        out.spareBytes = 0u;
    }

    // Computes a contiguous Recording slot layout inside FighterTechqniq:
    //   1..2 fighters -> 2 sides x 12 user slots + 2 run-logs = 26 slots (909,064 B)
    //   3 fighters    -> 3 sides x  8 user slots + 3 run-logs = 27 slots (944,028 B)
    //   4 fighters    -> 4 sides x  6 user slots + 4 run-logs = 28 slots (978,992 B)
    // Returns true iff activeFighters is in 1..4 and totalBytes <= heapLargestFreeBytes.
    inline bool coopComputeRecordPartition(u32 activeFighters, u32 heapLargestFreeBytes, RecordPartitionPlan& out)
    {
        coopClearRecordPartition(out);
        if (activeFighters == 0u || activeFighters > static_cast<u32>(kCoopMaxPlayers))
        {
            return false;
        }
        u8 sides = 2u;
        u8 perSide = 12u;
        if (activeFighters == 3u)
        {
            sides = 3u;
            perSide = 8u;
        }
        else if (activeFighters == 4u)
        {
            sides = 4u;
            perSide = 6u;
        }
        u8 totalSlots = static_cast<u8>(static_cast<u32>(sides) * static_cast<u32>(perSide) + static_cast<u32>(sides));
        u32 totalBytes = static_cast<u32>(totalSlots) * static_cast<u32>(kRecSlotBytes);
        out.sides = sides;
        out.userSlotsPerSide = perSide;
        out.runLogSlots = sides;
        out.totalSlots = totalSlots;
        out.totalBytes = totalBytes;
        if (totalBytes > heapLargestFreeBytes)
        {
            out.spareBytes = 0u;
            return false;
        }
        out.spareBytes = heapLargestFreeBytes - totalBytes;
        return true;
    }

    inline int coopSlotLinearIndex(const RecordPartitionPlan& plan, int side, int slotIdx)
    {
        if (plan.sides == 0u || plan.userSlotsPerSide == 0u)
        {
            return -1;
        }
        if (side < 0 || side >= static_cast<int>(plan.sides))
        {
            return -1;
        }
        if (slotIdx < 0 || slotIdx >= static_cast<int>(plan.userSlotsPerSide))
        {
            return -1;
        }
        int idx = side * static_cast<int>(plan.userSlotsPerSide) + slotIdx;
        if (idx < 0 || idx >= static_cast<int>(plan.totalSlots))
        {
            return -1;
        }
        return idx;
    }

    inline int coopRunLogLinearIndex(const RecordPartitionPlan& plan, int side)
    {
        if (plan.sides == 0u || plan.runLogSlots == 0u)
        {
            return -1;
        }
        if (side < 0 || side >= static_cast<int>(plan.sides) || side >= static_cast<int>(plan.runLogSlots))
        {
            return -1;
        }
        int base = static_cast<int>(plan.sides) * static_cast<int>(plan.userSlotsPerSide);
        int idx = base + side;
        if (idx < 0 || idx >= static_cast<int>(plan.totalSlots))
        {
            return -1;
        }
        return idx;
    }

    // ---- 3. 4P / Co-Op Roster Classification & Match Eligibility Gate -------

    struct CoopPlayerSlotInput {
        bool active;
        bool cpu;
        s8 mappedPort; // 0..3 GCC, 4..7 Wii, or <0 when unassigned/CPU
        u8 teamId;     // Brawl team id (0=Red, 1=Blue, 2=Green, kCoopNoTeam in FFA)
    };

    struct CoopRoster {
        u8 activeCount;
        u8 humanCount;
        u8 cpuCount;
        u8 humanPortMask;
        u8 defaultHostPort;
        u8 role[kCoopMaxPlayers];
        s8 portOfPlayer[kCoopMaxPlayers];
        s8 playerOfPort[kCoopMaxPorts];
        u8 teamId[kCoopMaxPlayers];
        u8 recordSideOfPlayer[kCoopMaxPlayers];
        u8 playerOfRecordSide[kCoopMaxPlayers];
        bool teamsEnabled;
        bool validDoubles2v2;
    };

    // Classifies 1P..4P player slots into Human vs CPU roles, resolves ipPadConfig
    // port mappings (0..7) with playerNo fallback, assigns dense recording sides,
    // and preserves exact teamId[4] assignments for 2v2 Doubles Practice.
    inline void coopClassifyPlayers(const CoopPlayerSlotInput players[kCoopMaxPlayers], bool teamsEnabled,
                                    CoopRoster& out)
    {
        out.activeCount = 0u;
        out.humanCount = 0u;
        out.cpuCount = 0u;
        out.humanPortMask = 0u;
        out.defaultHostPort = static_cast<u8>(kCoopNoPort);
        out.teamsEnabled = teamsEnabled;
        out.validDoubles2v2 = false;

        for (int p = 0; p < kCoopMaxPlayers; p++)
        {
            out.role[p] = static_cast<u8>(kCoopRoleAbsent);
            out.portOfPlayer[p] = -1;
            out.teamId[p] = static_cast<u8>(kCoopNoTeam);
            out.recordSideOfPlayer[p] = static_cast<u8>(kCoopNoSide);
            out.playerOfRecordSide[p] = static_cast<u8>(kCoopNoSide);
        }
        for (int port = 0; port < kCoopMaxPorts; port++)
        {
            out.playerOfPort[port] = -1;
        }

        for (int p = 0; p < kCoopMaxPlayers; p++)
        {
            if (!players[p].active)
            {
                continue;
            }
            out.recordSideOfPlayer[p] = out.activeCount;
            out.playerOfRecordSide[out.activeCount] = static_cast<u8>(p);
            out.activeCount = static_cast<u8>(out.activeCount + 1u);

            if (teamsEnabled)
            {
                out.teamId[p] = players[p].teamId;
            }

            if (players[p].cpu)
            {
                out.role[p] = static_cast<u8>(kCoopRoleCpu);
                out.portOfPlayer[p] = -1;
                out.cpuCount = static_cast<u8>(out.cpuCount + 1u);
            }
            else
            {
                int resolvedPort = coopPortValid(static_cast<int>(players[p].mappedPort))
                                       ? static_cast<int>(players[p].mappedPort)
                                       : p;
                out.role[p] = static_cast<u8>(kCoopRoleHuman);
                out.portOfPlayer[p] = static_cast<s8>(resolvedPort);
                if (out.playerOfPort[resolvedPort] < 0)
                {
                    out.playerOfPort[resolvedPort] = static_cast<s8>(p);
                }
                out.humanPortMask = static_cast<u8>(out.humanPortMask | coopPortBit(resolvedPort));
                if (out.defaultHostPort == static_cast<u8>(kCoopNoPort))
                {
                    out.defaultHostPort = static_cast<u8>(resolvedPort);
                }
                out.humanCount = static_cast<u8>(out.humanCount + 1u);
            }
        }

        if (teamsEnabled && out.activeCount == static_cast<u8>(kCoopMaxPlayers))
        {
            u8 teamIds[kCoopMaxPlayers];
            u8 teamCounts[kCoopMaxPlayers];
            int distinctTeams = 0;
            bool allValid = true;
            for (int p = 0; p < kCoopMaxPlayers; p++)
            {
                u8 tid = out.teamId[p];
                if (tid == static_cast<u8>(kCoopNoTeam))
                {
                    allValid = false;
                    break;
                }
                int found = -1;
                for (int t = 0; t < distinctTeams; t++)
                {
                    if (teamIds[t] == tid)
                    {
                        found = t;
                        break;
                    }
                }
                if (found >= 0)
                {
                    teamCounts[found] = static_cast<u8>(teamCounts[found] + 1u);
                }
                else
                {
                    teamIds[distinctTeams] = tid;
                    teamCounts[distinctTeams] = 1u;
                    distinctTeams++;
                }
            }
            if (allValid && distinctTeams == 2 && teamCounts[0] == 2u && teamCounts[1] == 2u)
            {
                out.validDoubles2v2 = true;
            }
        }
    }

    inline bool coopSameTeam(const CoopRoster& roster, int playerA, int playerB)
    {
        if (!roster.teamsEnabled || playerA < 0 || playerA >= kCoopMaxPlayers || playerB < 0
            || playerB >= kCoopMaxPlayers)
        {
            return false;
        }
        if (roster.role[playerA] == static_cast<u8>(kCoopRoleAbsent)
            || roster.role[playerB] == static_cast<u8>(kCoopRoleAbsent))
        {
            return false;
        }
        if (roster.teamId[playerA] == static_cast<u8>(kCoopNoTeam)
            || roster.teamId[playerB] == static_cast<u8>(kCoopNoTeam))
        {
            return false;
        }
        return roster.teamId[playerA] == roster.teamId[playerB];
    }

    inline bool coopAreOpponents(const CoopRoster& roster, int playerA, int playerB)
    {
        if (playerA < 0 || playerA >= kCoopMaxPlayers || playerB < 0 || playerB >= kCoopMaxPlayers
            || playerA == playerB)
        {
            return false;
        }
        if (roster.role[playerA] == static_cast<u8>(kCoopRoleAbsent)
            || roster.role[playerB] == static_cast<u8>(kCoopRoleAbsent))
        {
            return false;
        }
        return !coopSameTeam(roster, playerA, playerB);
    }

    inline void coopInitPortMaskFromRoster(CoopPortMask& out, const CoopRoster& roster, u8 connectedMask,
                                           CoopAuthority authority)
    {
        coopPortMaskInit(out, roster.humanPortMask, connectedMask, roster.defaultHostPort, authority);
    }

    struct CoopMatchInput {
        bool trainingMode;
        bool isSqVsMelee;
        bool offlineVsOptIn;
        bool coopPracticeOptIn;
        bool isNetplay;
        bool isReplay;
        bool extraLoaded;
        bool fighter4ResourceFree;
        u32 fighterTechqniqFreeBytes;
        CoopRoster roster;
    };

    struct CoopMatchEligibility {
        u8 mode;
        bool eligible;
        bool interactiveLab;
        bool readOnlyHud;
        bool exactSavestates;
        bool litePositionRestore;
        bool recordingAllowed;
        bool cpuDriverAllowed;
        bool extraHudAllowed;
        bool doublesTeamsActive;
        RecordPartitionPlan recordPlan;
    };

    inline void coopClearMatchEligibility(CoopMatchEligibility& out)
    {
        out.mode = static_cast<u8>(kCoopMatchBlocked);
        out.eligible = false;
        out.interactiveLab = false;
        out.readOnlyHud = false;
        out.exactSavestates = false;
        out.litePositionRestore = false;
        out.recordingAllowed = false;
        out.cpuDriverAllowed = false;
        out.extraHudAllowed = false;
        out.doublesTeamsActive = false;
        coopClearRecordPartition(out.recordPlan);
    }

    // Evaluates feature eligibility across 1P..4P Training, Co-Op Training
    // (2H+2C / 3H+1C / 4H), and Opted-in Offline VS:
    //  - Netplay and Replay are hard-blocked here.
    //  - Exact Savestates are permitted for 2 or 3 fighters when Fighter4Resource
    //    is free; 4 fighters use Lite Position Restore + 4-side Recording.
    //  - Opted-in Offline VS stays read-only telemetry HUD unless coopPracticeOptIn
    //    is also enabled and at least one human fighter is active.
    inline void coopEvaluateMatchEligibility(const CoopMatchInput& in, CoopMatchEligibility& out)
    {
        coopClearMatchEligibility(out);
        if (in.isNetplay || in.isReplay)
        {
            return;
        }
        u32 fighters = static_cast<u32>(in.roster.activeCount);
        if (fighters == 0u || fighters > static_cast<u32>(kCoopMaxPlayers))
        {
            return;
        }
        if (static_cast<u32>(in.roster.humanCount) + static_cast<u32>(in.roster.cpuCount) != fighters)
        {
            return;
        }

        bool interactive = false;
        if (in.trainingMode)
        {
            interactive = true;
        }
        else if (in.isSqVsMelee && in.offlineVsOptIn)
        {
            interactive = in.coopPracticeOptIn && (in.roster.humanCount > 0u);
        }
        else
        {
            return;
        }

        out.eligible = true;
        out.extraHudAllowed = in.extraLoaded;
        out.doublesTeamsActive = in.roster.teamsEnabled;

        if (!interactive)
        {
            out.mode = static_cast<u8>(kCoopMatchOfflineVsHud);
            out.readOnlyHud = true;
            return;
        }

        out.mode = static_cast<u8>(in.roster.humanCount >= 2u ? kCoopMatchCoopTraining : kCoopMatchTraining);
        out.interactiveLab = true;
        out.exactSavestates = (fighters == 2u || fighters == 3u) && in.fighter4ResourceFree;
        out.litePositionRestore = true;
        out.recordingAllowed = coopComputeRecordPartition(fighters, in.fighterTechqniqFreeBytes, out.recordPlan);
        out.cpuDriverAllowed = (in.roster.cpuCount > 0u);
    }
}
}
