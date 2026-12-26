using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record ActorLevelResult(uint Level, uint RawLevel, LevelReason Reason, uint ZoneLevel);

public sealed record CombatProfileResult(FormKey Npc, FormKey? Style, CombatStyleSource Source);

public sealed record CrimeValuesResult(byte Arrest, byte AttackOnSight, ushort Murder, ushort Assault, ushort Trespass,
    ushort Pickpocket, ushort Unknown);

public sealed record CrimeRulesResult(FormKey Faction, CrimeValuesResult? Values, float? StealMultiplier, ushort? Escape,
    ushort? Werewolf, FormKey? SharedCrimeList);

public sealed record EncounterZoneRecord(FormKey Zone, FormKey? Owner, FormKey? Location, sbyte Rank, sbyte MinLevel,
    byte Flags, sbyte MaxLevel, bool NeverResets, bool MatchPcBelowMin, bool DisableCombatBoundary, bool IsWorkshop);

public sealed record VatsConfigRecord(float MinChance, float MaxChance, float TargetSelectCamTime, float CamZoomInTime,
    float MenuTimeScale, float PlaybackTimeScale, float MaxEngageDistance, float BaseApCost, float MeleeApMult,
    float DistanceFactor, float PerceptionBonus, float CritMeterMax, float CritMeterFillBase,
    float CritMeterFillLuckMult, float CritDamageMult, float VatsDamageMult, float PlayerDamageMult,
    float StrangerChance, uint GmstOverrideMask);

public sealed record CombatSneakTuningRecord(float SneakAttackMult, float SneakRangedAttackMult, float SneakMeleeAttackMult,
    float SneakUnarmedAttackMult, float SneakCriticalMult, float SneakDistanceAttenuationExp, float BashReach,
    float BashPowerAttackMult, float BlockH2hMult, float BlockMax, float BlockSkillBase, float StaggerAttackMult,
    float StaggerBlockMult, float StaggerMaxDuration, uint PresentMask, uint GmstFoundCount);

public sealed record SurvivalTuningRecord(float PlayerDamageMult, float EnemyDamageMult, float NoFastTravel,
    float AmmoWeightEnabled, float DiseaseEnabled, float SustenanceEnabled, float HungerLevel, float ThirstLevel,
    float FatigueLevel, float AdrenalineKills, float AdrenalineMaxRank, float HungerCheckHours, float ThirstCheckHours,
    float FatigueCheckHours, uint PresentMask, uint GlobalsFoundCount);

public sealed record CombatGrenadeConfigRecord
{
    public float ThrowChanceMin { get; init; }
    public float ThrowChanceMax { get; init; }
    public float ThrowDelay { get; init; }
    public float ThrowGroupDelay { get; init; }
    public float ThrowMinimumRange { get; init; }
    public float ThrowUnreachableDelay { get; init; }
    public float InventoryEquipRange { get; init; }
    public uint GmstOverrideMask { get; init; }
}

public sealed unsafe partial class RadicleEnvironment
{
    // Constraint: a Reason other than Fixed means the level is not proven; the encounter zone key must name an ECZN.
    public ActorLevelResult ActorLevelForSpawn(Record npc, uint playerLevel, int levelModifier, FormKey? encounterZone = null)
    {
        using var use = Use(npc);
        using var strings = new NativeStrings();
        var zone = strings.Key(encounterZone);
        Native.ActorLevel level;
        Call.Check(RadicleNative.ActorLevelForSpawn(use.Pointer, npc.Handle, playerLevel, levelModifier,
            encounterZone is null ? null : &zone, &level));
        return new(level.Level, level.RawLevel, level.Reason, level.ZoneLevel);
    }

    public uint? EncounterZoneLevel(FormKey encounterZone, uint playerLevel)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        var zone = strings.Key(encounterZone);
        uint level;
        byte proven;
        Call.Check(RadicleNative.EncounterZoneLevel(use.Pointer, &zone, playerLevel, &level, &proven));
        return proven != 0 ? level : null;
    }

    // Constraint: AbsentFallbackUnproven means the NPC stores no combat style and Style is null.
    public CombatProfileResult CombatProfile(Record npc)
    {
        using var use = Use(npc);
        Native.CombatProfile profile;
        Call.Check(RadicleNative.CombatProfileDecode(use.Pointer, npc.Handle, &profile));
        return new(FormKey.Required(profile.Npc, "combat profile NPC"),
            profile.HasStyle == 0 ? null : FormKey.FromNative(profile.Style), profile.Source);
    }

    public CrimeRulesResult CrimeRules(Record faction)
    {
        using var use = Use(faction);
        Native.CrimeRules rules;
        Call.Check(RadicleNative.CrimeRulesDecode(use.Pointer, faction.Handle, &rules));
        return new(FormKey.Required(rules.Faction, "crime rules faction"),
            rules.HasCrimeValues == 0
                ? null
                : new CrimeValuesResult(rules.Arrest, rules.AttackOnSight, rules.Murder, rules.Assault, rules.Trespass,
                    rules.Pickpocket, rules.Unknown),
            rules.HasStealMultiplier == 0 ? null : rules.StealMultiplier,
            rules.HasEscape == 0 ? null : rules.Escape,
            rules.HasWerewolf == 0 ? null : rules.Werewolf,
            rules.HasSharedCrimeList == 0 ? null : FormKey.FromNative(rules.SharedCrimeList));
    }

    // Constraint: the owner is a faction or an actor; the actor passes the memberships it holds and needs at least requiredRank in the owner faction.
    public bool OwnershipAllowed(FormKey owner, FormKey actor, IReadOnlyList<NpcFaction> actorFactions, int requiredRank)
    {
        ArgumentNullException.ThrowIfNull(actorFactions);
        using var use = Use();
        using var strings = new NativeStrings();
        var members = actorFactions.Select(f => new Native.NpcFactionMembership { Faction = strings.Key(f.Faction), Rank = f.Rank }).ToArray();
        byte allowed;
        fixed (Native.NpcFactionMembership* memberPointer = members)
            Call.Check(RadicleNative.OwnershipCheck(use.Pointer, strings.Key(owner), strings.Key(actor), memberPointer,
                (nuint)members.Length, requiredRank, &allowed));
        return allowed != 0;
    }

    public FactionReactionOutcome FactionReaction(IReadOnlyList<FormKey> actorFactions, IReadOnlyList<FormKey> targetFactions)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        var actors = actorFactions.Select(faction => strings.Key(faction)).ToArray();
        var targets = targetFactions.Select(faction => strings.Key(faction)).ToArray();
        var result = default(Native.FactionReactionResult);
        fixed (Native.FormKey* actorPointer = actors)
        fixed (Native.FormKey* targetPointer = targets)
            Call.Check(RadicleNative.FactionReaction(use.Pointer, actorPointer, (nuint)actors.Length,
                targetPointer, (nuint)targets.Length, &result));
        return new(result.Reaction, result.Reason,
            FormKey.FromNative(result.DeciderActorFaction), FormKey.FromNative(result.DeciderTargetFaction));
    }

    public EncounterZoneRecord EncounterZone(Record record)
    {
        using var use = Use(record);
        Native.EncounterZone zone;
        Call.Check(RadicleNative.EncounterZoneDecode(use.Pointer, record.Handle, &zone));
        return new(FormKey.Required(zone.Zone, "encounter zone"),
            zone.HasOwner == 0 ? null : FormKey.FromNative(zone.Owner),
            zone.HasLocation == 0 ? null : FormKey.FromNative(zone.Location),
            zone.Rank, zone.MinLevel, zone.Flags, zone.MaxLevel, zone.NeverResets != 0,
            zone.MatchPcBelowMin != 0, zone.DisableCombatBoundary != 0, zone.IsWorkshop != 0);
    }

    public VatsConfigRecord VatsConfig()
    {
        using var use = Use();
        Native.VatsConfig config;
        Call.Check(RadicleNative.VatsConfigDecode(use.Pointer, &config));
        return ConfigOf(config);
    }

    public CombatGrenadeConfigRecord CombatGrenadeConfig()
    {
        using var use = Use();
        Native.CombatGrenadeConfig config;
        Call.Check(RadicleNative.CombatGrenadeConfigDecode(use.Pointer, &config));
        return new()
        {
            ThrowChanceMin = config.ThrowChanceMin,
            ThrowChanceMax = config.ThrowChanceMax,
            ThrowDelay = config.ThrowDelay,
            ThrowGroupDelay = config.ThrowGroupDelay,
            ThrowMinimumRange = config.ThrowMinimumRange,
            ThrowUnreachableDelay = config.ThrowUnreachableDelay,
            InventoryEquipRange = config.InventoryEquipRange,
            GmstOverrideMask = config.GmstOverrideMask,
        };
    }

    public float VatsHitChance(VatsConfigRecord config, float weaponRange, float distance, float bodyPartToHitPercent,
        int perception, float accuracyMult)
    {
        var native = NativeOf(config);
        float chance;
        Call.Check(RadicleNative.VatsComputeHitChance(&native, weaponRange, distance, bodyPartToHitPercent, perception,
            accuracyMult, &chance));
        return chance;
    }

    public float VatsApCost(VatsConfigRecord config, float weaponApCost, float agilityMult, bool isMelee)
    {
        var native = NativeOf(config);
        float cost;
        Call.Check(RadicleNative.VatsComputeApCost(&native, weaponApCost, agilityMult, isMelee ? (byte)1 : (byte)0, &cost));
        return cost;
    }

    public float VatsCritFill(VatsConfigRecord config, int luck, float critMult)
    {
        var native = NativeOf(config);
        float fill;
        Call.Check(RadicleNative.VatsComputeCritFill(&native, luck, critMult, &fill));
        return fill;
    }

    public float VatsLimbDamage(VatsConfigRecord config, float baseDamage, float limbDamageMult, bool isCritical,
        float extraCritMult)
    {
        var native = NativeOf(config);
        float damage;
        Call.Check(RadicleNative.VatsComputeLimbDamage(&native, baseDamage, limbDamageMult, isCritical ? (byte)1 : (byte)0,
            extraCritMult, &damage));
        return damage;
    }

    public CombatSneakTuningRecord CombatSneakTuning()
    {
        using var use = Use();
        Native.CombatSneakTuning tuning;
        Call.Check(RadicleNative.CombatSneakTuningDecode(use.Pointer, &tuning));
        return new(tuning.SneakAttackMult, tuning.SneakRangedAttackMult, tuning.SneakMeleeAttackMult,
            tuning.SneakUnarmedAttackMult, tuning.SneakCriticalMult, tuning.SneakDistanceAttenuationExp,
            tuning.BashReach, tuning.BashPowerAttackMult, tuning.BlockH2hMult, tuning.BlockMax, tuning.BlockSkillBase,
            tuning.StaggerAttackMult, tuning.StaggerBlockMult, tuning.StaggerMaxDuration, tuning.PresentMask,
            tuning.GmstFoundCount);
    }

    public SurvivalTuningRecord SurvivalTuning()
    {
        using var use = Use();
        Native.SurvivalTuning tuning;
        Call.Check(RadicleNative.SurvivalTuningDecode(use.Pointer, &tuning));
        return new(tuning.PlayerDamageMult, tuning.EnemyDamageMult, tuning.NoFastTravel, tuning.AmmoWeightEnabled,
            tuning.DiseaseEnabled, tuning.SustenanceEnabled, tuning.HungerLevel, tuning.ThirstLevel, tuning.FatigueLevel,
            tuning.AdrenalineKills, tuning.AdrenalineMaxRank, tuning.HungerCheckHours, tuning.ThirstCheckHours,
            tuning.FatigueCheckHours, tuning.PresentMask, tuning.GlobalsFoundCount);
    }

    private static VatsConfigRecord ConfigOf(Native.VatsConfig config) =>
        new(config.MinChance, config.MaxChance, config.TargetSelectCamTime, config.CamZoomInTime, config.MenuTimeScale,
            config.PlaybackTimeScale, config.MaxEngageDistance, config.BaseApCost, config.MeleeApMult,
            config.DistanceFactor, config.PerceptionBonus, config.CritMeterMax, config.CritMeterFillBase,
            config.CritMeterFillLuckMult, config.CritDamageMult, config.VatsDamageMult, config.PlayerDamageMult,
            config.StrangerChance, config.GmstOverrideMask);

    private static Native.VatsConfig NativeOf(VatsConfigRecord config) => new()
    {
        MinChance = config.MinChance, MaxChance = config.MaxChance, TargetSelectCamTime = config.TargetSelectCamTime,
        CamZoomInTime = config.CamZoomInTime, MenuTimeScale = config.MenuTimeScale,
        PlaybackTimeScale = config.PlaybackTimeScale, MaxEngageDistance = config.MaxEngageDistance,
        BaseApCost = config.BaseApCost, MeleeApMult = config.MeleeApMult, DistanceFactor = config.DistanceFactor,
        PerceptionBonus = config.PerceptionBonus, CritMeterMax = config.CritMeterMax,
        CritMeterFillBase = config.CritMeterFillBase, CritMeterFillLuckMult = config.CritMeterFillLuckMult,
        CritDamageMult = config.CritDamageMult, VatsDamageMult = config.VatsDamageMult,
        PlayerDamageMult = config.PlayerDamageMult, StrangerChance = config.StrangerChance,
        GmstOverrideMask = config.GmstOverrideMask,
    };
}

public sealed record FactionReactionOutcome(CombatReaction Reaction, ReactionReason Reason,
    FormKey? DeciderActorFaction, FormKey? DeciderTargetFaction);
