using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record ActorValueBaseOutcome(int Base, AvSource Source, AvEvidence Evidence);

public sealed record ActorValueBaseExOutcome(float Base, AvSource Source, AvEvidence Evidence);

public sealed record NpcFaction(FormKey Faction, int Rank);

public sealed record NpcPerk(FormKey Perk, uint Rank);

public sealed record NpcInventoryEntry(FormKey Item, int Count, bool HasExtra, FormKey? Owner, uint GlobalOrRank,
    float Condition);

public sealed record NpcAi(byte Aggression, byte Confidence, byte EnergyLevel, byte Morality, byte Mood, byte Assistance);

public sealed record NpcGameplay(FormKey Npc, uint ConfigurationFlags, uint LevelRaw, uint CalcMinLevel, uint CalcMaxLevel,
    uint TemplateFlags, bool LevelIsMultiplier, FormKey? Race, FormKey? ClassForm, FormKey? CombatStyle,
    FormKey? CrimeFaction, FormKey? TemplateBase, IReadOnlyList<FormKey> TemplateChain, IReadOnlyList<FormKey> Spells,
    IReadOnlyList<NpcFaction> Factions, IReadOnlyList<NpcPerk> Perks, NpcAi? Ai,
    (uint Health, uint ActionPoints)? CalculatedStats, IReadOnlyList<string> Stubs);

public sealed record NpcTemplateSourceResult(FormKey Source, NpcTemplateReason Reason, uint Hops, FormKey? Blocker);

public sealed record NpcPackageListResult(IReadOnlyList<FormKey>? Keys, NpcTemplateSourceResult Origin);

public sealed record NpcVoiceTypeResult(FormKey? Voice, NpcTemplateSourceResult Origin);

public sealed record GlobalValueResult(double? Value, GlobReason Reason);

public sealed record ActorValueInfoRecord(FormKey FormKey, UiText FullName, UiText Description, string? Abbreviation,
    uint? Flags, uint? AvType, float? DefaultValue, IReadOnlyList<string> EnumNames);

public sealed record CompanionAffinityConfigRecord(float ThresholdHated, float ThresholdDisliked, float ThresholdNeutral,
    float ThresholdLiked, float ThresholdAdmired, float ThresholdIdolized, float ThresholdInfatuated,
    float EventSizeSmall, float EventSizeMedium, float EventSizeLarge, float EventSizeHuge, float EventCooldownHours,
    float CommandMaxDistance, uint GmstOverrideMask);

public sealed record CompanionAvProperty(FormKey ActorValue, float Value);

public sealed record NpcAiDataRecord(byte Aggression, byte Confidence, byte EnergyLevel, byte Morality, byte Mood,
    byte Assistance, byte AggroRadiusBehavior, byte AggroUnknown, uint WarnRadius, uint WarnAttackRadius,
    uint AttackRadius, byte? NoSlowApproach);

public sealed record NpcAiBehaviorRecord(FormKey Npc, uint ConfigurationFlags, short DispositionBase,
    ushort BleedoutOverride, bool AffectsStealthMeter, bool Essential, bool Unique, bool ProtectedActor,
    bool PlayerProtected, bool Invulnerable, bool DisableNonCombatRegen, bool DoesntBleed, bool NoBleedoutRecovery,
    bool DisableCombat, NpcAiDataRecord? Ai, FormKey? PreviewTransform);

public sealed record NpcCompanionMetadataRecord(FormKey Npc, uint AcbsFlags, short DispositionBase,
    ushort BleedoutOverride, bool Essential, bool ProtectedActor, bool Unique, bool Invulnerable, bool DoesntBleed,
    bool NoBleedoutRecovery, bool IsGhost, bool IsCompanionCandidate, FormKey? VoiceType, FormKey? ClassForm,
    FormKey? DefaultOutfit, FormKey? SleepOutfit, FormKey? SpectatorOverrideList, FormKey? ObserveDeadOverrideList,
    FormKey? GuardWarnOverrideList, FormKey? CombatOverrideList, IReadOnlyList<FormKey> Packages,
    IReadOnlyList<FormKey> Keywords, IReadOnlyList<NpcFaction> Factions,
    IReadOnlyList<CompanionAvProperty> Properties);

public sealed unsafe partial class RadicleEnvironment
{
    public ActorValueBaseOutcome ActorValueBase(Record npc, FormKey actorValue)
    {
        using var use = Use(npc);
        using var strings = new NativeStrings();
        var result = default(Native.ActorValueBaseResult);
        Call.Check(RadicleNative.ActorValueBase(use.Pointer, npc.Handle, strings.Key(actorValue), &result));
        return new(result.Base, result.Source, result.Evidence);
    }

    public ActorValueBaseExOutcome ActorValueBaseEx(Record npc, FormKey actorValue)
    {
        using var use = Use(npc);
        using var strings = new NativeStrings();
        var result = default(Native.ActorValueBaseExResult);
        Call.Check(RadicleNative.ActorValueBaseEx(use.Pointer, npc.Handle, strings.Key(actorValue), &result));
        return new(result.Base, result.Source, result.Evidence);
    }

    public NpcGameplay NpcGameplay(Record npc)
    {
        using var use = Use(npc);
        Native.NpcGameplay* g;
        Call.Check(RadicleNative.NpcGameplayDecode(use.Pointer, npc.Handle, &g));
        try
        {
            (uint, uint)? calculated = null;
            if (g->HasCalculatedStats != 0) calculated = (g->CalculatedHealth, g->CalculatedActionPoints);
            return new(
                FormKey.Required(g->Npc, "NPC form key"), g->ConfigurationFlags, g->LevelRaw, g->CalcMinLevel, g->CalcMaxLevel,
                g->TemplateFlags, g->LevelIsMultiplier != 0,
                g->HasRace == 0 ? null : FormKey.FromNative(g->Race),
                g->HasClass == 0 ? null : FormKey.FromNative(g->ClassForm),
                g->HasCombatStyle == 0 ? null : FormKey.FromNative(g->CombatStyle),
                g->HasCrimeFaction == 0 ? null : FormKey.FromNative(g->CrimeFaction),
                g->HasTemplate == 0 ? null : FormKey.FromNative(g->TemplateBase),
                RequiredKeys(g->TemplateChain, g->TemplateChainCount),
                RequiredKeys(g->Spells, g->SpellCount),
                Call.Copy<Native.NpcFactionMembership>(g->Factions, g->FactionCount)
                    .Select(f => new NpcFaction(FormKey.Required(f.Faction, "NPC faction"), f.Rank)).ToArray(),
                Call.Copy<Native.NpcPerkRank>(g->Perks, g->PerkCount)
                    .Select(p => new NpcPerk(FormKey.Required(p.Perk, "NPC perk"), p.Rank)).ToArray(),
                g->HasAiData == 0 ? null : new NpcAi(g->Ai.Aggression, g->Ai.Confidence, g->Ai.EnergyLevel,
                    g->Ai.Morality, g->Ai.Mood, g->Ai.Assistance),
                calculated,
                Call.Copy<IntPtr>(g->Stubs, g->StubCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray());
        }
        finally { RadicleNative.NpcGameplayFree(g); }
    }

    // Constraint: rows are the NPC_ own CNTO rows in stored order; Owner, GlobalOrRank and Condition are meaningful only when HasExtra, and a list item is returned as its key.
    public IReadOnlyList<NpcInventoryEntry> NpcInventory(Record npc)
    {
        using var use = Use(npc);
        Native.NpcInventory* inventory;
        Call.Check(RadicleNative.NpcInventoryDecode(use.Pointer, npc.Handle, &inventory));
        try
        {
            return Call.Copy<Native.NpcInventoryItem>(inventory->Items, inventory->ItemCount).Select(i =>
                new NpcInventoryEntry(FormKey.Required(i.Item, "NPC inventory item"), i.Count, i.HasExtra != 0,
                    i.HasOwner == 0 ? null : FormKey.FromNative(i.Owner), i.GlobalOrRank, i.Condition)).ToArray();
        }
        finally { RadicleNative.NpcInventoryFree(inventory); }
    }

    // Constraint: Own and TemplateNpc are resolved; any other reason leaves the slot undecided at Source, with Blocker naming the link.
    public NpcTemplateSourceResult NpcTemplateSource(Record npc, NpcTemplateSlot slot)
    {
        using var use = Use(npc);
        Native.NpcTemplateSource source;
        Call.Check(RadicleNative.NpcTemplateSourceResolve(use.Pointer, npc.Handle, (uint)slot, &source));
        return SourceOf(source);
    }

    // Constraint: the legendary actor supplies only the slots npc itself templates; every other slot reports npc.
    public NpcTemplateSourceResult NpcLegendaryTemplateSource(Record npc, NpcTemplateSlot slot, FormKey legendary)
    {
        using var use = Use(npc);
        using var strings = new NativeStrings();
        Native.NpcTemplateSource source;
        Call.Check(RadicleNative.NpcLegendaryTemplateSourceResolve(use.Pointer, npc.Handle, (uint)slot,
            strings.Key(legendary), &source));
        return SourceOf(source);
    }

    // Constraint: Keys is null when a template chain stopped (Origin names the slot's last NPC_ and blocker); otherwise PKID keys then DPLT FLST members, in stored order, not deduplicated.
    public NpcPackageListResult NpcPackageList(Record npc)
    {
        using var use = Use(npc);
        Native.FormKey* keys;
        nuint count;
        Native.NpcTemplateSource origin;
        Call.Check(RadicleNative.NpcPackageList(use.Pointer, npc.Handle, &keys, &count, &origin));
        try
        {
            var result = SourceOf(origin);
            return new(origin.Reason is NpcTemplateReason.Own or NpcTemplateReason.TemplateNpc ? RequiredKeys((IntPtr)keys, count) : null, result);
        }
        finally { RadicleNative.FreeFormKeys(keys); }
    }

    // Constraint: Value is null unless Reason is Ok; the Constant record flag is required only when constantOnly is set.
    public GlobalValueResult GlobalValue(Record glob, bool constantOnly)
    {
        using var use = Use(glob);
        double value;
        GlobReason reason;
        Call.Check(RadicleNative.GlobValue(use.Pointer, glob.Handle, (byte)(constantOnly ? 1 : 0), &value, &reason));
        return new(reason == GlobReason.Ok ? value : null, reason);
    }

    // Constraint: own VTCK first, else TPLT is followed regardless of template flags; Voice is null unless Origin.Reason is Own or TemplateNpc.
    public NpcVoiceTypeResult NpcVoiceType(Record npc)
    {
        using var use = Use(npc);
        Native.FormKey voice;
        Native.NpcTemplateSource origin;
        Call.Check(RadicleNative.NpcVoiceType(use.Pointer, npc.Handle, &voice, &origin));
        return new(FormKey.FromNative(voice), SourceOf(origin));
    }

    public NpcAiBehaviorRecord NpcAiBehavior(Record record)
    {
        using var use = Use(record);
        Native.NpcAiBehavior behavior;
        Call.Check(RadicleNative.NpcAiBehaviorDecode(use.Pointer, record.Handle, &behavior));
        NpcAiDataRecord? ai = behavior.HasAiData == 0 ? null : new(behavior.Aggression, behavior.Confidence,
            behavior.EnergyLevel, behavior.Morality, behavior.Mood, behavior.Assistance, behavior.AggroRadiusBehavior,
            behavior.AggroUnknown, behavior.WarnRadius, behavior.WarnAttackRadius, behavior.AttackRadius,
            behavior.HasNoSlowApproach == 0 ? null : behavior.NoSlowApproach);
        return new(FormKey.Required(behavior.Npc, "NPC AI behavior NPC"), behavior.ConfigurationFlags,
            behavior.DispositionBase, behavior.BleedoutOverride, behavior.AffectsStealthMeter != 0,
            behavior.Essential != 0, behavior.Unique != 0, behavior.ProtectedActor != 0,
            behavior.PlayerProtected != 0, behavior.Invulnerable != 0, behavior.DisableNonCombatRegen != 0,
            behavior.DoesntBleed != 0, behavior.NoBleedoutRecovery != 0, behavior.DisableCombat != 0, ai,
            behavior.HasPreviewTransform == 0 ? null : FormKey.FromNative(behavior.PreviewTransform));
    }

    public ActorValueInfoRecord ActorValueInfo(Record record, StringTables? strings = null)
    {
        var index = Info(record).PluginIndex;
        using var use = Use(record);
        Native.ActorValueInfo* info;
        Call.Check(RadicleNative.ActorValueInfoDecode(use.Pointer, record.Handle, &info));
        try
        {
            return new(FormKey.Required(info->FormKey, "actor value form key"),
                UiTextOf(UiTextNativeOf(info->FullNameKind, info->FullName, info->FullNameStringId), index, "AVIF", "FULL", strings),
                UiTextOf(UiTextNativeOf(info->DescriptionKind, info->Description, info->DescriptionStringId), index, "AVIF", "DESC", strings),
                Utf8.Read(info->Abbreviation), info->HasFlags == 0 ? null : info->Flags,
                info->HasAvType == 0 ? null : info->AvType,
                info->HasDefaultValue == 0 ? null : info->DefaultValue,
                Call.Copy<IntPtr>(info->EnumNames, info->EnumNameCount).Select(s => Utf8.Read(s) ?? string.Empty).ToArray());
        }
        finally { RadicleNative.ActorValueInfoFree(info); }
    }

    // Constraint: first DNAM entry of a DMGT; null when it names no loaded AVIF (before form version 78 the index maps to the Fallout4.esm AVIF at 0x2BC + index).
    public FormKey? DamageTypeActorValue(Record damageType)
    {
        using var use = Use(damageType);
        Native.FormKey key;
        return Call.Found(RadicleNative.DamageTypeActorValue(use.Pointer, damageType.Handle, &key))
            ? FormKey.FromNative(key)
            : null;
    }

    public CompanionAffinityConfigRecord CompanionAffinityConfig()
    {
        using var use = Use();
        Native.CompanionAffinityConfig config;
        Call.Check(RadicleNative.CompanionAffinityConfigDecode(use.Pointer, &config));
        return ConfigOf(config);
    }

    public CompanionAffinityTier ClassifyCompanionAffinity(float affinity, CompanionAffinityConfigRecord config)
    {
        var native = NativeOf(config);
        CompanionAffinityTier tier;
        Call.Check(RadicleNative.CompanionAffinityClassify(affinity, &native, &tier));
        return tier;
    }

    public NpcCompanionMetadataRecord NpcCompanionMetadata(Record record)
    {
        using var use = Use(record);
        Native.NpcCompanionMetadata* meta;
        Call.Check(RadicleNative.NpcCompanionMetadataDecode(use.Pointer, record.Handle, &meta));
        try
        {
            return new(FormKey.Required(meta->Npc, "NPC companion metadata NPC"), meta->AcbsFlags,
                meta->DispositionBase, meta->BleedoutOverride, meta->Essential != 0, meta->ProtectedActor != 0,
                meta->Unique != 0, meta->Invulnerable != 0, meta->DoesntBleed != 0, meta->NoBleedoutRecovery != 0,
                meta->IsGhost != 0, meta->IsCompanionCandidate != 0, FormKey.FromNative(meta->VoiceType),
                FormKey.FromNative(meta->ClassForm), FormKey.FromNative(meta->DefaultOutfit),
                FormKey.FromNative(meta->SleepOutfit), FormKey.FromNative(meta->SpectatorOverrideList),
                FormKey.FromNative(meta->ObserveDeadOverrideList), FormKey.FromNative(meta->GuardWarnOverrideList),
                FormKey.FromNative(meta->CombatOverrideList),
                CompanionKeys(meta->Packages, meta->PackageCount), CompanionKeys(meta->Keywords, meta->KeywordCount),
                Call.Copy<Native.NpcFactionMembership>(meta->Factions, meta->FactionCount)
                    .Select(f => new NpcFaction(FormKey.Required(f.Faction, "companion NPC faction"), f.Rank)).ToArray(),
                Call.Copy<Native.CompanionAvProp>(meta->Properties, meta->PropertyCount)
                    .Select(p => new CompanionAvProperty(FormKey.Required(p.ActorValue, "companion AV property"), p.Value)).ToArray());
        }
        finally { RadicleNative.NpcCompanionMetadataFree(meta); }
    }

    private static NpcTemplateSourceResult SourceOf(Native.NpcTemplateSource source) =>
        new(FormKey.Required(source.Source, "NPC template source"), source.Reason, source.Hops,
            source.HasBlocker == 0 ? null : FormKey.FromNative(source.Blocker));

    private static FormKey[] RequiredKeys(IntPtr items, nuint count) =>
        Call.Copy<Native.FormKey>(items, count).Select(key => FormKey.Required(key, "NPC form list entry")).ToArray();

    private static FormKey[] CompanionKeys(IntPtr items, nuint count) =>
        Call.Copy<Native.FormKey>(items, count).Select(key => FormKey.Required(key, "companion metadata entry")).ToArray();

    private static CompanionAffinityConfigRecord ConfigOf(Native.CompanionAffinityConfig config) =>
        new(config.ThresholdHated, config.ThresholdDisliked, config.ThresholdNeutral, config.ThresholdLiked,
            config.ThresholdAdmired, config.ThresholdIdolized, config.ThresholdInfatuated, config.EventSizeSmall,
            config.EventSizeMedium, config.EventSizeLarge, config.EventSizeHuge, config.EventCooldownHours,
            config.CommandMaxDistance, config.GmstOverrideMask);

    private static Native.CompanionAffinityConfig NativeOf(CompanionAffinityConfigRecord config) => new()
    {
        ThresholdHated = config.ThresholdHated, ThresholdDisliked = config.ThresholdDisliked,
        ThresholdNeutral = config.ThresholdNeutral, ThresholdLiked = config.ThresholdLiked,
        ThresholdAdmired = config.ThresholdAdmired, ThresholdIdolized = config.ThresholdIdolized,
        ThresholdInfatuated = config.ThresholdInfatuated, EventSizeSmall = config.EventSizeSmall,
        EventSizeMedium = config.EventSizeMedium, EventSizeLarge = config.EventSizeLarge,
        EventSizeHuge = config.EventSizeHuge, EventCooldownHours = config.EventCooldownHours,
        CommandMaxDistance = config.CommandMaxDistance, GmstOverrideMask = config.GmstOverrideMask,
    };
}
