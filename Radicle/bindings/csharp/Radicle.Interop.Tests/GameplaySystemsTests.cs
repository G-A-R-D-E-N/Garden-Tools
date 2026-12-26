using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.GameplayFixture;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class GameplaySystemsTests
{
    private static byte[] Acbs(uint flags, short disposition, ushort bleedout)
    {
        var bytes = new byte[20];
        BitConverter.GetBytes(flags).CopyTo(bytes, 0);
        BitConverter.GetBytes(disposition).CopyTo(bytes, 12);
        BitConverter.GetBytes(bleedout).CopyTo(bytes, 16);
        return bytes;
    }

    private static byte[] Snam(uint id, sbyte rank) => U32(id).Concat(new[] { unchecked((byte)rank), (byte)0, (byte)0, (byte)0 }).ToArray();

    private static byte[] Bpnd(float damageMult, byte flags, byte partType, byte healthPercent, uint avifId,
        byte toHit, byte explChance, byte dismemberChance, byte segIndex)
    {
        var bytes = new byte[101];
        BitConverter.GetBytes(damageMult).CopyTo(bytes, 0);
        bytes[64] = flags;
        bytes[65] = partType;
        bytes[66] = healthPercent;
        BitConverter.GetBytes(avifId).CopyTo(bytes, 67);
        bytes[71] = toHit;
        bytes[72] = explChance;
        bytes[73] = dismemberChance;
        bytes[78] = segIndex;
        return bytes;
    }

    private static byte[] Aidt(byte[] head, uint warn, uint warnAttack, uint attack, byte[] tail)
    {
        var bytes = new byte[24];
        head.CopyTo(bytes, 0);
        BitConverter.GetBytes(warn).CopyTo(bytes, 8);
        BitConverter.GetBytes(warnAttack).CopyTo(bytes, 12);
        BitConverter.GetBytes(attack).CopyTo(bytes, 16);
        tail.CopyTo(bytes, 20);
        return bytes;
    }

    private static byte[] Spit(uint cost, uint flags, uint type, float charge, uint cast, uint target,
        float duration, float range) =>
        U32(cost, flags, type).Concat(F32(charge)).Concat(U32(cast, target)).Concat(F32(duration, range))
            .Concat(new byte[8]).ToArray();

    private static byte[] Enit(int value, uint flags, uint addiction, float chance, uint sound) =>
        U32(unchecked((uint)value), flags, addiction).Concat(F32(chance)).Concat(U32(sound)).ToArray();

    private static byte[] ArmoData(uint value, float weight, uint health) =>
        U32(value).Concat(F32(weight)).Concat(U32(health)).ToArray();

    private static byte[] Fnam(ushort rating) => BitConverter.GetBytes(rating).Concat(new byte[6]).ToArray();

    private static byte[] Venv(ushort start, ushort end, ushort radius, byte onlyStolen)
    {
        var bytes = new byte[10];
        BitConverter.GetBytes(start).CopyTo(bytes, 0);
        BitConverter.GetBytes(end).CopyTo(bytes, 2);
        BitConverter.GetBytes(radius).CopyTo(bytes, 4);
        bytes[8] = onlyStolen;
        return bytes;
    }

    private static string Fixture(TempDirectory temp, string name = "Base.esm") => temp.Write(name, Build(1, Array.Empty<string>(),
        Top("ECZN", new Rec("ECZN", 0xA00, new[]
        {
            ("EDID", Z("ZoneRich")), ("DATA", U32(0xA01, 0xA02).Concat(new byte[] { 2, 10, 0x0B, 40 }).ToArray()),
        }), new Rec("ECZN", 0xA03, new[] { ("EDID", Z("ZonePlain")), ("DATA", U32(0, 0).Concat(new byte[] { 0, 5, 0, 0 }).ToArray()) })),
        Top("TRNS", new Rec("TRNS", 0xA10, new[] { ("EDID", Z("Anchor")), ("DATA", F32(1, 2, 3, 0.1f, 0.2f, 0.3f, 1.5f, 10, 200).ToArray()) }),
            new Rec("TRNS", 0xA11, new[] { ("EDID", Z("AnchorShort")), ("DATA", F32(9, 8, 7, 0, 0, 0, 1).ToArray()) })),
        Top("AVIF", new Rec("AVIF", 0x930, new[]
        {
            ("EDID", Z("CA_affinity")), ("FULL", Z("Companion Affinity")), ("DESC", Z("Tracks companion approval")),
            ("ANAM", Z("AFF")), ("AVFL", U32(0x404)), ("NAM0", U32(8)), ("NAM1", F32(0)), ("ENUM", Z("Neutral")), ("ENUM", Z("Idolized")),
        })),
        Top("GMST",
            new Rec("GMST", 0xB00, new[] { ("EDID", Z("fCompanionAffinityIdolized")), ("DATA", F32(900)) }),
            new Rec("GMST", 0xB01, new[] { ("EDID", Z("fCompanionAffinityHated")), ("DATA", F32(-500)) }),
            new Rec("GMST", 0xB02, new[] { ("EDID", Z("fCommandModeMaxDistance")), ("DATA", F32(3000)) }),
            new Rec("GMST", 0xB03, new[] { ("EDID", Z("fVATSMaxChance")), ("DATA", F32(95)) }),
            new Rec("GMST", 0xB04, new[] { ("EDID", Z("fVATSCritDamageMult")), ("DATA", F32(2.5f)) }),
            new Rec("GMST", 0xB05, new[] { ("EDID", Z("fSneakAttackMult")), ("DATA", F32(3.5f)) }),
            new Rec("GMST", 0xB06, new[] { ("EDID", Z("fBarterMax")), ("DATA", F32(3.5f)) }),
            new Rec("GMST", 0xB07, new[] { ("EDID", Z("fBarterSellMax")), ("DATA", F32(0.8f)) }),
            new Rec("GMST", 0xB08, new[] { ("EDID", Z("iTestSetting")), ("DATA", U32(42)) }),
            new Rec("GMST", 0xB09, new[] { ("EDID", Z("fTestFloat")), ("DATA", F32(2.25f)) }),
            new Rec("GMST", 0xB0A, new[] { ("EDID", Z("sTestString")), ("DATA", Z("hello")) }),
            new Rec("GMST", 0xB0B, new[] { ("EDID", Z("bTestBool")), ("DATA", U32(1)) })),
        Top("GLOB",
            new Rec("GLOB", 0xB20, new[] { ("EDID", Z("HC_Rule_DamageMult")), ("FLTV", F32(1.75f)) }),
            new Rec("GLOB", 0xB21, new[] { ("EDID", Z("HC_AdrenalineKills")), ("FLTV", F32(5)) })),
        Top("KYWD",
            new Rec("KYWD", 0xC11, new[] { ("EDID", Z("ActorTypeCompanion")) }),
            new Rec("KYWD", 0xC20, new[] { ("EDID", Z("HC_DiseaseCure")) }),
            new Rec("KYWD", 0xC21, new[] { ("EDID", Z("ObjectTypeWater")) }),
            new Rec("KYWD", 0xC22, new[] { ("EDID", Z("HC_Caffeinated")) }),
            new Rec("KYWD", 0xC01, new[] { ("EDID", Z("IsPowerArmorFrame")) }),
            new Rec("KYWD", 0xC02, new[] { ("EDID", Z("ArmorTypePower")) }),
            new Rec("KYWD", 0xC03, new[] { ("EDID", Z("DLC01WorkbenchRobot")) }),
            new Rec("KYWD", 0xC04, new[] { ("EDID", Z("WorkshopPowerConnection")) })),
        Top("FACT",
            new Rec("FACT", 0xD10, new[] { ("EDID", Z("CurrentCompanionFaction")) }),
            new Rec("FACT", 0xD44, new[] { ("DATA", U32(0x4000)), ("VENC", U32(0xD43)), ("VENV", Venv(8, 20, 512, 1)) })),
        Top("NPC_", new Rec("NPC_", 0xD20, new[]
        {
            ("EDID", Z("CompanionPiper")), ("ACBS", Acbs(0x40000822, 35, 15)),
            ("AIDT", Aidt(new byte[] { 1, 2, 3, 4, 5, 6, 7, 8 }, 100, 200, 300, new byte[] { 9 })),
            ("VTCK", U32(0xD30)), ("CNAM", U32(0xD31)), ("DOFT", U32(0xD32)), ("SPOR", U32(0xD33)), ("ECOR", U32(0xD34)),
            ("PTRN", U32(0xA10)), ("PKID", U32(0xD35)), ("KWDA", U32(0xC11)), ("SNAM", Snam(0xD10, 2)),
            ("PRPS", U32(0x930).Concat(F32(250)).ToArray()),
        }), new Rec("NPC_", 0xD45, new[] { ("EDID", Z("VendorNpc")), ("SNAM", Snam(0xD44, 0)) }),
            new Rec("NPC_", 0xD46, new[] { ("EDID", Z("PlainNpc")), ("ACBS", Acbs(0, 0, 0)) })),
        Top("BPTD", new Rec("BPTD", 0xE10, new[]
        {
            ("BPTN", Z("Head")), ("BPNN", Z("HEAD")), ("BPNT", Z("VATS_Head")),
            ("BPND", Bpnd(2.0f, 0x2B, 1, 30, 0x899, 65, 40, 10, 2)),
            ("BPTN", Z("Root")), ("BPNN", Z("NPC Root")), ("BPND", Bpnd(1.0f, 0, 18, 100, 0, 0, 0, 0, 0)),
        })),
        Top("SPEL",
            new Rec("SPEL", 0xE30, new[] { ("EDID", Z("HC_Disease_Infection")), ("SPIT", Spit(0, 1, 1, 0.5f, 2, 3, 4, 5)), ("EFID", U32(0x900)), ("EFID", U32(0x901)) }),
            new Rec("SPEL", 0xE31, new[] { ("EDID", Z("HC_Adrenaline_Spell")), ("SPIT", Spit(10, 0, 4, 0, 1, 1, 0, 0)) })),
        Top("ALCH",
            new Rec("ALCH", 0xE40, new[] { ("EDID", Z("Antibiotics")), ("DATA", F32(0.1f)), ("ENIT", Enit(75, 0x10000, 0, 0, 0x910)), ("KWDA", U32(0xC20)), ("EFID", U32(0x902)) }),
            new Rec("ALCH", 0xE41, new[] { ("EDID", Z("NukaColaQuantum")), ("DATA", F32(1)), ("ENIT", Enit(50, 0x2, 0, 0, 0)), ("KWDA", U32(0xC21, 0xC22)) })),
        Top("RACE", new Rec("RACE", 0xE50, new[] { ("EDID", Z("PowerArmorRace")), ("KWDA", U32(0xC01)) })),
        Top("ARMO",
            new Rec("ARMO", 0xE20, new[] { ("EDID", Z("Armor_T60_Torso")), ("RNAM", U32(0xE50)), ("DATA", ArmoData(200, 20, 350)), ("FNAM", Fnam(180)), ("BOD2", U32(1 << 11)), ("KWDA", U32(0xC02)) }),
            new Rec("ARMO", 0xE21, new[] { ("EDID", Z("Armor_Power_Frame")), ("RNAM", U32(0xE50)), ("KWDA", U32(0xC01)) }),
            new Rec("ARMO", 0xE22, new[] { ("EDID", Z("Armor_Leather_ArmLeft")), ("DATA", ArmoData(15, 2.5f, 0)), ("FNAM", Fnam(8)) })),
        Top("COBJ",
            new Rec("COBJ", 0xE60, new[] { ("EDID", Z("co_DLC01_RobotWorkbench")), ("BNAM", U32(0xC03)), ("CNAM", U32(0xE40)), ("NAM1", BitConverter.GetBytes((ushort)1)), ("FVPA", U32(0x900, 4, 0x901, 2)) }),
            new Rec("COBJ", 0xE61, new[] { ("EDID", Z("co_DLC02_WorkshopCage_Deathclaw")), ("FNAM", U32(0xC04)), ("FVPA", U32(0x900, 6)) })),
        Top("ACTI",
            new Rec("ACTI", 0xE62, new[] { ("EDID", Z("DLC05WorkshopLogicGateAND")), ("KWDA", U32(0xC04)) }),
            new Rec("ACTI", 0xE63, new[] { ("EDID", Z("DLC06OverseerDeskExperiment")) })),
        Top("MISC", new Rec("MISC", 0xE70, new[] { ("FULL", Z("Stimpak Case")), ("DATA", U32(50).Concat(F32(1.5f)).ToArray()) })),
        Top("CONT", new Rec("CONT", 0xE72, new[] { ("FULL", Z("Vendor Chest")), ("CNTO", U32(0xE70, 3)) })),
        Top("REFR", new Rec("REFR", 0xD43, new[] { ("NAME", U32(0xE72)), ("XLOC", new byte[] { 50 }), ("XOWN", U32(0xD44)) }))));

    private static FormKey K(uint id) => new("Base.esm", id);

    [Fact]
    public void EncounterZoneAndTransformReadStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var zone = env.EncounterZone(env.Winner(K(0xA00))!.Value);
        Assert.Equal(K(0xA00), zone.Zone);
        Assert.Equal(K(0xA01), zone.Owner);
        Assert.Equal(K(0xA02), zone.Location);
        Assert.Equal((sbyte)2, zone.Rank);
        Assert.Equal((sbyte)10, zone.MinLevel);
        Assert.Equal((sbyte)40, zone.MaxLevel);
        Assert.Equal((byte)0x0B, zone.Flags);
        Assert.True(zone.NeverResets);
        Assert.True(zone.MatchPcBelowMin);
        Assert.False(zone.DisableCombatBoundary);
        Assert.True(zone.IsWorkshop);
        var plain = env.EncounterZone(env.Winner(K(0xA03))!.Value);
        Assert.Null(plain.Owner);
        Assert.Null(plain.Location);
        Assert.False(plain.NeverResets);
        var anchor = env.TransformRecord(env.Winner(K(0xA10))!.Value);
        Assert.Equal(K(0xA10), anchor.Form);
        Assert.Equal(1f, anchor.PositionX);
        Assert.Equal(2f, anchor.PositionY);
        Assert.Equal(3f, anchor.PositionZ);
        Assert.Equal(0.1f, anchor.RotationX);
        Assert.Equal(1.5f, anchor.Scale);
        Assert.Equal(10f, anchor.ZoomMin);
        Assert.Equal(200f, anchor.ZoomMax);
        var shortAnchor = env.TransformRecord(env.Winner(K(0xA11))!.Value);
        Assert.Equal(9f, shortAnchor.PositionX);
        Assert.Equal(1f, shortAnchor.Scale);
        Assert.Null(shortAnchor.ZoomMin);
        Assert.Null(shortAnchor.ZoomMax);
    }

    [Fact]
    public void NpcAiBehaviorAndCompanionMetadataReadStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var behavior = env.NpcAiBehavior(env.Winner(K(0xD20))!.Value);
        Assert.Equal(K(0xD20), behavior.Npc);
        Assert.Equal(0x40000822u, behavior.ConfigurationFlags);
        Assert.Equal((short)35, behavior.DispositionBase);
        Assert.Equal((ushort)15, behavior.BleedoutOverride);
        Assert.True(behavior.Essential);
        Assert.True(behavior.Unique);
        Assert.True(behavior.ProtectedActor);
        Assert.True(behavior.NoBleedoutRecovery);
        Assert.True(behavior.AffectsStealthMeter);
        Assert.False(behavior.PlayerProtected);
        Assert.False(behavior.Invulnerable);
        Assert.Equal(K(0xA10), behavior.PreviewTransform);
        Assert.Equal(new NpcAiDataRecord(1, 2, 3, 4, 5, 6, 7, 8, 100, 200, 300, 9), behavior.Ai);
        var plain = env.NpcAiBehavior(env.Winner(K(0xD46))!.Value);
        Assert.Null(plain.Ai);
        Assert.Null(plain.PreviewTransform);
        Assert.True(plain.AffectsStealthMeter);
        var meta = env.NpcCompanionMetadata(env.Winner(K(0xD20))!.Value);
        Assert.Equal(K(0xD20), meta.Npc);
        Assert.Equal(0x40000822u, meta.AcbsFlags);
        Assert.True(meta.Essential);
        Assert.True(meta.Unique);
        Assert.True(meta.ProtectedActor);
        Assert.True(meta.NoBleedoutRecovery);
        Assert.False(meta.Invulnerable);
        Assert.False(meta.IsGhost);
        Assert.True(meta.IsCompanionCandidate);
        Assert.Equal(K(0xD30), meta.VoiceType);
        Assert.Equal(K(0xD31), meta.ClassForm);
        Assert.Equal(K(0xD32), meta.DefaultOutfit);
        Assert.Equal(K(0xD33), meta.SpectatorOverrideList);
        Assert.Equal(K(0xD34), meta.CombatOverrideList);
        Assert.Equal(new[] { K(0xD35) }, meta.Packages);
        Assert.Equal(new[] { K(0xC11) }, meta.Keywords);
        Assert.Equal(new[] { new NpcFaction(K(0xD10), 2) }, meta.Factions);
        Assert.Equal(new[] { new CompanionAvProperty(K(0x930), 250f) }, meta.Properties);
    }

    [Fact]
    public void ActorValueInfoReadsNamesFlagsAndEnumNames()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var av = env.ActorValueInfo(env.Winner(K(0x930))!.Value);
        Assert.Equal(K(0x930), av.FormKey);
        Assert.Equal("Companion Affinity", av.FullName.Text);
        Assert.Equal("Tracks companion approval", av.Description.Text);
        Assert.Equal("AFF", av.Abbreviation);
        Assert.Equal(0x404u, av.Flags);
        Assert.Equal(8u, av.AvType);
        Assert.Equal(0f, av.DefaultValue);
        Assert.Equal(new[] { "Neutral", "Idolized" }, av.EnumNames);
    }

    [Fact]
    public void CompanionAndVatsConfigsAndCurvesMatchNative()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var affinity = env.CompanionAffinityConfig();
        Assert.Equal(900f, affinity.ThresholdIdolized);
        Assert.Equal(-500f, affinity.ThresholdHated);
        Assert.Equal(3000f, affinity.CommandMaxDistance);
        Assert.NotEqual(0u, affinity.GmstOverrideMask);
        Assert.Equal(CompanionAffinityTier.Idolized, env.ClassifyCompanionAffinity(950f, affinity));
        Assert.Equal(CompanionAffinityTier.Hated, env.ClassifyCompanionAffinity(-600f, affinity));
        var vats = env.VatsConfig();
        Assert.Equal(95f, vats.MaxChance);
        Assert.Equal(2.5f, vats.CritDamageMult);
        Assert.NotEqual(0u, vats.GmstOverrideMask);
        var hit = env.VatsHitChance(vats, 1000f, 500f, 65f, 5, 1.0f);
        Assert.True(hit > 65f && hit <= 95f);
        Assert.Equal(0f, env.VatsHitChance(vats, 1000f, 9999f, 65f, 5, 1.0f));
        Assert.Equal(20f, env.VatsApCost(vats, 25f, 0.8f, false));
        Assert.Equal(20f, env.VatsCritFill(vats, 10, 1.0f));
        Assert.Equal(200f, env.VatsLimbDamage(vats, 40f, 2.0f, true, 1.0f));
        var parts = env.VatsBodyParts(env.Winner(K(0xE10))!.Value);
        Assert.Equal(K(0xE10), parts.Bptd);
        Assert.Equal(2, parts.Parts.Count);
        var head = parts.Parts[0];
        Assert.Equal("Head", head.Name.Text);
        Assert.Equal("HEAD", head.PartNode);
        Assert.Equal("VATS_Head", head.VatsTarget);
        Assert.True(head.HasData);
        Assert.Equal(2.0f, head.DamageMult);
        Assert.Equal((byte)0x2B, head.Flags);
        Assert.Equal((byte)65, head.ToHitChance);
        Assert.True(head.Severable);
        Assert.True(head.HitReaction);
        Assert.True(head.Explodable);
        Assert.True(head.OnCripple);
        Assert.True(head.IsVatsTargetable);
        Assert.False(parts.Parts[1].IsVatsTargetable);
    }

    [Fact]
    public void CombatGrenadeConfigReadsOverridesAndEngineDefaults()
    {
        using var temp = new TempDirectory();
        var defaultsPlugin = temp.Write("Defaults.esm", Build(1, Array.Empty<string>(),
            Top("GMST", new Rec("GMST", 0xB20, new[] { ("EDID", Z("fUnrelatedSetting")), ("DATA", F32(3.0f)) }))));
        using (var env = RadicleEnvironment.Load(new[] { defaultsPlugin }))
        {
            var cfg = env.CombatGrenadeConfig();
            Assert.Equal(0.0f, cfg.ThrowChanceMin);
            Assert.Equal(0.05f, cfg.ThrowChanceMax);
            Assert.Equal(7.5f, cfg.ThrowDelay);
            Assert.Equal(5.0f, cfg.ThrowGroupDelay);
            Assert.Equal(512.0f, cfg.ThrowMinimumRange);
            Assert.Equal(2.5f, cfg.ThrowUnreachableDelay);
            Assert.Equal(512.0f, cfg.InventoryEquipRange);
            Assert.Equal(0u, cfg.GmstOverrideMask);
        }

        var overridePlugin = temp.Write("Overrides.esm", Build(1, Array.Empty<string>(),
            Top("GMST",
                new Rec("GMST", 0xB21, new[] { ("EDID", Z("fCombatRangedGrenadeThrowDelay")), ("DATA", F32(9.0f)) }),
                new Rec("GMST", 0xB22, new[] { ("EDID", Z("fCombatInventoryGrenadeEquipRange")), ("DATA", F32(640.0f)) }))));
        using (var env = RadicleEnvironment.Load(new[] { overridePlugin }))
        {
            var cfg = env.CombatGrenadeConfig();
            Assert.Equal(9.0f, cfg.ThrowDelay);
            Assert.Equal(640.0f, cfg.InventoryEquipRange);
            Assert.Equal(2.5f, cfg.ThrowUnreachableDelay);
            Assert.Equal((1u << 2) | (1u << 6), cfg.GmstOverrideMask);
        }
    }

    [Fact]
    public void CombatSurvivalSpellAndConsumableReadStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var combat = env.CombatSneakTuning();
        Assert.Equal(3.5f, combat.SneakAttackMult);
        Assert.Equal(1u, combat.GmstFoundCount);
        Assert.Equal(1u, combat.PresentMask);
        var survival = env.SurvivalTuning();
        Assert.Equal(1.75f, survival.PlayerDamageMult);
        Assert.Equal(5f, survival.AdrenalineKills);
        Assert.Equal(2u, survival.GlobalsFoundCount);
        Assert.Equal(513u, survival.PresentMask);
        var disease = env.SpellDiseaseInfo(env.Winner(K(0xE30))!.Value);
        Assert.Equal(K(0xE30), disease.Spell);
        Assert.True(disease.IsDisease);
        Assert.False(disease.IsAddiction);
        Assert.Equal(2u, disease.EffectCount);
        Assert.Equal(1u, disease.SpitFlags);
        Assert.Equal(0.5f, disease.ChargeTime);
        Assert.Equal(5f, disease.Range);
        var adrenaline = env.SpellDiseaseInfo(env.Winner(K(0xE31))!.Value);
        Assert.True(adrenaline.IsAdrenaline);
        Assert.False(adrenaline.IsDisease);
        var antibiotics = env.ConsumableSurvivalInfo(env.Winner(K(0xE40))!.Value);
        Assert.True(antibiotics.IsMedicine);
        Assert.True(antibiotics.IsDiseaseCure);
        Assert.False(antibiotics.IsFood);
        Assert.Equal(75, antibiotics.Value);
        Assert.Equal(0.1f, antibiotics.Weight);
        Assert.Equal(1u, antibiotics.EffectCount);
        Assert.Equal(K(0x910), antibiotics.UseSound);
        Assert.Null(antibiotics.Addiction);
        var nuka = env.ConsumableSurvivalInfo(env.Winner(K(0xE41))!.Value);
        Assert.True(nuka.IsFood);
        Assert.True(nuka.IsDrink);
        Assert.True(nuka.IsCaffeinated);
        Assert.Equal(50, nuka.Value);
        Assert.Null(nuka.UseSound);
    }

    [Fact]
    public void PowerArmorAndDlcSettlementReadStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var race = env.PowerArmorRaceInfo(env.Winner(K(0xE50))!.Value);
        Assert.True(race.IsPowerArmorRace);
        Assert.True(race.HasFusionCoreSlot);
        Assert.Equal(1u, race.KeywordCount);
        var torso = env.PowerArmorPieceInfo(env.Winner(K(0xE20))!.Value);
        Assert.True(torso.IsPowerArmor);
        Assert.False(torso.IsFrame);
        Assert.Equal(PowerArmorSlot.Torso, torso.Slot);
        Assert.Equal(350u, torso.Health);
        Assert.Equal(180u, torso.ArmorRating);
        Assert.Equal(200u, torso.Value);
        Assert.Equal(20f, torso.Weight);
        Assert.Equal((1u << 11), torso.BipedFlags);
        Assert.Equal(K(0xE50), torso.Race);
        var frame = env.PowerArmorPieceInfo(env.Winner(K(0xE21))!.Value);
        Assert.True(frame.IsPowerArmor);
        Assert.True(frame.IsFrame);
        Assert.Equal(PowerArmorSlot.Frame, frame.Slot);
        Assert.False(env.PowerArmorPieceInfo(env.Winner(K(0xE22))!.Value).IsPowerArmor);
        var bench = env.DlcSettlementClassification(env.Winner(K(0xE60))!.Value);
        Assert.Equal(DlcSettlementPack.Automatron, bench.Pack);
        Assert.Equal(DlcSettlementCategory.RobotBench, bench.Category);
        Assert.Equal(2u, bench.ComponentCount);
        Assert.Equal((ushort)1, bench.CreatedCount);
        Assert.Equal(K(0xC03), bench.WorkbenchKeyword);
        Assert.Equal(K(0xE40), bench.CreatedObject);
        var cage = env.DlcSettlementClassification(env.Winner(K(0xE61))!.Value);
        Assert.Equal(DlcSettlementPack.WastelandWorkshop, cage.Pack);
        Assert.Equal(DlcSettlementCategory.Cage, cage.Category);
        Assert.True(cage.IsPowered);
        var gate = env.DlcSettlementClassification(env.Winner(K(0xE62))!.Value);
        Assert.Equal(DlcSettlementPack.Contraptions, gate.Pack);
        Assert.Equal(DlcSettlementCategory.LogicGate, gate.Category);
        Assert.True(gate.IsPowered);
        var desk = env.DlcSettlementClassification(env.Winner(K(0xE63))!.Value);
        Assert.Equal(DlcSettlementPack.VaultTec, desk.Pack);
        Assert.Equal(DlcSettlementCategory.VaultExperiment, desk.Category);
    }

    [Fact]
    public void BarterVendorAndGameSettingsReadStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var config = env.BarterCurveConfig();
        Assert.Equal(3.5f, config.BarterMax);
        Assert.Equal(0.8f, config.BarterSellMax);
        Assert.Equal(2u, config.OverriddenCount);
        var quote = env.BarterEvaluatePrices(config, 100f, 10f, 1f, 1f);
        Assert.Equal(2.0f, quote.BuyMultiplier);
        Assert.Equal(200u, quote.BuyPrice);
        Assert.Equal(50u, quote.SellPrice);
        var vendor = env.VendorInfo(env.Winner(K(0xD45))!.Value);
        Assert.True(vendor.IsVendor);
        Assert.Equal(K(0xD44), vendor.VendorFaction);
        Assert.Equal(K(0xD43), vendor.MerchantContainerRef);
        Assert.Equal(K(0xE72), vendor.MerchantContainerBase);
        Assert.Equal(((ushort)8, (ushort)20, (ushort)512), vendor.Hours);
        Assert.True(vendor.OnlyBuysStolen);
        Assert.False(vendor.NotBuySell);
        var integer = env.GameSettingByEditorId("iTestSetting");
        Assert.NotNull(integer);
        Assert.Equal(GameSettingKind.Int, integer!.Kind);
        Assert.Equal(42, integer.IntValue);
        Assert.True(integer.HasData);
        var floating = env.GameSettingByEditorId("fTestFloat");
        Assert.Equal(GameSettingKind.Float, floating!.Kind);
        Assert.Equal(2.25f, floating.FloatValue);
        var text = env.GameSettingByEditorId("sTestString");
        Assert.Equal(GameSettingKind.String, text!.Kind);
        Assert.Equal("hello", text.StringValue.Text);
        var boolean = env.GameSettingByEditorId("bTestBool");
        Assert.Equal(GameSettingKind.Bool, boolean!.Kind);
        Assert.True(boolean.BoolValue);
        Assert.Null(env.GameSettingByEditorId("iMissingSetting"));
        Assert.Equal("fBarterMax", env.GameSetting(env.Winner(K(0xB06))!.Value).EditorId);
    }

    [Fact]
    public void WrongSignatureRecordsAreRejected()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var misc = env.Winner(K(0xE70))!.Value;
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.EncounterZone(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.TransformRecord(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.NpcAiBehavior(misc)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.ActorValueInfo(misc)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.VatsBodyParts(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.SpellDiseaseInfo(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.PowerArmorRaceInfo(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.PowerArmorPieceInfo(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.DlcSettlementClassification(misc)).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.VendorInfo(misc)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.GameSetting(misc)).Status);
    }

    private static byte[] ExeWithFloatSetting(string name, float value)
    {
        var exe = new byte[0xA00];
        void Put(int at, byte[] bytes) => bytes.CopyTo(exe, at);
        void U16At(int at, ushort v) => Put(at, BitConverter.GetBytes(v));
        void U32At(int at, uint v) => Put(at, BitConverter.GetBytes(v));
        void U64At(int at, ulong v) => Put(at, BitConverter.GetBytes(v));
        const ulong address = 0x140001000;
        U16At(0, 0x5A4D);
        U32At(0x3C, 0x40);
        U32At(0x40, 0x4550);
        U16At(0x46, 1);
        U16At(0x54, 0x70);
        U16At(0x58, 0x20B);
        U64At(0x58 + 24, 0x140000000);
        U32At(0xC8 + 8, 0x800);
        U32At(0xC8 + 12, 0x1000);
        U32At(0xC8 + 16, 0x800);
        U32At(0xC8 + 20, 0x200);
        U32At(0xC8 + 36, 0x40000040);
        Put(0x200 + 16, Z(".?AV?$SettingT@VGameSettingCollection@@@@"));
        U32At(0x280, 1);
        U32At(0x280 + 12, 0x1000);
        U32At(0x280 + 20, 0x1080);
        U64At(0x2A0, address + 0x80);
        U64At(0x700, address + 0xA8);
        U32At(0x708, BitConverter.SingleToUInt32Bits(value));
        U64At(0x710, address + 0x200);
        Put(0x400, Z(name));
        return exe;
    }

    [Fact]
    public void GameSettingOrEngineDefaultReadsTheExeBesideTheDataFolder()
    {
        using var temp = new TempDirectory();
        temp.Write("Fallout4.exe", ExeWithFloatSetting("fMadeUpRange", 2.5f));
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp, "Data/Base.esm") });
        var setting = env.GameSettingOrEngineDefault("fMadeUpRange");
        Assert.NotNull(setting);
        Assert.Equal(GameSettingSource.EngineDefault, setting!.Source);
        Assert.Equal(GameSettingKind.Float, setting.Kind);
        Assert.Equal(2.5f, setting.FloatValue);
        Assert.Equal(new FormKey(string.Empty, 0), setting.Record);
        Assert.Null(env.GameSettingByEditorId("fMadeUpRange"));
    }

    [Fact]
    public void GameSettingByEditorIdRejectsANullEditorId()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        Assert.Throws<ArgumentNullException>(() => env.GameSettingByEditorId(null!));
    }

    [Fact]
    public void LocalizedWrappersResolveThroughStringTables()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Localized.esp", Build(0x81, Array.Empty<string>(),
            Top("AVIF", new Rec("AVIF", 0x930, new[]
            {
                ("EDID", Z("LocValue")), ("FULL", U32(0x11)), ("DESC", U32(0x12)), ("ANAM", Z("LOC")),
            })),
            Top("BPTD", new Rec("BPTD", 0xE10, new[] { ("BPTN", U32(0x13)) })),
            Top("GMST", new Rec("GMST", 0xB10, new[] { ("EDID", Z("sLocalizedSetting")), ("DATA", U32(0x14)) }))));
        temp.Write("Localized_en.STRINGS", StringsWriter.Table((0x11, "Localized name"), (0x13, "Localized part"), (0x14, "Localized setting")));
        temp.Write("Localized_en.DLSTRINGS", StringsWriter.LengthPrefixedTable(0x12, "Localized description"));
        using var env = RadicleEnvironment.Load(new[] { path });
        using var tables = StringTables.Load(env, temp.Path);
        var key = new FormKey("Localized.esp", 0x930);
        var av = env.ActorValueInfo(env.Winner(key)!.Value, tables);
        Assert.Equal("Localized name", av.FullName.Text);
        Assert.Equal("Localized description", av.Description.Text);
        Assert.Equal(NameKind.StringId, av.FullName.Kind);
        Assert.Equal(0x11u, av.FullName.StringId);
        Assert.Null(env.ActorValueInfo(env.Winner(key)!.Value).FullName.Text);
        var part = Assert.Single(env.VatsBodyParts(env.Winner(new FormKey("Localized.esp", 0xE10))!.Value, tables).Parts);
        Assert.Equal("Localized part", part.Name.Text);
        var gmstKey = new FormKey("Localized.esp", 0xB10);
        Assert.Equal("Localized name", tables.Lookup(0, StringTables.SourceFor("AVIF", "FULL"), 0x11) is { } b
            ? System.Text.Encoding.UTF8.GetString(b) : null);
        Assert.Equal("Localized description", tables.Lookup(0, StringTables.SourceFor("AVIF", "DESC"), 0x12) is { } d
            ? System.Text.Encoding.UTF8.GetString(d) : null);
        Assert.Equal("Localized part", tables.Lookup(0, StringTables.SourceFor("BPTD", "BPTN"), 0x13) is { } p
            ? System.Text.Encoding.UTF8.GetString(p) : null);
        Assert.Equal("sLocalizedSetting", env.GameSetting(env.Winner(gmstKey)!.Value).EditorId);
        Assert.Equal(GameSettingKind.String, env.GameSettingByEditorId("sLocalizedSetting", tables)!.Kind);
        Assert.Equal("Localized setting", env.GameSettingByEditorId("sLocalizedSetting", tables)!.StringValue.Text);
        Assert.Equal("Localized setting", env.GameSetting(env.Winner(gmstKey)!.Value, tables).StringValue.Text);
        Assert.Null(env.GameSettingByEditorId("sLocalizedSetting")!.StringValue.Text);
    }
}

public class DestructibleTests
{
    // Constraint: the managed surface has no scalar text getter, so the value checks live in the
// Constraint: native CApiDestructible test that reads the reloaded DEST/DSTD bytes; here the reloads are proved by the counted stage rows and the mutator statuses across a real write/read cycle.
    private static void CrudAndReload(string signature, string tag)
    {
        using var temp = new TempDirectory();
        var path = Path.Combine(temp.Path, signature + tag + ".esp");
        var percent = signature + "\\DestructionStageHealthPercent";
        FormKey key;

        using (var plugin = PluginFile.Create(signature + tag + ".esp"))
        {
            key = plugin.CreateRecord(signature, "Destr" + tag);
            Assert.Equal(DestructibleHeaderStatus.Updated, plugin.InsertDestructibleHeader(key));
            Assert.Equal(DestructibleHeaderStatus.Present, plugin.InsertDestructibleHeader(key));
            Assert.True(plugin.SetScalar(key, signature + "\\DestructionHealth", "750"));
            Assert.Equal(DestructibleStageStatus.Updated, plugin.InsertDestructibleStage(key, 0));
            Assert.Equal(DestructibleStageStatus.Updated, plugin.InsertDestructibleStage(key, 1));
            Assert.True(plugin.SetScalar(key, percent, "25", 0));
            Assert.True(plugin.SetScalar(key, percent, "60", 1));
            Assert.Equal(DestructibleStageMemberStatus.Updated,
                plugin.InsertDestructibleStageMember(key, 0, "DSTA"));
            Assert.Equal(2, plugin.FieldCount(key, percent));
            plugin.Write(path);
        }

        using (var plugin = PluginFile.Read(path))
        {
            Assert.Equal(2, plugin.FieldCount(key, percent));
            Assert.Equal(DestructibleStageStatus.Updated, plugin.RemoveDestructibleStage(key, 0));
            plugin.Write(path);
        }

        using (var plugin = PluginFile.Read(path))
        {
            Assert.Equal(1, plugin.FieldCount(key, percent));
            Assert.Equal(DestructibleHeaderStatus.Updated, plugin.RemoveDestructibleHeader(key));
            plugin.Write(path);
        }

        using (var plugin = PluginFile.Read(path))
        {
            Assert.Equal(0, plugin.FieldCount(key, percent));
            Assert.Equal(DestructibleStageStatus.HeaderMissing,
                plugin.InsertDestructibleStage(key, 0));
        }
    }

    [Fact]
    public void CreatesStagesAndReloadsOnTwoCarriers()
    {
        CrudAndReload("ARMO", "Two");
        CrudAndReload("ACTI", "Two");
    }

// Constraint: The fifteen DEST carriers the two-carrier test above does not reach. Before this, a carrier whose authoring rules or DEST slot differ could only regress silently. The whole-group read has to copy every stage member out of the plugin. If it returned the native pointers, an edit that reallocates the record would change an already-read snapshot, and a reload would disagree with what was read in memory.
    [Fact]
    public void WholeGroupReadCopiesEveryStageMemberAndSurvivesAnEditAndAReload()
    {
        using var temp = new TempDirectory();
        var path = Path.Combine(temp.Path, "GroupRead.esp");
        FormKey key;
        DestructibleGroup snapshot;

        using (var plugin = PluginFile.Create("GroupRead.esp"))
        {
            key = plugin.CreateRecord("ACTI", "GroupRead");
            Assert.Equal(DestructibleHeaderStatus.Updated, plugin.InsertDestructibleHeader(key));
            Assert.Equal(DestructibleStageStatus.Updated, plugin.InsertDestructibleStage(key, 0));
            Assert.Equal(DestructibleStageMemberStatus.Updated,
                plugin.InsertDestructibleStageMember(key, 0, "DSTA"));
            Assert.Equal(DestructibleStageStatus.Updated, plugin.InsertDestructibleStage(key, 1));
            Assert.Equal(DestructibleStageMemberStatus.Updated,
                plugin.InsertDestructibleStageMember(key, 1, "DMDL"));

            var read = plugin.ReadDestructibleGroup(key);
            Assert.True(read.Present);
            Assert.Equal(DestructibleStageStatus.Present, read.Status);
            snapshot = read.Group!;
            Assert.Equal(new DestructibleGroupHeader(0, 2, 0), snapshot.Header);
            Assert.Empty(snapshot.Resistances);
            Assert.Equal(new[] { "DSTD", "DSTA", "DSTF" }, Signatures(snapshot.Stages[0]));
            Assert.Equal(new[] { "DSTD", "DMDL", "DSTF" }, Signatures(snapshot.Stages[1]));
            Assert.Equal(new byte[20], snapshot.Stages[0].Members[0].Data);
            Assert.Equal(new byte[] { 0 }, snapshot.Stages[0].Members[1].Data);
            Assert.Empty(snapshot.Stages[0].Members[2].Data);

// Constraint: Removing a stage reallocates the record's subrecords, so a borrowed view would move here.
            Assert.Equal(DestructibleStageStatus.Updated, plugin.RemoveDestructibleStage(key, 0));
            Assert.Equal(new[] { "DSTD", "DSTA", "DSTF" }, Signatures(snapshot.Stages[0]));
            Assert.Equal(new byte[20], snapshot.Stages[0].Members[0].Data);

            var afterEdit = plugin.ReadDestructibleGroup(key);
            Assert.Equal((byte)1, afterEdit.Group!.Header.StageCount);
            Assert.Equal(new[] { "DSTD", "DMDL", "DSTF" }, Signatures(afterEdit.Group.Stages[0]));
            plugin.Write(path);
        }

        using (var plugin = PluginFile.Read(path))
        {
            var reloaded = plugin.ReadDestructibleGroup(key);
            Assert.True(reloaded.Present);
            Assert.Equal(new DestructibleGroupHeader(0, 1, 0), reloaded.Group!.Header);
            Assert.Single(reloaded.Group.Stages);
            Assert.Equal(new[] { "DSTD", "DMDL", "DSTF" }, Signatures(reloaded.Group.Stages[0]));
            Assert.Equal(new byte[20], reloaded.Group.Stages[0].Members[0].Data);
            Assert.Equal(new byte[] { 0 }, reloaded.Group.Stages[0].Members[1].Data);
        }
    }

    // A refusal must not hand back half a group, so the managed read reports a null group.
    [Fact]
    public void WholeGroupReadRefusesWithNoGroupWhenTheHeaderIsMissing()
    {
        using var plugin = PluginFile.Create("GroupReadMissing.esp");
        var key = plugin.CreateRecord("ACTI", "GroupReadMissing");

        var read = plugin.ReadDestructibleGroup(key);

        Assert.False(read.Present);
        Assert.Equal(DestructibleStageStatus.HeaderMissing, read.Status);
        Assert.Null(read.Group);
    }

    private static string[] Signatures(DestructibleGroupStage stage) =>
        stage.Members.Select(member => member.Signature).ToArray();

    [Theory]
    [InlineData("ALCH")]
    [InlineData("AMMO")]
    [InlineData("BOOK")]
    [InlineData("CONT")]
    [InlineData("DOOR")]
    [InlineData("FLOR")]
    [InlineData("FURN")]
    [InlineData("INGR")]
    [InlineData("KEYM")]
    [InlineData("LIGH")]
    [InlineData("MISC")]
    [InlineData("MSTT")]
    [InlineData("NPC_")]
    [InlineData("TACT")]
    [InlineData("WEAP")]
    public void CrudAndReloadOnRemainingCarriers(string signature) =>
        CrudAndReload(signature, "Remaining");
}

public sealed class EffectRecordTests
{
    private static byte[] ImpactData() =>
        F32(0.25f).Concat(U32(2)).Concat(F32(15f, 8f)).Concat(U32(4)).Concat(new byte[] { 1, 3, 0, 0 }).ToArray();

    private static byte[] HazardData() =>
        U32(5).Concat(F32(10f, 20f, 30f, 40f)).Concat(U32(2, 0x801, 0, 0x801, 0)).Concat(F32(0.5f, 0.75f, 1.5f)).ToArray();

    private static RadicleEnvironment Load(TempDirectory directory) =>
        RadicleEnvironment.Load(new[]
        {
            directory.Write("Effects.esp", Build(0, Array.Empty<string>(),
                Top("IPCT", new Rec("IPCT", 0x800, new[] { ("EDID", Z("Impact")), ("MODL", Z("Effects\\Hit.nif")), ("DATA", ImpactData()), ("DNAM", U32(0x801)) })),
                Top("IPDS", new Rec("IPDS", 0x801, new[] { ("EDID", Z("Set")), ("PNAM", U32(0x800, 0)) })),
                Top("ARTO", new Rec("ARTO", 0x802, new[] { ("EDID", Z("Art")), ("MODL", Z("Art\\A.nif")), ("DNAM", U32(1)) }),
                            new Rec("ARTO", 0x804, new[] { ("EDID", Z("BadArt")), ("DNAM", new byte[] { 1, 1, 1 }) })),
                Top("HAZD", new Rec("HAZD", 0x803, new[] { ("EDID", Z("Hazard")), ("DNAM", HazardData()) })),
                Top("STAT", new Rec("STAT", 0x805, new[] { ("EDID", Z("Rock")) })))),
        });

    private static EffectRecord Decode(RadicleEnvironment env, uint id) =>
        env.DecodeEffectRecord(env.Winner(new FormKey("Effects.esp", id))!.Value);

    [Fact]
    public void DecodesAnImpactWithItsLinksAndText()
    {
        using var directory = new TempDirectory();
        using var env = Load(directory);
        var impact = Decode(env, 0x800);

        Assert.Equal("IPCT", impact.Signature);
        Assert.Equal("Impact", impact.EditorId);
        Assert.Equal(0.25, impact.Number("effect_duration"));
        Assert.Equal(15d, impact.Number("angle_threshold"));
        Assert.Equal(3d, impact.Number("impact_result"));
        Assert.Equal("Effects\\Hit.nif", impact.Texts["model"]);
        Assert.Equal(new FormKey("Effects.esp", 0x801), impact.Link("texture_set"));
        Assert.Null(impact.Link("hazard"));
    }

    [Fact]
    public void DecodesAnImpactDataSetArtObjectAndHazard()
    {
        using var directory = new TempDirectory();
        using var env = Load(directory);

        var set = Decode(env, 0x801);
        Assert.Equal("IPDS", set.Signature);
        Assert.Equal(new FormKey("Effects.esp", 0x800), set.Link("first"));

        var art = Decode(env, 0x802);
        Assert.Equal(1d, art.Number("art_type_raw"));
        Assert.Equal("Art\\A.nif", art.Texts["model"]);

        var hazard = Decode(env, 0x803);
        Assert.Equal(5d, hazard.Number("limit"));
        Assert.Equal(10d, hazard.Number("radius"));
        Assert.Equal(1.5, hazard.Number("taper_curve"));
        Assert.Equal(new FormKey("Effects.esp", 0x801), hazard.Link("spell"));
    }

    [Fact]
    public void RefusesAMalformedPayloadAndAForeignSignature()
    {
        using var directory = new TempDirectory();
        using var env = Load(directory);

        var malformed = Assert.Throws<RadicleException>(() => Decode(env, 0x804));
        Assert.Equal(Status.ParseError, malformed.Status);
        Assert.Contains("DNAM", malformed.Message);

        var foreign = Assert.Throws<RadicleException>(() => Decode(env, 0x805));
        Assert.Equal(Status.InvalidArgument, foreign.Status);
    }
}

public sealed class NifParticlesTests
{
    [Fact]
    public void ReadsEveryParticleBlockWithItsNamedFields()
    {
        var blocks = NifParticles.Read(NifFixtures.ParticleNif(2));

        Assert.Equal(3, blocks.Count);
        var scale = blocks[0];
        Assert.Equal(0, scale.Block);
        Assert.Equal("BSPSysScaleModifier", scale.Type);
        Assert.Equal("Mod", scale.Name);
        Assert.Equal(2500d, scale.Number("order"));
        Assert.Equal(2, scale.Ref("target"));
        Assert.Equal(1d, scale.Number("active"));
        Assert.Equal(new[] { 0d, 1d, 0.5d }, scale.Fields["scales"]);

        Assert.Equal("NiPSysPositionModifier", blocks[2].Type);
        Assert.Equal(-1, blocks[2].Ref("target"));
    }

    [Fact]
    public void RefusesALinkPastTheFile()
    {
        var error = Assert.Throws<RadicleException>(() => NifParticles.Read(NifFixtures.ParticleNif(9)));
        Assert.Contains("links to a block past the file", error.Message);
    }

    [Fact]
    public void RefusesAnEmptyBufferAndGarbage()
    {
        Assert.Throws<ArgumentException>(() => NifParticles.Read(ReadOnlySpan<byte>.Empty));
        Assert.Throws<RadicleException>(() => NifParticles.Read(Enumerable.Repeat((byte)7, 16).ToArray()));
    }
}
