using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class UiRecordTests
{
    private static byte[] Pair(uint form, uint count) => U32(form, count);

    private static byte[] BodyPartNode(byte partType, byte toHit, uint actorValue)
    {
        var node = new byte[101];
        BitConverter.GetBytes(1.5f).CopyTo(node, 0);
        node[64] = 0x09;
        node[65] = partType;
        node[66] = 100;
        BitConverter.GetBytes(actorValue).CopyTo(node, 67);
        node[71] = toHit;
        node[72] = 10;
        node[73] = 20;
        node[78] = 3;
        return node;
    }

    private static byte[] HasPerk(uint perk) => new byte[4].Concat(U32(0x3F800000)).Concat(BitConverter.GetBytes((ushort)448))
        .Concat(new byte[2]).Concat(U32(perk, 0, 0, 0, uint.MaxValue)).ToArray();

    private static byte[] OmodRow(byte type, byte function, ushort property, byte[] value1, byte[] value2, float step) =>
        new byte[] { type, 0, 0, 0, function, 0, 0, 0 }.Concat(BitConverter.GetBytes(property)).Concat(new byte[2])
            .Concat(value1).Concat(value2).Concat(F32(step)).ToArray();

    private static byte[] OmodData(params byte[][] rows) =>
        U32(0, (uint)rows.Length).Concat(new byte[2]).Concat(U32(0)).Concat(new byte[2]).Concat(U32(0, 0, 0))
            .Concat(rows.SelectMany(row => row)).ToArray();

    private static string Fixture(TempDirectory temp) => temp.Write("Base.esm", Build(1, Array.Empty<string>(),
        Top("KYWD", new Rec("KYWD", 0x800, new[] { ("EDID", Z("Bench")) }), new Rec("KYWD", 0x802, new[] { ("EDID", Z("CatA")) })),
        Top("ARMO", new Rec("ARMO", 0x801, new[] { ("EDID", Z("Made")) })),
        Top("MISC", new Rec("MISC", 0x810, new[] { ("EDID", Z("Screw")), ("FULL", Z("Screw")), ("DATA", U32(0xFFFFFFFEu).Concat(F32(1.5f)).ToArray()), ("CVPA", Pair(0x811, 2)) }),
            new Rec("MISC", 0x812, new[] { ("EDID", Z("Gone")) }, 0x20)),
        Top("CMPO", new Rec("CMPO", 0x811, new[] { ("EDID", Z("Steel")), ("DATA", U32(3)), ("MNAM", U32(0x810)) })),
        Top("COBJ", new Rec("COBJ", 0x820, new[]
        {
            ("EDID", Z("Recipe")), ("DESC", Z("Make it")), ("BNAM", U32(0x800)), ("CNAM", U32(0x801)),
            ("FNAM", U32(0x802, 0)), ("FVPA", Pair(0x811, 4)),
        }),
            new Rec("COBJ", 0x821, new[] { ("EDID", Z("NullComp")), ("FVPA", U32(0, 2, 0x811, 5)) }),
            new Rec("COBJ", 0x822, new[] { ("EDID", Z("BadFnam")), ("FNAM", new byte[] { 1, 2, 3, 4, 5, 6 }) }),
            new Rec("COBJ", 0x823, new[] { ("EDID", Z("Gated")), ("BNAM", U32(0x800)), ("CNAM", U32(0x801)), ("CTDA", HasPerk(0x830)) })),
        Top("PERK", new Rec("PERK", 0x830, new[] { ("EDID", Z("One")), ("FULL", Z("Rank One")), ("NNAM", U32(0x831)), ("DATA", new byte[] { 0, 2, 3, 1, 0 }) }),
            new Rec("PERK", 0x831, new[] { ("EDID", Z("Two")), ("NNAM", U32(0)) }),
            new Rec("PERK", 0x832, new[]
            {
                ("EDID", Z("Effects")), ("DATA", new byte[] { 0, 2, 3, 1, 0 }), ("PRKE", new byte[] { 2, 0, 0 }),
                ("DATA", new byte[] { 1, 2, 3 }), ("EPFT", new byte[] { 1 }), ("EPFD", U32(0x3F800000)), ("PRKF", Array.Empty<byte>()),
            }),
            new Rec("PERK", 0x833, new[] { ("EDID", Z("Short")), ("DATA", new byte[] { 0, 2 }) }),
            new Rec("PERK", 0x834, new[] { ("EDID", Z("Data3")), ("DATA", new byte[] { 1, 4, 6 }) }),
            new Rec("PERK", 0x835, new[] { ("EDID", Z("Data4")), ("DATA", new byte[] { 0, 5, 7, 1 }) }),
            new Rec("PERK", 0x836, new[]
            {
                ("EDID", Z("Barter")), ("DATA", new byte[] { 0, 2, 3, 1, 0 }),
                ("PRKE", new byte[] { 2, 1, 5 }), ("DATA", new byte[] { 0x08, 3, 1 }), ("PRKC", new byte[] { 0 }), ("CTDA", HasPerk(0x830)),
                ("EPFT", new byte[] { 1 }), ("EPFD", F32(0.5f)), ("PRKF", Array.Empty<byte>()),
                ("PRKE", new byte[] { 2, 0, 2 }), ("DATA", new byte[] { 0x3C, 2, 0 }),
                ("EPFT", new byte[] { 1 }), ("EPFD", F32(1.5f)), ("PRKF", Array.Empty<byte>()),
                ("PRKE", new byte[] { 0, 0, 0 }), ("DATA", U32(0x850).Concat(new byte[] { 10, 0 }).ToArray()), ("PRKF", Array.Empty<byte>()),
            })),
        Top("OMOD", new Rec("OMOD", 0x8E0, new[]
        {
            ("EDID", Z("Props")), ("DATA", OmodData(
                OmodRow(1, 0, 3, F32(1.5f), F32(0f), 0.25f),
                OmodRow(4, 2, 9, U32(0x802), U32(7), 0f),
                OmodRow(0, 1, 0x0102, U32(5), U32(0), 0f))),
        }), new Rec("OMOD", 0x8E1, new[] { ("EDID", Z("Empty")), ("DATA", OmodData()) }),
            new Rec("OMOD", 0x8E2, new[] { ("EDID", Z("NoData")) })),
        Top("NOTE", new Rec("NOTE", 0x840, new[] { ("EDID", Z("Tape")), ("DNAM", new byte[] { 3 }), ("SNAM", U32(0x850)) }),
            new Rec("NOTE", 0x841, new[] { ("EDID", Z("Open")), ("PNAM", new byte[] { 0x61, 0x62 }) }),
            new Rec("NOTE", 0x842, new[] { ("EDID", Z("Short")), ("DATA", U32(5)) })),
        Top("BPTD", new Rec("BPTD", 0x8C0, new[]
        {
            ("EDID", Z("Body")), ("BPTN", Z("Head")), ("BPNN", Z("Head_Node")), ("BPNT", Z("HeadVATS")), ("BPND", BodyPartNode(1, 35, 0x830)),
            ("BPNN", Z("Bare_Node")),
        }), new Rec("BPTD", 0x8C1, new[] { ("EDID", Z("Short")), ("BPTN", Z("Head")), ("BPND", new byte[100]) })),
        Top("REFR",
            new Rec("REFR", 0x860, new[] { ("NAME", U32(0x810)), ("XLOC", new byte[] { 75, 0, 0, 0 }.Concat(U32(0x810)).Concat(new byte[] { 4, 0, 0, 0, 0, 0, 0, 0 }).ToArray()) }),
            new Rec("REFR", 0x861, new[] { ("NAME", U32(0x810)) })),
        Top("TERM", new Rec("TERM", 0x850, new[]
        {
            ("EDID", Z("Term")), ("FULL", Z("Terminal")), ("BTXT", Z("Body")), ("CTDA", HasPerk(0x830)), ("ITXT", Z("Open")), ("RNAM", Z("Opening")),
            ("ANAM", new byte[] { 8 }), ("ITID", new byte[] { 9, 0 }), ("UNAM", Z("Shown")), ("CTDA", HasPerk(0x831)),
        }))));

    [Fact]
    public void ComponentsFormLinksAndLiveWinnersReadThroughTheManagedWrappers()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var cobj = env.Winner(new FormKey("Base.esm", 0x820))!.Value;
        Assert.Equal(new[] { new FormKey("Base.esm", 0x802) }, env.FormLinks(cobj, "FNAM"));
        Assert.Contains(env.FormLinks(cobj), l => l.Subrecord == "BNAM" && l.Key == new FormKey("Base.esm", 0x800));
        Assert.Single(env.LiveWinnersOf("MISC"));
        Assert.Equal(2, env.WinnersOf("MISC").Count);
    }

    [Fact]
    public void TypedReadersReturnDecodedRecords()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        FormKey K(uint id) => new("Base.esm", id);
        var recipe = env.ConstructibleObject(env.Winner(K(0x820))!.Value);
        Assert.Equal(K(0x800), recipe.WorkbenchKeyword);
        Assert.Equal(K(0x801), recipe.CreatedObject);
        Assert.Equal("Make it", recipe.Description.Text);
        Assert.Equal(4u, recipe.Components.Single().Count);
        Assert.Empty(recipe.Conditions!);
        var gate = Assert.Single(env.ConstructibleObject(env.Winner(K(0x823))!.Value).Conditions!);
        Assert.Equal((ushort)448, gate.Row.Function);
        Assert.Equal(K(0x830), gate.Param1);
        Assert.Null(gate.Global);
        Assert.Null(gate.Reference);
        var term = env.Terminal(env.Winner(K(0x850))!.Value);
        Assert.Equal("Terminal", term.FullName.Text);
        Assert.Equal(TerminalItemType.DisplayText, term.MenuItems.Single().Type);
        Assert.Equal((ushort)9, term.MenuItems.Single().ItemId);
        Assert.Equal("Shown", term.MenuItems.Single().DisplayText.Text);
        Assert.Equal(1, term.MenuItems.Single().ConditionCount);
        var itemGate = Assert.Single(term.MenuItems.Single().Conditions!);
        Assert.Equal((ushort)448, itemGate.Row.Function);
        Assert.Equal(K(0x831), itemGate.Param1);
        var bodyGate = Assert.Single(Assert.Single(term.BodyTexts).Conditions!);
        Assert.Equal(K(0x830), bodyGate.Param1);
    }

    [Fact]
    public void MalformedConstructibleObjectFailsWithParseError()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.ConstructibleObject(env.Winner(new FormKey("Base.esm", 0x822))!.Value)).Status);
    }

    [Fact]
    public void PerkEntryPointsReadRawBarterEntriesFloatValuesAndTabConditionsForTheWinner()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        FormKey K(uint id) => new("Base.esm", id);
        var perk = env.PerkEntryPoints(K(0x836))!;
        Assert.Equal(K(0x836), perk.Record);
        Assert.Equal(2, perk.Effects.Count);
        var buy = perk.Effects[0];
        Assert.Equal((byte)0x08, buy.EntryPoint);
        Assert.Equal((byte)3, buy.Function);
        Assert.Equal((byte)1, buy.Rank);
        Assert.Equal((byte)5, buy.Priority);
        Assert.Equal((byte)1, buy.ParameterType);
        Assert.Equal(0.5f, buy.Value);
        var tab = Assert.Single(buy.Tabs);
        Assert.Equal((sbyte)0, tab.RunOn);
        var gate = Assert.Single(tab.Conditions);
        Assert.Equal((ushort)448, gate.Row.Function);
        Assert.Equal(K(0x830), gate.Param1);
        var sell = perk.Effects[1];
        Assert.Equal((byte)0x3C, sell.EntryPoint);
        Assert.Equal((byte)2, sell.Function);
        Assert.Equal(1.5f, sell.Value);
        Assert.Empty(sell.Tabs);
        Assert.Empty(env.PerkEntryPoints(K(0x831))!.Effects);
        Assert.Null(env.PerkEntryPoints(K(0x8FF)));
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.PerkEntryPoints(K(0x820))).Status);
    }

    [Fact]
    public void OmodPropertiesReadRawRowsAndResolveFormValuesForTheWinner()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        FormKey K(uint id) => new("Base.esm", id);
        var omod = env.OmodProperties(K(0x8E0))!;
        Assert.Equal(K(0x8E0), omod.Record);
        Assert.Equal(3, omod.Properties.Count);
        var scalar = omod.Properties[0];
        Assert.Equal((byte)1, scalar.ValueType);
        Assert.Equal((byte)0, scalar.FunctionType);
        Assert.Equal((ushort)3, scalar.Property);
        Assert.Equal(BitConverter.SingleToUInt32Bits(1.5f), scalar.Value1);
        Assert.Equal(0u, scalar.Value2);
        Assert.Equal(0.25f, scalar.Step);
        Assert.Null(scalar.Value1Form);
        var form = omod.Properties[1];
        Assert.Equal((byte)2, form.FunctionType);
        Assert.Equal(7u, form.Value2);
        Assert.Equal(K(0x802), form.Value1Form);
        var integer = omod.Properties[2];
        Assert.Equal((ushort)0x0102, integer.Property);
        Assert.Equal(5u, integer.Value1);
        Assert.Null(integer.Value1Form);
        Assert.Empty(env.OmodProperties(K(0x8E1))!.Properties);
        Assert.Null(env.OmodProperties(K(0x8FF)));
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.OmodProperties(K(0x8E2))).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.OmodProperties(K(0x820))).Status);
    }

    [Fact]
    public void BodyPartDataReadsPartsNodeDataAndRejectsAShortNode()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var body = env.BodyPartData(env.Winner(new FormKey("Base.esm", 0x8C0))!.Value);
        Assert.Equal(2, body.Parts.Count);
        var head = body.Parts[0];
        Assert.Equal("Head", head.Name.Text);
        Assert.Equal("Head_Node", head.PartNode);
        Assert.Equal("HeadVATS", head.VatsTarget);
        Assert.Equal(BodyPartType.Head1, head.Node!.PartType);
        Assert.Equal(1.5f, head.Node.DamageMult);
        Assert.Equal((byte)0x09, head.Node.Flags);
        Assert.Equal((byte)100, head.Node.HealthPercent);
        Assert.Equal(new FormKey("Base.esm", 0x830), head.Node.ActorValue);
        Assert.Equal((byte)35, head.Node.ToHitChance);
        Assert.Equal((byte)10, head.Node.ExplodableExplosionChance);
        Assert.Equal((byte)20, head.Node.NonLethalDismembermentChance);
        Assert.Equal((byte)3, head.Node.GeometrySegmentIndex);
        Assert.Equal(NameKind.Absent, body.Parts[1].Name.Kind);
        Assert.Equal("Bare_Node", body.Parts[1].PartNode);
        Assert.Null(body.Parts[1].VatsTarget);
        Assert.Null(body.Parts[1].Node);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.BodyPartData(env.Winner(new FormKey("Base.esm", 0x8C1))!.Value)).Status);
    }

    [Fact]
    public void NullComponentFormIdsAreSkippedInsteadOfFailingTheWholeRecipe()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var cobj = env.Winner(new FormKey("Base.esm", 0x821))!.Value;
        var expected = new[] { new ComponentAmount(new FormKey("Base.esm", 0x811), 5) };
        Assert.Equal(expected, env.ConstructibleObject(cobj).Components);
    }

    [Fact]
    public void LockReadsLevelKindKeyAndLeveledFlagAndReportsNoDataWithoutXloc()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var locked = env.Lock(env.Winner(new FormKey("Base.esm", 0x860))!.Value);
        Assert.True(locked.HasLockData);
        Assert.Equal((byte)75, locked.Level);
        Assert.Equal(LockKind.Expert, locked.Kind);
        Assert.Equal(new FormKey("Base.esm", 0x810), locked.Key);
        Assert.True(locked.LeveledLock);
        var none = env.Lock(env.Winner(new FormKey("Base.esm", 0x861))!.Value);
        Assert.False(none.HasLockData);
        Assert.Equal(LockKind.None, none.Kind);
    }

    [Fact]
    public void ReadersRejectARecordOfTheWrongSignature()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { Fixture(temp) });
        var misc = env.Winner(new FormKey("Base.esm", 0x810))!.Value;
        Assert.Throws<RadicleException>(() => env.Terminal(misc));
        Assert.Throws<RadicleException>(() => env.Lock(misc));
    }

    [Fact]
    public void DefaultObjectManagerReadsEntriesAndLooksUpRoles()
    {
        byte[] Dnam(params (string Use, uint FormId)[] rows) =>
            rows.SelectMany(r => System.Text.Encoding.ASCII.GetBytes(r.Use).Concat(U32(r.FormId))).ToArray();

        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Build(1, Array.Empty<string>(),
            Top("KYWD",
                new Rec("KYWD", 0x800, new[] { ("EDID", Z("RoleA")) }),
                new Rec("KYWD", 0x801, new[] { ("EDID", Z("RoleB")) })),
            Top("DOBJ",
                new Rec("DOBJ", 0x900, new[]
                {
                    ("EDID", Z("DefaultObjectManager")),
                    ("DNAM", Dnam(("PLYT", 0x800), ("NULL", 0), ("AACT", 0x801))),
                }),
                new Rec("DOBJ", 0x901, new[] { ("EDID", Z("EmptyDobj")) }),
                new Rec("DOBJ", 0x902, new[] { ("EDID", Z("BadDnam")), ("DNAM", new byte[] { 1, 2, 3, 4, 5, 6 }) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var dobjRec = env.Winner(new FormKey("Base.esm", 0x900))!.Value;

        var dobj = env.DefaultObjectManager(dobjRec);
        Assert.Equal(new FormKey("Base.esm", 0x900), dobj.Record);
        Assert.Equal(new[]
        {
            new DefaultObjectEntry("PLYT", new FormKey("Base.esm", 0x800)),
            new DefaultObjectEntry("NULL", null),
            new DefaultObjectEntry("AACT", new FormKey("Base.esm", 0x801)),
        }, dobj.Entries);
        Assert.Equal(new FormKey("Base.esm", 0x800), dobj.Find("PLYT"));
        Assert.Equal(new FormKey("Base.esm", 0x801), dobj.Find("AACT"));
        Assert.Null(dobj.Find("NULL"));
        Assert.Null(dobj.Find("MISS"));

        Assert.Equal(new FormKey("Base.esm", 0x801), env.DefaultObject(dobjRec, "AACT"));
        Assert.Null(env.DefaultObject(dobjRec, "NULL"));
        Assert.Null(env.DefaultObject(dobjRec, "MISS"));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.DefaultObject(dobjRec, "BAD")).Status);

        var empty = env.DefaultObjectManager(env.Winner(new FormKey("Base.esm", 0x901))!.Value);
        Assert.Empty(empty.Entries);

        var badRec = env.Winner(new FormKey("Base.esm", 0x902))!.Value;
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.DefaultObjectManager(badRec)).Status);
        var kywdRec = env.Winner(new FormKey("Base.esm", 0x800))!.Value;
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => env.DefaultObjectManager(kywdRec)).Status);
    }
}

public class QuestRuntimeAttachmentTests
{
    private static readonly FormKey Quest = new("Quests.esp", 0x000800);

    private static QuestRuntimePropertyEntry ScriptProperty(string script, string name, byte type, int? value = null) =>
        new(QuestPropertyOwner.Script, -1, script, name, type, 0,
            new QuestRuntimeValue { Integer = value });

    private static QuestRuntimePropertyEntry AliasScriptProperty(int alias, string script, string name, byte type) =>
        new(QuestPropertyOwner.AliasScript, alias, script, name, type, 0, default);

    [Fact]
    public void AZeroPropertyScriptIsPreserved()
    {
        var rows = new[]
        {
            "quest\t000800:Quests.esp\t1",
            "script\tQF_Empty",
        };

        var data = QuestRuntime.DecodeRows(rows, Array.Empty<QuestRuntimePropertyEntry>(), Quest);

        var script = Assert.Single(data.Scripts);
        Assert.Equal(QuestRuntime.QuestOwnedAlias, script.Alias);
        Assert.Equal("QF_Empty", script.Script);
        Assert.Empty(data.ScriptProperties);
    }

    [Fact]
    public void IdenticalScriptsOnDifferentAliasesStaySeparate()
    {
        var rows = new[]
        {
            "alias\t0",
            "alias-script\t0\tQF_Alias",
            "alias\t1",
            "alias-script\t1\tQF_Alias",
        };
        var properties = new[]
        {
            AliasScriptProperty(0, "QF_Alias", "Target", 1),
            AliasScriptProperty(1, "QF_Alias", "Target", 1),
        };

        var data = QuestRuntime.DecodeRows(rows, properties, Quest);

        Assert.Equal(new[] { 0, 1 }, data.Aliases);
        Assert.Equal(2, data.AliasScripts.Count);
        Assert.Contains(new QuestRuntimeScript(0, "QF_Alias"), data.AliasScripts);
        Assert.Contains(new QuestRuntimeScript(1, "QF_Alias"), data.AliasScripts);
        Assert.Equal(2, data.AliasScriptProperties.Count);
        Assert.Equal(0, data.AliasScriptProperties[0].Alias);
        Assert.Equal(1, data.AliasScriptProperties[1].Alias);
    }

    [Fact]
    public void AliasScriptPropertiesKeepTheirAlias()
    {
        var properties = new[] { AliasScriptProperty(7, "QF_Alias", "Count", 3) };

        var property = Assert.Single(
            QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest).AliasScriptProperties);

        Assert.Equal(7, property.Alias);
        Assert.Equal("QF_Alias", property.Script);
        Assert.Equal("Count", property.Name);
        Assert.Equal(3, property.Type);
    }

    [Fact]
    public void EveryEmittedRowKindIsRepresented()
    {
        var rows = new[]
        {
            "quest\t000800:Quests.esp\t1",
            "script\tQF_TestQuest",
            "fragment-script\tQF_TestQuest",
            "fragment\t10\t0\tQF_TestQuest\tFragment_Stage_0010",
            "alias\t0",
            "alias-script\t0\tQF_TestQuest_Alias",
            "unsupported\talias fill",
        };
        var properties = new[]
        {
            ScriptProperty("QF_TestQuest", "Count", 3, 7),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, string.Empty, "Stage", 3, 0, default),
            AliasScriptProperty(0, "QF_TestQuest_Alias", "Target", 1),
        };

        var data = QuestRuntime.DecodeRows(rows, properties, Quest);

        Assert.True(data.StartGameEnabled);
        Assert.Single(data.Scripts);
        Assert.Single(data.ScriptProperties);
        Assert.Equal("QF_TestQuest", data.FragmentScript);
        Assert.Single(data.FragmentProperties);
        Assert.Single(data.Fragments);
        Assert.Single(data.Aliases);
        Assert.Single(data.AliasScripts);
        Assert.Single(data.AliasScriptProperties);
        Assert.Single(data.Unsupported);
    }

    [Fact]
    public void ScriptPropertiesKeepTheirOwningScript()
    {
        var properties = new[]
        {
            ScriptProperty("QF_A", "Count", 3, 7),
            ScriptProperty("QF_B", "Count", 3, 7),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(2, data.ScriptProperties.Count);
        Assert.Contains(new QuestRuntimeProperty("QF_A", "Count", 3, 0, new QuestRuntimeValue { Integer = 7 }),
            data.ScriptProperties);
        Assert.Contains(new QuestRuntimeProperty("QF_B", "Count", 3, 0, new QuestRuntimeValue { Integer = 7 }),
            data.ScriptProperties);
    }

    [Fact]
    public void FragmentPropertiesKeepTheirOwnScriptField()
    {
        var rows = new[] { "fragment-script\tQF_TestQuest" };
        var emptyScript = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, string.Empty, "Stage", 3, 0,
                new QuestRuntimeValue { Integer = 10 }),
        };
        var namedScript = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, "QF_Other", "Stage", 3, 0,
                new QuestRuntimeValue { Integer = 10 }),
        };

        var data = QuestRuntime.DecodeRows(rows, emptyScript, Quest);

        Assert.Equal("QF_TestQuest", data.FragmentScript);
        var property = Assert.Single(data.FragmentProperties);
        Assert.Equal(string.Empty, property.Script);
        Assert.Equal(10, property.Value.Integer);

        var other = QuestRuntime.DecodeRows(rows, namedScript, Quest);

        Assert.Equal("QF_TestQuest", other.FragmentScript);
        Assert.Equal("QF_Other", Assert.Single(other.FragmentProperties).Script);
    }

    [Fact]
    public void EmbeddedNulBytesSurviveTheRowMapping()
    {
        var textBytes = new byte[] { 0x47, 0x61, 0x72, 0x64, 0x65, 0x6E, 0x00, 0x50, 0x61, 0x74, 0x63, 0x68 };
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Embedded", 2, 0,
                new QuestRuntimeValue { Text = Encoding.UTF8.GetString(textBytes) }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Empty", 2, 0,
                new QuestRuntimeValue { Text = string.Empty }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Count", 3, 0,
                new QuestRuntimeValue { Integer = 7 }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(3, data.ScriptProperties.Count);
        Assert.True(textBytes.AsSpan().SequenceEqual(data.ScriptProperties[0].Value.TextBytes!));
        Assert.Equal("Garden\0Patch", data.ScriptProperties[0].Value.Text);
        Assert.Equal(12, data.ScriptProperties[0].Value.Text!.Length);
        Assert.NotNull(data.ScriptProperties[1].Value.TextBytes);
        Assert.Empty(data.ScriptProperties[1].Value.TextBytes!);
        Assert.Equal(string.Empty, data.ScriptProperties[1].Value.Text);
        Assert.Null(data.ScriptProperties[2].Value.Text);
        Assert.Null(data.ScriptProperties[2].Value.TextBytes);
    }

    [Fact]
    public void Utf8TextSurvivesTheRowMapping()
    {
        var textBytes = new byte[] { 0x43, 0x61, 0x66, 0xC3, 0xA9 };
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Label", 2, 0,
                new QuestRuntimeValue { Text = Encoding.UTF8.GetString(textBytes) }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);
        var value = Assert.Single(data.ScriptProperties).Value;

        Assert.True(textBytes.AsSpan().SequenceEqual(value.TextBytes!));
        Assert.Equal("Café", value.Text);
    }

    [Fact]
    public void ValuesSurviveTheRowMapping()
    {
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Ratio", 4, 1,
                new QuestRuntimeValue { Real = 1.5f }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Enabled", 5, 0,
                new QuestRuntimeValue { Boolean = true }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Label", 2, 0,
                new QuestRuntimeValue { Text = "Garden\tPatch" }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Target", 1, 0,
                new QuestRuntimeValue { ObjectFormId = 0x00012345, Alias = 5 }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Stages", 13, 0,
                new QuestRuntimeValue { ElementCount = 3 }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(5, data.ScriptProperties.Count);
        Assert.Equal(1.5f, data.ScriptProperties[0].Value.Real);
        Assert.Equal(1, data.ScriptProperties[0].Flags);
        Assert.True(data.ScriptProperties[1].Value.Boolean);
        Assert.Equal("Garden\tPatch", data.ScriptProperties[2].Value.Text);
        Assert.Equal(0x00012345u, data.ScriptProperties[3].Value.ObjectFormId);
        Assert.Equal((short)5, data.ScriptProperties[3].Value.Alias);
        Assert.Equal(3u, data.ScriptProperties[4].Value.ElementCount);
    }

    private static uint FourCc(string text) =>
        (uint)text[0] | ((uint)text[1] << 8) | ((uint)text[2] << 16) | ((uint)text[3] << 24);

    private static byte[] F32(float value) => BitConverter.GetBytes(value);

    private static byte[] StoryCondition(ushort function) =>
        new byte[4].Concat(U32(0x3f800000, function, 0xfffffffd, 5, 2, 0x800, 0xffffffff)).ToArray();

    private static byte[] StoryManagerFixture(uint maxConcurrentOverride = 3u, bool malformed = false) =>
        Build(0u, Array.Empty<string>(),
            Top("SMEN", new Rec("SMEN", 0x800, new[]
            {
                ("EDID", Z("EventLoc")),
                ("PNAM", U32(0)),
                ("SNAM", U32(0)),
                ("CITC", U32(1)),
                ("CTDA", StoryCondition(70)),
                ("CIS1", Z("Region")),
                ("DNAM", U32((uint)StoryManagerNodeFlags.WarnIfNoChildQuestStarted)),
                ("XNAM", U32(5)),
                ("ENAM", U32(FourCc("CLOC")))
            })),
            Top("SMBN",
                new Rec("SMBN", 0x801, new[]
                {
                    ("EDID", Z("BranchB")),
                    ("PNAM", U32(0x800)),
                    ("SNAM", U32(0x802)),
                    ("CITC", U32(0)),
                    ("DNAM", U32((uint)StoryManagerNodeFlags.Random)),
                    ("XNAM", U32(2))
                }),
                new Rec("SMBN", 0x802, new[]
                {
                    ("EDID", Z("BranchA")),
                    ("PNAM", U32(0x800)),
                    ("SNAM", U32(0)),
                    ("CITC", U32(0)),
                    ("DNAM", U32(0)),
                    ("XNAM", U32(1))
                })),
            Top("SMQN", new Rec("SMQN", 0x803, malformed
                ? new[] { ("EDID", Z("BrokenQuestNode")), ("QNAM", U32(2)), ("NNAM", U32(0x900)) }
                : new[]
                {
                    ("EDID", Z("QuestNode")),
                    ("PNAM", U32(0x802)),
                    ("SNAM", U32(0)),
                    ("CITC", U32(1)),
                    ("CTDA", StoryCondition(277)),
                    ("CIS2", Z("Param")),
                    ("DNAM", U32((uint)(StoryManagerNodeFlags.DoAllBeforeRepeating | StoryManagerNodeFlags.SharesEvent))),
                    ("XNAM", U32(maxConcurrentOverride)),
                    ("MNAM", U32(2)),
                    ("HNAM", F32(12.5f)),
                    ("QNAM", U32(2)),
                    ("NNAM", U32(0x900)),
                    ("RNAM", F32(4.0f)),
                    ("NNAM", U32(0x901))
                })),
            Top("QUST",
                new Rec("QUST", 0x900, new[] { ("EDID", Z("QuestOne")) }),
                new Rec("QUST", 0x901, new[] { ("EDID", Z("QuestTwo")) })));

    [Fact]
    public void StoryManagerTreeAndNodeRoundTripThroughPluginAndEnvironment()
    {
        using var temp = new TempDirectory();
        var pluginPath = temp.Write("Story.esp", StoryManagerFixture());
        using var plugin = PluginFile.Read(pluginPath);

        var tree = StoryManager.ReadTree(plugin);
        Assert.Equal(4, tree.Nodes.Count);
        var rootIndex = Assert.Single(tree.Roots);
        var root = tree.Nodes[rootIndex];
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x800), root.Key);
        Assert.Equal(StoryManagerNodeKind.Event, root.Kind);
        Assert.Equal("EventLoc", root.EditorId);
        Assert.Equal(FourCc("CLOC"), root.EventType);
        Assert.Equal(StoryManagerNodeFlags.WarnIfNoChildQuestStarted, root.Flags);
        Assert.Equal(5u, root.MaxConcurrentQuests);
        var rootCond = Assert.Single(root.Conditions);
        Assert.Equal((ushort)70, rootCond.Function);
        Assert.Equal(Encoding.ASCII.GetBytes("Region"), rootCond.Parameter1Bytes);

        Assert.Equal(2, root.Children.Count);
        var firstBranch = tree.Nodes[root.Children[0]];
        var secondBranch = tree.Nodes[root.Children[1]];
        Assert.Equal("BranchA", firstBranch.EditorId);
        Assert.Equal("BranchB", secondBranch.EditorId);
        Assert.Equal(firstBranch.Key, secondBranch.PreviousNode);

        var leaf = tree.Nodes[Assert.Single(firstBranch.Children)];
        Assert.Equal(StoryManagerNodeKind.Quest, leaf.Kind);
        Assert.Equal(3u, leaf.MaxConcurrentQuests);
        Assert.Equal(2u, leaf.NumQuestsToRun);
        Assert.Equal(12.5f, leaf.HoursUntilReset);
        Assert.Equal(StoryManagerNodeFlags.DoAllBeforeRepeating | StoryManagerNodeFlags.SharesEvent, leaf.Flags);
        Assert.Equal(2, leaf.Quests.Count);
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x900), leaf.Quests[0].Quest);
        Assert.Equal(4.0f, leaf.Quests[0].HoursUntilReset);
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x901), leaf.Quests[1].Quest);
        Assert.Null(leaf.Quests[1].HoursUntilReset);

        var single = StoryManager.ReadNode(plugin, leaf.Key);
        Assert.Equal(leaf.EditorId, single.EditorId);
        Assert.Equal(leaf.Quests, single.Quests);

        var patchBytes = Build(0u, new[] { "Story.esp" },
            Top("SMQN", new Rec("SMQN", 0x00000803u, new[]
            {
                ("EDID", Z("QuestNodeOverride")),
                ("PNAM", U32(0x00000802u)),
                ("SNAM", U32(0)),
                ("CITC", U32(0)),
                ("DNAM", U32((uint)StoryManagerNodeFlags.NumQuestsToRun)),
                ("XNAM", U32(9)),
                ("MNAM", U32(4)),
                ("HNAM", F32(1.5f)),
                ("QNAM", U32(1)),
                ("NNAM", U32(0x00000901u))
            })));
        var overridePath = temp.Write("Override.esp", patchBytes);
        using var env = RadicleEnvironment.Load(new[] { pluginPath, overridePath });

        var envTree = StoryManager.ReadTreeEnv(env);
        var envLeaf = Assert.Single(envTree.Nodes, n => n.Key == leaf.Key);
        Assert.Equal("Override.esp", envLeaf.SourcePlugin);
        Assert.Equal("QuestNodeOverride", envLeaf.EditorId);
        Assert.Equal(9u, envLeaf.MaxConcurrentQuests);
        Assert.Equal(4u, envLeaf.NumQuestsToRun);
        Assert.Equal(1.5f, envLeaf.HoursUntilReset);
        Assert.Single(envLeaf.Quests);

        var envNode = StoryManager.ReadNodeEnv(env, leaf.Key);
        Assert.NotNull(envNode);
        Assert.Equal("Override.esp", envNode!.SourcePlugin);
        Assert.Null(StoryManager.ReadNodeEnv(env, new Radicle.Interop.FormKey("Story.esp", 0x999)));
    }

    [Fact]
    public void StoryManagerRejectsMalformedNodeWithParseError()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("BadStory.esp", StoryManagerFixture(malformed: true)));
        var ex = Assert.Throws<RadicleException>(() => StoryManager.ReadTree(plugin));
        Assert.Equal(Status.ParseError, ex.Status);
    }

    [Fact]
    public void BookAndColorFormWrappersMapOptionalSubrecordsToNulls()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Typed.esm", Build(1, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[]
            {
                ("FULL", Z("Grognak")), ("DATA", U32(75).Concat(F32(0.5f)).ToArray()),
                ("DNAM", new byte[] { 0x10 }.Concat(U32(0x820, 12, 24)).ToArray()),
            }),
                new Rec("BOOK", 0x801, new[] { ("DNAM", new byte[] { 0x02 }.Concat(U32(0x820, 0, 0)).ToArray()) })),
            Top("CLFM", new Rec("CLFM", 0x810, new[] { ("EDID", Z("Rgb")), ("FNAM", U32(1)), ("CNAM", new byte[] { 0x10, 0x20, 0x30, 0 }) }),
                new Rec("CLFM", 0x811, new[] { ("EDID", Z("Ramp")), ("FNAM", U32(3)), ("CNAM", F32(0.25f)) }),
                new Rec("CLFM", 0x812, new[] { ("FNAM", U32(1)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        FormKey K(uint id) => new("Typed.esm", id);

        var taught = env.Book(env.Winner(K(0x800))!.Value);
        Assert.Equal("Grognak", taught.FullName.Text);
        Assert.Equal(75u, taught.Value);
        Assert.Equal(0.5f, taught.Weight);
        Assert.Equal((byte)0x10, taught.Flags);
        Assert.Equal(K(0x820), taught.TeachesForm);
        Assert.Equal(12u, taught.TextOffsetX);
        Assert.Equal(24u, taught.TextOffsetY);

        var bare = env.Book(env.Winner(K(0x801))!.Value);
        Assert.Equal(NameKind.Absent, bare.FullName.Kind);
        Assert.Null(bare.Value);
        Assert.Null(bare.Weight);
        Assert.Equal((byte)0x02, bare.Flags);
        Assert.Equal(0x820u, bare.TeachesRaw);
        Assert.Null(bare.TeachesForm);

        var rgb = env.ColorForm(env.Winner(K(0x810))!.Value)!;
        Assert.Equal("Rgb", rgb.EditorId);
        Assert.Equal(new byte[] { 0x10, 0x20, 0x30, 0 }, rgb.Rgba);
        var ramp = env.ColorForm(env.Winner(K(0x811))!.Value)!;
        Assert.Equal(0.25f, ramp.RemappingIndex);
        Assert.Equal(new byte[4], ramp.Rgba);
        Assert.Null(env.ColorForm(env.Winner(K(0x812))!.Value));
    }
}
