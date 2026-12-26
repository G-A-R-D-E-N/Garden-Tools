using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class PerkEffectTests
{
    private const string Plugin = "Perks.esp";
    private static readonly string[] Masters = { "Master.esm" };

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey Quest = K(0x810);
    private static readonly Radicle.Interop.FormKey Ability = K(0x820);
    private static readonly Radicle.Interop.FormKey Perk = K(0x830);

    private static byte[] U8(params byte[] values) => values;

    private static byte[] U16(params ushort[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();

    private static byte[] HeaderData() => new byte[] { 0, 0, 1, 1, 0 };

    private static byte[] Ctda(ushort function)
    {
        var bytes = new byte[32];
        BitConverter.GetBytes(function).CopyTo(bytes, 8);
        BitConverter.GetBytes(-1).CopyTo(bytes, 28);
        return bytes;
    }

    private static byte[] Fixture() =>
        Build(0, Masters,
            Top("QUST", new Rec("QUST", 0x01000810, new[] { ("EDID", Z("RadicleQuest")) })),
            Top("SPEL", new Rec("SPEL", 0x01000820, new[] { ("EDID", Z("RadicleAbility")) })),
            Top("PERK", new Rec("PERK", 0x01000830, new[]
            {
                ("EDID", Z("RadiclePerk")),
                ("DATA", HeaderData()),
                ("PRKE", U8(0, 1, 0)),
                ("DATA", U32(0x01000810).Concat(U16(42)).ToArray()),
                ("PRKF", Array.Empty<byte>()),
                ("PRKE", U8(2, 1, 3)),
                ("DATA", U8(0x26, 1, 1)),
                ("PRKC", U8(0)),
                ("CTDA", Ctda(100)),
                ("EPFT", U8(1)),
                ("EPFD", F32(2.5f)),
                ("PRKF", Array.Empty<byte>()),
            })));

    private static PluginFile Open(TempDirectory temp) => PluginFile.Read(temp.Write(Plugin, Fixture()));

    [Fact]
    public void ReadsQuestAndEntryPointEffects()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        var effects = plugin.PerkEffects(Perk);
        Assert.Equal(2, effects.Count);

        Assert.Equal(PerkEffectKind.QuestStage, effects[0].Type);
        Assert.Equal(1, effects[0].Rank);
        Assert.Equal(Quest, effects[0].Quest);
        Assert.Equal(42, effects[0].QuestStage);

        Assert.Equal(PerkEffectKind.EntryPoint, effects[1].Type);
        Assert.Equal(0x26, effects[1].EntryPoint);
        Assert.Equal(1, effects[1].Function);
        Assert.Equal(1, effects[1].ConditionTabCount);
        var tab = Assert.Single(effects[1].Tabs);
        Assert.Equal(0, tab.RunOn);
        var condition = Assert.Single(tab.Conditions);
        Assert.Equal(100, condition.Function);
        Assert.Equal(-1, condition.Unknown3);
        Assert.Null(condition.Parameter1);
        Assert.Equal((byte?)1, effects[1].ParameterType);
        Assert.Equal(new byte[] { 0x00, 0x00, 0x20, 0x40 }, effects[1].Data);

        var error = Assert.Throws<RadicleException>(() => plugin.PerkEffects(Quest));
        Assert.Equal(Status.InvalidArgument, error.Status);
        error = Assert.Throws<RadicleException>(() => plugin.PerkEffects(K(0x999)));
        Assert.Equal(Status.NotFound, error.Status);
    }

    [Fact]
    public void WritesAddsAndRemovesEffectsAndConditions()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        var effects = plugin.PerkEffects(Perk).ToList();
        effects.Add(new PerkEffect
        {
            Type = PerkEffectKind.Ability,
            Rank = 2,
            Ability = Ability,
            Tabs = new[]
            {
                new PerkConditionTab
                {
                    RunOn = -1,
                    Conditions = new[]
                    {
                        new PerkCondition { Function = 77, Unknown3 = -1, Parameter1 = "Alias" },
                    },
                },
            },
        });

        Assert.True(plugin.SetPerkEffects(Perk, effects));
        Assert.False(plugin.SetPerkEffects(K(0x999), effects));
        var error = Assert.Throws<RadicleException>(() => plugin.SetPerkEffects(Quest, effects));
        Assert.Equal(Status.InvalidArgument, error.Status);
        error = Assert.Throws<RadicleException>(() => plugin.SetPerkEffects(Perk, new[]
        {
            new PerkEffect { Type = (PerkEffectKind)3 },
        }));
        Assert.Equal(Status.InvalidArgument, error.Status);

        var output = System.IO.Path.Combine(temp.Path, "saved", Plugin);
        System.IO.Directory.CreateDirectory(System.IO.Path.GetDirectoryName(output)!);
        plugin.Write(output);
        using var reloaded = PluginFile.Read(output);

        var read = reloaded.PerkEffects(Perk);
        Assert.Equal(3, read.Count);
        Assert.Equal(PerkEffectKind.Ability, read[2].Type);
        Assert.Equal(Ability, read[2].Ability);
        var tab = Assert.Single(read[2].Tabs);
        Assert.Equal(-1, tab.RunOn);
        var condition = Assert.Single(tab.Conditions);
        Assert.Equal(77, condition.Function);
        Assert.Equal("Alias", condition.Parameter1);

        Assert.True(reloaded.SetPerkEffects(Perk, Array.Empty<PerkEffect>()));
        Assert.Empty(reloaded.PerkEffects(Perk));
    }

// Constraint: Detects a regression where ConditionTabCount was copied from the caller instead of derived from Tabs.Count, which would let a mismatched caller drop the tab run.
    [Fact]
    public void DerivesConditionTabCountFromTabs()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetPerkEffects(Perk, new[]
        {
            new PerkEffect
            {
                Type = PerkEffectKind.EntryPoint,
                EntryPoint = 0x26,
                Function = 1,
                ConditionTabCount = 0,
                Tabs = new[]
                {
                    new PerkConditionTab
                    {
                        RunOn = 0,
                        Conditions = new[] { new PerkCondition { Function = 5, Unknown3 = -1 } },
                    },
                },
            },
        }));

        var output = System.IO.Path.Combine(temp.Path, "saved", Plugin);
        System.IO.Directory.CreateDirectory(System.IO.Path.GetDirectoryName(output)!);
        plugin.Write(output);
        using var reloaded = PluginFile.Read(output);
        var read = Assert.Single(reloaded.PerkEffects(Perk));
        Assert.Equal(1, read.ConditionTabCount);
        Assert.Single(read.Tabs);
    }

    [Fact]
    public void CreatesAPerkWithEffectsInOneCall()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        var created = plugin.CreatePerk("RadicleCreatedPerk", new[]
        {
            new PerkEffect
            {
                Type = PerkEffectKind.EntryPoint,
                EntryPoint = 0x3B,
                Function = 12,
                ParameterType = 2,
                EntryId = 0x0102,
                ButtonLabel = "Press",
                ScriptFlags = 1,
                Data = F32(1.5f),
            },
        });

        Assert.Equal(Plugin, created.Plugin);
        Assert.NotEqual(0u, created.LocalId);
        var read = Assert.Single(plugin.PerkEffects(created));
        Assert.Equal(PerkEffectKind.EntryPoint, read.Type);
        Assert.Equal(0x3B, read.EntryPoint);
        Assert.Equal("Press", read.ButtonLabel);
        Assert.Equal((ushort?)1, read.ScriptFlags);
        Assert.Equal(new byte[] { 0x00, 0x00, 0xC0, 0x3F }, read.Data);

        Assert.Throws<ArgumentNullException>(() => plugin.CreatePerk(null!));
        var error = Assert.Throws<RadicleException>(() => plugin.CreatePerk("RefusedPerk", new[]
        {
            new PerkEffect { Type = (PerkEffectKind)3 },
        }));
        Assert.Equal(Status.InvalidArgument, error.Status);
    }

    [Fact]
    public void EnvironmentPerkEffectsReadTheWinnerAndResolveKeysThroughTheLoadOrder()
    {
        using var temp = new TempDirectory();
        var basePath = temp.Write("Base.esm", Build(1, Array.Empty<string>(),
            Top("QUST", new Rec("QUST", 0x00000810, new[] { ("EDID", Z("EnvQuest")) })),
            Top("PERK", new Rec("PERK", 0x00000830, new[]
            {
                ("EDID", Z("EnvPerk")),
                ("DATA", HeaderData()),
                ("PRKE", U8(2, 1, 3)),
                ("DATA", U8(0x26, 1, 0)),
                ("EPFT", U8(1)),
                ("EPFD", F32(2.5f)),
                ("PRKF", Array.Empty<byte>()),
            }))));
        var patchPath = temp.Write("Patch.esp", Build(0, new[] { "Base.esm" },
            Top("SPEL", new Rec("SPEL", 0x01000820, new[] { ("EDID", Z("EnvSpell")) })),
            Top("PERK", new Rec("PERK", 0x00000830, new[]
            {
                ("EDID", Z("EnvPerk")),
                ("DATA", HeaderData()),
                ("PRKE", U8(0, 1, 0)),
                ("DATA", U32(0x00000810).Concat(U16(42)).ToArray()),
                ("PRKF", Array.Empty<byte>()),
                ("PRKE", U8(1, 1, 0)),
                ("DATA", U32(0x01000820)),
                ("PRKF", Array.Empty<byte>()),
            }))));
        using var env = RadicleEnvironment.Load(new[] { basePath, patchPath });

        var effects = env.PerkEffects(new Radicle.Interop.FormKey("Base.esm", 0x830))!;
        Assert.Equal(2, effects.Count);
        Assert.Equal(PerkEffectKind.QuestStage, effects[0].Type);
        Assert.Equal(new Radicle.Interop.FormKey("Base.esm", 0x810), effects[0].Quest);
        Assert.Equal(42, effects[0].QuestStage);
        Assert.Equal(PerkEffectKind.Ability, effects[1].Type);
        Assert.Equal(new Radicle.Interop.FormKey("Patch.esp", 0x820), effects[1].Ability);

        Assert.Null(env.PerkEffects(new Radicle.Interop.FormKey("Base.esm", 0xDEAD)));
        Assert.Throws<RadicleException>(() => env.PerkEffects(new Radicle.Interop.FormKey("Base.esm", 0x810)));
    }
}

public class TypedPerkOmodTests
{
    private const string Plugin = "Base.esm";

    private static FormKey K(uint id) => new(Plugin, id);

    private static byte[] OmodRow(byte type, byte function, ushort property, uint value1, uint value2) =>
        new byte[] { type, 0, 0, 0, function, 0, 0, 0 }.Concat(BitConverter.GetBytes(property)).Concat(new byte[2])
            .Concat(U32(value1, value2)).Concat(F32(0f)).ToArray();

    private static byte[] OmodData(params byte[][] rows) =>
        U32(0, (uint)rows.Length).Concat(new byte[2]).Concat(U32(0)).Concat(new byte[2]).Concat(U32(0, 0, 0))
            .Concat(rows.SelectMany(row => row)).ToArray();

    private static (string, byte[])[] Effect(byte entryPoint, byte function, byte priority, params (string, byte[])[] parameters) =>
        new[] { ("PRKE", new byte[] { 2, 0, priority }), ("DATA", new byte[] { entryPoint, function, 0 }) }
            .Concat(parameters).Append(("PRKF", Array.Empty<byte>())).ToArray();

    private static string Fixture(TempDirectory temp) => temp.Write(Plugin, Build(1, Array.Empty<string>(),
        Top("KYWD", new Rec("KYWD", 0x802, new[] { ("EDID", Z("Form")) })),
        Top("PERK", new Rec("PERK", 0x830, new[] { ("EDID", Z("Typed")), ("DATA", new byte[] { 0, 2, 3, 1, 0 }) }
            .Concat(Effect(0x10, 3, 1, ("EPFT", new byte[] { 1 }), ("EPFD", F32(0.5f))))
            .Concat(Effect(0x11, 4, 2, ("EPFT", new byte[] { 2 }), ("EPFD", F32(1.5f, 2.5f))))
            .Concat(Effect(0x12, 10, 3, ("EPFT", new byte[] { 5 }), ("EPFD", U32(0x802))))
            .Concat(Effect(0x13, 13, 4, ("EPFT", new byte[] { 8 }), ("EPFD", U32(0x802).Concat(F32(3f)).ToArray())))
            .Concat(Effect(0x14, 5, 5, ("EPFT", new byte[] { 2 }), ("EPFD", F32(30f, 4f))))
            .Concat(Effect(0x15, 1, 6, ("EPFT", new byte[] { 6 }), ("EPFD", Z("Label"))))
            .Concat(Effect(0x16, 1, 7))
            .Concat(Effect(0x17, 1, 8, ("EPFT", new byte[] { 9 }), ("EPFD", U32(0x802))))
            .ToArray())),
        Top("OMOD", new Rec("OMOD", 0x8E0, new[]
        {
            ("EDID", Z("Typed")), ("DATA", OmodData(
                OmodRow(0, 0, 10, 0xFFFFFFFEu, 0),
                OmodRow(1, 1, 66, BitConverter.SingleToUInt32Bits(-0.2f), 0),
                OmodRow(2, 0, 48, 1, 1),
                OmodRow(3, 0, 5, 7, 0),
                OmodRow(4, 2, 67, 0x802, 441),
                OmodRow(5, 0, 59, 4, 0),
                OmodRow(6, 2, 11, 0x802, BitConverter.SingleToUInt32Bits(5f)),
                OmodRow(9, 0, 12, 1, 2),
                OmodRow(4, 2, 68, 0, 7))),
        }))));

    [Fact]
    public void PerkEntryPointsExposeEveryTypedParameterShape()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var effects = env.PerkEntryPoints(K(0x830))!.Effects;
        Assert.Equal(8, effects.Count);

        var single = effects[0];
        Assert.Equal(PerkFunctionType.SingleFloat, single.FunctionType);
        Assert.Equal(0.5f, single.Value);
        Assert.Null(single.ValuePair);
        Assert.Null(single.Form);
        Assert.Null(single.ActorValue);
        Assert.Null(single.Text);

        var pair = effects[1];
        Assert.Equal(PerkFunctionType.FloatPair, pair.FunctionType);
        Assert.Null(pair.Value);
        Assert.Equal((1.5f, 2.5f), pair.ValuePair);

        var spell = effects[2];
        Assert.Equal(PerkFunctionType.Spell, spell.FunctionType);
        Assert.Equal(K(0x802), spell.Form);
        Assert.Null(spell.Value);
        Assert.Null(spell.ActorValue);

        var actorValue = effects[3];
        Assert.Equal(PerkFunctionType.ActorValue, actorValue.FunctionType);
        Assert.Equal(new PerkActorValue(K(0x802), 3f), actorValue.ActorValue);
        Assert.Null(actorValue.Form);
        Assert.Null(actorValue.ValuePair);

        var convertedAtLoad = effects[4];
        Assert.Equal((byte)2, convertedAtLoad.ParameterType);
        Assert.Equal(PerkFunctionType.FloatPair, convertedAtLoad.FunctionType);
        Assert.Equal((30f, 4f), convertedAtLoad.ValuePair);
        Assert.Null(convertedAtLoad.ActorValue);

        var text = effects[5];
        Assert.Equal(PerkFunctionType.Text, text.FunctionType);
        Assert.Equal("Label", text.Text);
        Assert.Null(text.Form);

        var none = effects[6];
        Assert.Equal(PerkFunctionType.None, none.FunctionType);
        Assert.Null(none.ParameterType);
        Assert.Null(none.Value);
        Assert.Null(none.ValuePair);
        Assert.Null(none.Form);
        Assert.Null(none.ActorValue);
        Assert.Null(none.Text);

        var unknown = effects[7];
        Assert.Equal((PerkFunctionType)9, unknown.FunctionType);
        Assert.Null(unknown.Value);
        Assert.Null(unknown.ValuePair);
        Assert.Null(unknown.Form);
        Assert.Null(unknown.ActorValue);
        Assert.Null(unknown.Text);
    }

    [Fact]
    public void OmodPropertiesExposeTypedValuesByValueType()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var rows = env.OmodProperties(K(0x8E0))!.Properties;
        Assert.Equal(9, rows.Count);

        Assert.Equal(OmodValueType.Int, rows[0].Kind);
        Assert.Equal(-2, rows[0].IntValue);
        Assert.Null(rows[0].FloatValue);
        Assert.Null(rows[0].BoolValue);
        Assert.Null(rows[0].EnumValue);
        Assert.Null(rows[0].Form);

        Assert.Equal(OmodValueType.Float, rows[1].Kind);
        Assert.Equal(-0.2f, rows[1].FloatValue);
        Assert.Null(rows[1].IntValue);

        Assert.Equal(OmodValueType.Bool, rows[2].Kind);
        Assert.True(rows[2].BoolValue);
        Assert.Null(rows[2].IntValue);
        Assert.Null(rows[2].FloatValue);

        Assert.Equal(OmodValueType.String, rows[3].Kind);
        Assert.Null(rows[3].IntValue);
        Assert.Null(rows[3].FloatValue);
        Assert.Null(rows[3].BoolValue);
        Assert.Null(rows[3].EnumValue);
        Assert.Null(rows[3].Form);

        Assert.Equal(OmodValueType.FormInt, rows[4].Kind);
        Assert.Equal(K(0x802), rows[4].Form);
        Assert.Equal(441, rows[4].IntValue);
        Assert.Null(rows[4].FloatValue);

        Assert.Equal(OmodValueType.Enum, rows[5].Kind);
        Assert.Equal(4u, rows[5].EnumValue);
        Assert.Null(rows[5].IntValue);
        Assert.Null(rows[5].Form);

        Assert.Equal(OmodValueType.FormFloat, rows[6].Kind);
        Assert.Equal(K(0x802), rows[6].Form);
        Assert.Equal(5f, rows[6].FloatValue);
        Assert.Null(rows[6].IntValue);

        Assert.Null(rows[7].Kind);
        Assert.Null(rows[7].IntValue);
        Assert.Null(rows[7].FloatValue);
        Assert.Null(rows[7].BoolValue);
        Assert.Null(rows[7].EnumValue);
        Assert.Null(rows[7].Form);

        Assert.Equal(OmodValueType.FormInt, rows[8].Kind);
        Assert.Null(rows[8].Form);
        Assert.Equal(7, rows[8].IntValue);
    }

    private static RadicleEnvironment VanillaEnvironment()
    {
        var master = Path.Combine(Environment.GetEnvironmentVariable("FO4_DATA_DIR")!, "Fallout4.esm");
        return RadicleEnvironment.Load(new[] { master });
    }

    private static FormKey Vanilla(uint id) => new("Fallout4.esm", id);

    [DataFileFact("Fallout4.esm")]
    public void VanillaPerksReadTypedEntryPointValues()
    {
        using var env = VanillaEnvironment();

        var adrenaline = env.PerkEntryPoints(Vanilla(0x811))!.Effects.First(e => e.EntryPoint == 35);
        Assert.Equal(PerkFunctionType.SingleFloat, adrenaline.FunctionType);
        Assert.Equal(BitConverter.UInt32BitsToSingle(0x3F866666u), adrenaline.Value);

        var spell = env.PerkEntryPoints(Vanilla(0x24848E))!.Effects.First(e => e.EntryPoint == 51 && e.Function == 10);
        Assert.Equal(PerkFunctionType.Spell, spell.FunctionType);
        Assert.Equal(Vanilla(0x24848D), spell.Form);
        Assert.Null(spell.Value);

        var damage = env.PerkEntryPoints(Vanilla(0x84B))!.Effects.First(e => e.EntryPoint == 36);
        Assert.Equal((byte)13, damage.Function);
        Assert.Equal(PerkFunctionType.ActorValue, damage.FunctionType);
        Assert.Equal(new PerkActorValue(Vanilla(0x84A), 1f), damage.ActorValue);
        Assert.Null(damage.Value);

        var seen = new[] { false, false, false };
        foreach (var perk in env.WinnersOf("PERK"))
        {
            foreach (var effect in env.PerkEntryPoints(perk).Effects)
            {
                if (effect.ParameterType == 1)
                {
                    Assert.Equal(PerkFunctionType.SingleFloat, effect.FunctionType);
                    Assert.NotNull(effect.Value);
                    seen[0] = true;
                }
                else if (effect.ParameterType == 5)
                {
                    Assert.Equal(PerkFunctionType.Spell, effect.FunctionType);
                    Assert.NotNull(effect.Form);
                    seen[1] = true;
                }
                else if (effect.ParameterType == 8)
                {
                    Assert.Equal(PerkFunctionType.ActorValue, effect.FunctionType);
                    Assert.NotNull(effect.ActorValue?.ActorValue);
                    seen[2] = true;
                }
            }
        }
        Assert.True(seen.All(found => found));
    }

    [DataFileFact("Fallout4.esm")]
    public void VanillaObjectModsReadTypedValuesOfEveryValueType()
    {
        using var env = VanillaEnvironment();

        var laser = env.OmodProperties(Vanilla(0x2492B3))!.Properties.First(p => p.ValueType == 0);
        Assert.Equal(OmodValueType.Int, laser.Kind);
        Assert.Equal((ushort)10, laser.Property);
        Assert.Equal(1, laser.IntValue);

        var scope = env.OmodProperties(Vanilla(0x2492BB))!.Properties;
        var number = scope.First(p => p.Property == 66 && p.ValueType == 1);
        Assert.Equal(BitConverter.UInt32BitsToSingle(0xBE4CCCCDu), number.FloatValue);
        var flag = scope.First(p => p.Property == 48 && p.ValueType == 2);
        Assert.True(flag.BoolValue);
        var linked = scope.First(p => p.Property == 67 && p.ValueType == 4);
        Assert.Equal(Vanilla(0x247A25), linked.Form);
        Assert.Equal(441, linked.IntValue);

        var suppressor = env.OmodProperties(Vanilla(0x1B2900))!.Properties.First(p => p.ValueType == 5);
        Assert.Equal((ushort)59, suppressor.Property);
        Assert.Equal(4u, suppressor.EnumValue);

        var lining = env.OmodProperties(Vanilla(0x245BEA))!.Properties.First(p => p.ValueType == 6);
        Assert.Equal(Vanilla(0x245BEB), lining.Form);
        Assert.Equal(5f, lining.FloatValue);

        var seen = new bool[7];
        foreach (var omod in env.WinnersOf("OMOD"))
        {
            foreach (var row in env.OmodProperties(omod).Properties)
            {
                Assert.True(row.Kind.HasValue);
                seen[row.ValueType] = true;
                switch (row.Kind!.Value)
                {
                    case OmodValueType.Int:
                        Assert.Equal(unchecked((int)row.Value1), row.IntValue);
                        break;
                    case OmodValueType.Float:
                        Assert.NotNull(row.FloatValue);
                        break;
                    case OmodValueType.Bool:
                        Assert.Equal(row.Value1 != 0, row.BoolValue);
                        break;
                    case OmodValueType.FormInt:
                        Assert.Equal(row.Value1 == 0, row.Form is null);
                        Assert.Equal(unchecked((int)row.Value2), row.IntValue);
                        break;
                    case OmodValueType.Enum:
                        Assert.Equal(row.Value1, row.EnumValue);
                        break;
                    case OmodValueType.FormFloat:
                        Assert.Equal(row.Value1 == 0, row.Form is null);
                        Assert.NotNull(row.FloatValue);
                        break;
                }
            }
        }
        foreach (var type in new[] { 0, 1, 2, 4, 5, 6 }) Assert.True(seen[type], $"no vanilla OMOD property of value type {type}");
    }
}

public class InteractionRecordTests
{
    private const uint Kw = 0x800, KwB = 0x801, KwC = 0x802, KwD = 0x803, MiscA = 0x810, MiscB = 0x811, Owner = 0x850;
    private const uint Acti = 0x900, ActiBare = 0x901, Cont = 0x910, ContBad = 0x911, Door = 0x920;
    private const uint Furn = 0x930, FurnOld = 0x931, FurnBadSnam = 0x932, FurnOrphan = 0x933, Npc = 0x940, NpcEmpty = 0x941;

    private static FormKey K(uint id) => new("Base.esm", id);

    private static byte[] Pair(uint form, uint count) => U32(form, count);

    private static byte[] U16(params ushort[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();

    private static byte[] MarkerRow(float x, float y, float z, float rotation, uint keyword, byte entryTypes, bool withEntryTypes) =>
        F32(x, y, z, rotation).Concat(U32(keyword)).Concat(withEntryTypes ? new[] { entryTypes, (byte)0, (byte)0, (byte)0 } : Array.Empty<byte>()).ToArray();

    private static string Fixture(TempDirectory temp) => temp.Write("Base.esm", Build(1, Array.Empty<string>(),
        Top("KYWD", new Rec("KYWD", Kw, new[] { ("EDID", Z("A")) }), new Rec("KYWD", KwB, new[] { ("EDID", Z("B")) }),
            new Rec("KYWD", KwC, new[] { ("EDID", Z("C")) }), new Rec("KYWD", KwD, new[] { ("EDID", Z("D")) })),
        Top("MISC", new Rec("MISC", MiscA, new[] { ("EDID", Z("Screw")) }), new Rec("MISC", MiscB, new[] { ("EDID", Z("Nut")) })),
        Top("ACTI",
            new Rec("ACTI", Acti, new[]
            {
                ("EDID", Z("Lever")), ("FULL", Z("Lever")), ("SNAM", U32(Kw)), ("VNAM", U32(KwB)), ("WNAM", U32(KwC)),
                ("ATTX", Z("Pull")), ("FNAM", U16(2)), ("KNAM", U32(KwD)),
            }),
            new Rec("ACTI", ActiBare, new[] { ("EDID", Z("Bare")), ("KNAM", U32(0)) })),
        Top("CONT",
            new Rec("CONT", Cont, new[]
            {
                ("EDID", Z("Footlocker")), ("FULL", Z("Footlocker")), ("COCT", U32(3)), ("CNTO", Pair(MiscA, 3)),
                ("CNTO", Pair(0, 9)), ("COED", new byte[12]), ("CNTO", Pair(MiscB, 0xFFFFFFFFu)),
                ("DATA", new byte[] { 0x02 }.Concat(F32(12.5f)).ToArray()), ("SNAM", U32(Kw)), ("QNAM", U32(KwB)),
                ("TNAM", U32(KwC)), ("ONAM", U32(KwD)),
            }),
            new Rec("CONT", ContBad, new[] { ("EDID", Z("BadCnto")), ("CNTO", U32(MiscA)) })),
        Top("DOOR", new Rec("DOOR", Door, new[]
        {
            ("EDID", Z("Door")), ("FULL", Z("Door")), ("SNAM", U32(Kw)), ("ANAM", U32(KwB)), ("BNAM", U32(KwC)),
            ("FNAM", new byte[] { 0x0A }), ("ONAM", Z("Unlock")), ("CNAM", Z("Lock")), ("TNAM", U32(MiscA)),
            ("TNAM", U32(0)), ("TNAM", U32(MiscB)),
        })),
        Top("FURN",
            new Rec("FURN", Furn, new[]
            {
                ("EDID", Z("Chair")), ("FULL", Z("Chair")), ("WNAM", U32(KwB)), ("ATTX", Z("Sit")), ("FNAM", U16(2)),
                ("COCT", U32(1)), ("CNTO", Pair(MiscA, 1)), ("MNAM", U32(0x80400003u)), ("WBDT", new byte[] { 7, 0 }),
                ("NAM1", U32(KwD)), ("ENAM", U32(0)), ("NAM0", U16(0, 3)), ("ENAM", U32(1)), ("FNPR", U16(1, 9)),
                ("FNPR", U16(4, 0x10)), ("XMRK", Z("Chair.nif")), ("OBTE", U32(1)), ("FULL", Z("Template")),
                ("SNAM", MarkerRow(1f, 2f, 3f, 1.5f, Kw, 0x05, true).Concat(MarkerRow(-1f, 0f, 0.5f, 0f, 0, 0x01, true)).ToArray()),
            }),
            new Rec("FURN", FurnOld, new[]
            {
                ("EDID", Z("OldChair")),
                ("SNAM", MarkerRow(4f, 5f, 6f, 2f, Kw, 0, false).Concat(MarkerRow(0f, 0f, 0f, 0f, 0, 0, false)).ToArray()),
            }, 0x0200_0000u, 120),
            new Rec("FURN", FurnBadSnam, new[] { ("EDID", Z("BadSnam")), ("SNAM", new byte[30]) }),
            new Rec("FURN", FurnOrphan, new[] { ("EDID", Z("Orphan")), ("NAM0", U16(0, 1)) })),
        Top("NPC_",
            new Rec("NPC_", Npc, new[]
            {
                ("EDID", Z("Npc")), ("ACBS", new byte[20]), ("COCT", U32(3)),
                ("CNTO", Pair(MiscA, 2)), ("COED", U32(Owner, 7).Concat(F32(0.5f)).ToArray()),
                ("CNTO", Pair(MiscB, 1)), ("CNTO", Pair(MiscA, unchecked((uint)-3))),
            }),
            new Rec("NPC_", NpcEmpty, new[] { ("EDID", Z("Empty")), ("ACBS", new byte[20]) }),
            new Rec("NPC_", Owner, new[] { ("EDID", Z("Owner")), ("ACBS", new byte[20]) }))));

    private static Record Winner(RadicleEnvironment env, uint id) => env.Winner(K(id))!.Value;

    [Fact]
    public void ActivatorReadsTextFlagsKeywordSoundsAndWaterAndLeavesAbsentFieldsNull()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var acti = env.Activator(Winner(env, Acti));
        Assert.Equal(K(Acti), acti.Record);
        Assert.Equal("Lever", acti.FullName.Text);
        Assert.Equal("Pull", acti.ActivateText.Text);
        Assert.Equal((ushort)2, acti.Flags);
        Assert.Equal(K(KwD), acti.InteractionKeyword);
        Assert.Equal(K(Kw), acti.LoopingSound);
        Assert.Equal(K(KwB), acti.ActivationSound);
        Assert.Equal(K(KwC), acti.WaterType);
        var bare = env.Activator(Winner(env, ActiBare));
        Assert.Null(bare.Flags);
        Assert.Null(bare.InteractionKeyword);
        Assert.Null(bare.ActivateText.Text);
    }

    [Fact]
    public void ContainerKeepsItemOrderAndSignedCountsDropsNullItemsAndReadsDataAndSounds()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var cont = env.ContainerDefinition(Winner(env, Cont));
        Assert.Equal(new[] { new ItemAmount(K(MiscA), 3), new ItemAmount(K(MiscB), -1) }, cont.Items);
        Assert.Equal((byte)0x02, cont.Flags);
        Assert.Equal(12.5f, cont.Weight);
        Assert.Equal(K(Kw), cont.OpenSound);
        Assert.Equal(K(KwB), cont.CloseSound);
        Assert.Equal(K(KwC), cont.TakeAllSound);
        Assert.Equal(K(KwD), cont.FilterList);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.ContainerDefinition(Winner(env, ContBad))).Status);
    }

    [Fact]
    public void DoorReadsSoundsFlagsAlternateTextAndRandomDestinationsInStoredOrder()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var door = env.Door(Winner(env, Door));
        Assert.Equal(K(Kw), door.OpenSound);
        Assert.Equal(K(KwB), door.CloseSound);
        Assert.Equal(K(KwC), door.LoopSound);
        Assert.Equal((byte)0x0A, door.Flags);
        Assert.Equal("Unlock", door.OpenText.Text);
        Assert.Equal("Lock", door.CloseText.Text);
        Assert.Equal(new[] { K(MiscA), K(MiscB) }, door.RandomDestinations);
    }

    [Fact]
    public void FurnitureReadsBenchMarkersEntryPointsAndMarkerParamsAndIgnoresTheTemplateName()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var furn = env.Furniture(Winner(env, Furn));
        Assert.Equal("Chair", furn.FullName.Text);
        Assert.Equal("Sit", furn.ActivateText.Text);
        Assert.Equal((ushort)2, furn.Flags);
        Assert.Equal(0x80400003u, furn.MarkerFlags);
        Assert.Equal((byte)7, furn.BenchType);
        Assert.Equal(K(KwB), furn.DrinkingWaterType);
        Assert.Equal(K(KwD), furn.AssociatedForm);
        Assert.Equal(new[] { new ItemAmount(K(MiscA), 1) }, furn.Items);
        Assert.Equal(new[] { new FurnitureMarkerSlot(0, 3), new FurnitureMarkerSlot(1, null) }, furn.Markers);
        Assert.Equal(new[] { new FurnitureEntry(1, 0x0009), new FurnitureEntry(4, 0x0010) }, furn.EntryPoints);
        Assert.Equal("Chair.nif", furn.MarkerModel);
        Assert.Equal(FurnitureMarkerFlag.IsSleepFurniture | FurnitureMarkerFlag.AllowAwakeSound | (FurnitureMarkerFlag)3, furn.MarkerFlagSet);
        Assert.True(furn.IsSleepFurniture);
        Assert.False(furn.IsPowerArmor);
        Assert.Equal(FurnitureBenchType.Armor, furn.BenchKind);
        Assert.Equal(new[] { FurnitureAnimType.Sit, FurnitureAnimType.Lean }, furn.EntryPoints.Select(e => e.Animation));
        Assert.Equal(new[] { FurnitureEntryTypes.Front | FurnitureEntryTypes.Left, FurnitureEntryTypes.Up }, furn.EntryPoints.Select(e => e.Entries));
        Assert.Equal(new[] { FurnitureMarkerSides.Front | FurnitureMarkerSides.Right, FurnitureMarkerSides.Front }, furn.MarkerParams.Select(m => m.Sides));
        Assert.Equal(new FurnitureEntryTypes?[] { FurnitureEntryTypes.Front | FurnitureEntryTypes.Behind, null }, furn.Markers.Select(m => m.DisabledEntries));
        Assert.Equal(new[]
        {
            new FurnitureMarkerParam((1f, 2f, 3f), 1.5f, K(Kw), 0x05),
            new FurnitureMarkerParam((-1f, 0f, 0.5f), 0f, null, 0x01),
        }, furn.MarkerParams);
    }

    [Fact]
    public void FurnitureMarkerParamsBelowFormVersion125HaveNoEntryTypes()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var old = env.Furniture(Winner(env, FurnOld));
        Assert.Equal(new[]
        {
            new FurnitureMarkerParam((4f, 5f, 6f), 2f, K(Kw), 0),
            new FurnitureMarkerParam((0f, 0f, 0f), 0f, null, 0),
        }, old.MarkerParams);
        Assert.Null(old.MarkerModel);
        Assert.Null(old.BenchType);
        Assert.Null(old.MarkerFlags);
        Assert.Null(old.MarkerFlagSet);
        Assert.Null(old.BenchKind);
        Assert.False(old.IsSleepFurniture);
        Assert.True(old.IsPowerArmor);
        Assert.True(old.RecordFlagSet.HasFlag(FurnitureRecordFlag.PowerArmor));
        Assert.Empty(old.Markers);
        Assert.Empty(old.Items);
    }

    [Fact]
    public void MalformedFurnitureAndWrongSignaturesFailWithParseError()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.Furniture(Winner(env, FurnBadSnam))).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.Furniture(Winner(env, FurnOrphan))).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.Door(Winner(env, Cont))).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.Activator(Winner(env, Door))).Status);
    }

    [Fact]
    public void NpcInventoryReturnsCntoRowsWithTheirCoedAndKeepsNegativeCounts()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var rows = env.NpcInventory(Winner(env, Npc));
        Assert.Equal(3, rows.Count);
        Assert.Equal(new NpcInventoryEntry(K(MiscA), 2, true, K(Owner), 7, 0.5f), rows[0]);
        Assert.Equal(new NpcInventoryEntry(K(MiscB), 1, false, null, 0, 0f), rows[1]);
        Assert.Equal(-3, rows[2].Count);
        Assert.False(rows[2].HasExtra);
        Assert.Empty(env.NpcInventory(Winner(env, NpcEmpty)));
    }

    [Fact]
    public void NpcInventoryRejectsARecordThatIsNotAnNpc()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.NpcInventory(Winner(env, MiscA))).Status);
    }

    [Fact]
    public void IdleMarkerReadsBoundsModelFlagsCountTimerIdlesAndKeywordsAndRejectsMalformed()
    {
        byte[] Obnd(short x0, short y0, short z0, short x1, short y1, short z1) =>
            new[] { x0, y0, z0, x1, y1, z1 }.SelectMany(BitConverter.GetBytes).ToArray();

        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Build(1, Array.Empty<string>(),
            Top("IDLE",
                new Rec("IDLE", 0x800, new[] { ("EDID", Z("IdleA")) }),
                new Rec("IDLE", 0x801, new[] { ("EDID", Z("IdleB")) })),
            Top("KYWD",
                new Rec("KYWD", 0x810, new[] { ("EDID", Z("KwA")) }),
                new Rec("KYWD", 0x811, new[] { ("EDID", Z("KwB")) })),
            Top("IDLM",
                new Rec("IDLM", 0x900, new[]
                {
                    ("EDID", Z("FullMarker")),
                    ("OBND", Obnd(-16, -24, 0, 16, 24, 96)),
                    ("KSIZ", U32(2)),
                    ("KWDA", U32(0x810, 0x811)),
                    ("IDLF", new byte[] { 0x15 }),
                    ("IDLC", new byte[] { 2 }),
                    ("IDLT", F32(4.5f)),
                    ("IDLA", U32(0x800, 0, 0x801)),
                    ("MODL", Z("Markers\\IdleMarker.nif")),
                }),
                new Rec("IDLM", 0x901, new[] { ("EDID", Z("BareMarker")) }),
                new Rec("IDLM", 0x902, new[] { ("EDID", Z("BadKsiz")), ("KSIZ", U32(3)), ("KWDA", U32(0x810)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });

        var full = env.IdleMarker(Winner(env, 0x900));
        Assert.Equal(K(0x900), full.Record);
        Assert.Equal(new ObjectBounds(-16, -24, 0, 16, 24, 96), full.Bounds);
        Assert.Equal("Markers\\IdleMarker.nif", full.Model);
        Assert.Equal((byte)0x15, full.Flags);
        Assert.Equal(IdleMarkerFlags.RunInSequence | IdleMarkerFlags.DoOnce | IdleMarkerFlags.IgnoredBySandbox, full.FlagSet);
        Assert.Equal((byte)2, full.AnimationCount);
        Assert.Equal(4.5f, full.IdleTimer);
        Assert.Equal(new[] { K(0x800), K(0x801) }, full.Idles);
        Assert.Equal(new[] { K(0x810), K(0x811) }, full.Keywords);

        var bare = env.IdleMarker(Winner(env, 0x901));
        Assert.Null(bare.Bounds);
        Assert.Null(bare.Model);
        Assert.Null(bare.Flags);
        Assert.Null(bare.FlagSet);
        Assert.Null(bare.AnimationCount);
        Assert.Null(bare.IdleTimer);
        Assert.Empty(bare.Idles);
        Assert.Empty(bare.Keywords);

        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.IdleMarker(Winner(env, 0x902))).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.IdleMarker(Winner(env, 0x800))).Status);
    }
}
