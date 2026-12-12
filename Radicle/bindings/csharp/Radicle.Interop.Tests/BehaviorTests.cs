using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class BehaviorTests
{
    private static byte[] Floats(int count) => F32(Enumerable.Range(0, count).Select(i => i + 0.5f).ToArray());
    private static byte[] Condition(ushort function) => new byte[] { 0xE1, 0, 0, 0 }.Concat(U32(0)).Concat(BitConverter.GetBytes(function))
        .Concat(new byte[2]).Concat(U32(unchecked((uint)-7), 0, 0, 0, uint.MaxValue)).ToArray();

    [Fact]
    public void PackageGetterCopiesEncodedValuesScopedLinksAndOpaqueInputConditions()
    {
        using var temp = new TempDirectory();
        var data = U32(0x80000001).Concat(new byte[] { 0xFE, 7, 3, 0xAB, 1, 0x80, 0xAD, 0xDE }).ToArray();
        var schedule = new byte[] { 255, 255, 255, 255, 255, 0, 0, 0 }.Concat(U32(uint.MaxValue)).ToArray();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("PACK", new Rec("PACK", 0x800, new[] {
            ("PKDT", data), ("PSDT", schedule), ("CNAM", U32(0x810)), ("QNAM", U32(0x811)), ("CTDA", Condition(14)),
            ("CIS1", Z("operand")), ("PKCU", U32(4, 0x812, 9)), ("ANAM", Z("unknown-input")), ("CNAM", U32(0xAABBCCDD)),
            ("CTDA", Condition(15)), ("POBA", Array.Empty<byte>()), ("INAM", U32(0x813)), ("POEA", Array.Empty<byte>()),
            ("INAM", U32(0x814)), ("POCA", Array.Empty<byte>()), ("INAM", U32(0)) }))));
        Package package;
        using (var env = RadicleEnvironment.Load(new[] { path })) package = env.Package(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.Equal((byte)0xFE, package.Data!.Type); Assert.Equal((ushort)0x8001, package.Data.InterruptFlags);
        Assert.Equal((sbyte)-1, package.Schedule!.Month); Assert.Equal((sbyte)-1, package.Schedule.Minute); Assert.Equal(uint.MaxValue, package.Schedule.DurationMinutes);
        Assert.Equal((ushort)0xDEAD, package.Data.TrailingValue);
        Assert.Equal(new FormKey("Behavior.esm", 0x812), package.Counter!.TemplatePackage); Assert.Equal(new FormKey("Behavior.esm", 0x810), package.CombatStyle);
        Assert.Equal(new FormKey("Behavior.esm", 0x813), package.BeginIdle); Assert.Equal(new FormKey("Behavior.esm", 0x814), package.EndIdle); Assert.Null(package.ChangeIdle);
        Assert.Equal((ushort)14, Assert.Single(package.Conditions).Function); Assert.Equal("operand", package.Conditions[0].Parameter1String);
        Assert.Equal("CNAM", package.Opaque[1].Signature); Assert.Equal(U32(0xAABBCCDD), package.Opaque[1].Bytes);
    }

    [Theory]
    [InlineData(9, 3)]
    [InlineData(9, 4)]
    [InlineData(9, 5)]
    [InlineData(10, 3)]
    [InlineData(10, 4)]
    [InlineData(10, 5)]
    public void CombatStyleGetterCopiesAllStoredTailVariantsAndIntegerSlot(int meleeCount, int rangeCount)
    {
        using var temp = new TempDirectory();
        var close = Floats(9).Concat(U32(0xFFFFFFFE)).Concat(F32(0.5f)).ToArray();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("CSTY", new Rec("CSTY", 0x800,
            new[] { ("CSGD", Floats(12)), ("CSME", Floats(meleeCount)), ("CSLR", Floats(rangeCount)), ("CSCR", close),
                ("CSFL", Floats(8)), ("CSRA", F32(0.75f)), ("CSCV", F32(0.25f)), ("DATA", U32(0x80000001)) }))));
        CombatStyle style;
        using (var env = RadicleEnvironment.Load(new[] { path })) style = env.CombatStyle(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.Equal(meleeCount, style.Melee.Length); Assert.Equal(rangeCount, style.LongRange.Length); Assert.Equal(11.5f, style.General![11]);
        Assert.Equal(7.5f, style.Flight![7]); Assert.Equal(0xFFFFFFFEu, style.CloseRange!.ThrowMaxTargets); Assert.Equal(0.5f, style.CloseRange.FlankVariance);
        Assert.Equal(0x80000001u, style.Flags); Assert.Equal(0.75f, style.RangedAccuracy); Assert.Equal(0.25f, style.CoverSearch);
    }

    [Fact]
    public void PackageLocationAndTargetCopiesRetainIndicesRawValuesAndOpaqueBytes()
    {
        using var temp = new TempDirectory();
        var location = U32(6, 0x810, uint.MaxValue);
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("PACK", new Rec("PACK", 0x800, new[] {
            ("IDLA", U32(0x810, 0)), ("PKCU", U32(0, 0, 9)), ("PLDT", location), ("PLDT", U32(14, 99, 7, uint.MaxValue)),
            ("PTDA", U32(7, 0x811, uint.MaxValue)), ("PTDA", U32(4, 33, 0x80000000)), ("PLDT", U32(255, 1, 2)) }))));
        Package package;
        using (var env = RadicleEnvironment.Load(new[] { path })) package = env.Package(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.Equal(2, package.Locations.Count); Assert.Equal((nuint)2, package.Locations[0].SubrecordIndex);
        Assert.Null(package.Locations[0].ItemIndex); Assert.Equal(new FormKey("Behavior.esm", 0x810), package.Locations[0].Form);
        Assert.Equal(-1, package.Locations[0].Radius); Assert.Equal(uint.MaxValue, package.Locations[1].ItemIndex);
        Assert.Null(package.Locations[1].Form); Assert.Equal(99u, package.Locations[1].Value);
        Assert.Equal(2, package.Targets.Count); Assert.Equal(-1, package.Targets[0].CountOrDistance);
        Assert.Equal(new FormKey("Behavior.esm", 0x811), package.Targets[0].Form); Assert.Null(package.Targets[1].Form);
        Assert.Equal(int.MinValue, package.Targets[1].CountOrDistance); Assert.Equal(location, package.Opaque[0].Bytes);
        Assert.Equal(5, package.Opaque.Count);
        Assert.Equal(2, package.IdleAnimations.Count); Assert.Equal(new FormKey("Behavior.esm", 0x810), package.IdleAnimations[0]);
        Assert.Null(package.IdleAnimations[1]);
        Assert.Equal(PackageLocationType.NearLinkedReference, package.Locations[0].Kind);
        Assert.Equal(PackageLocationType.AliasCollectionItem, package.Locations[1].Kind);
        Assert.Equal(PackageTargetType.Keyword, package.Targets[0].Kind);
        Assert.Equal(PackageTargetType.QuestReferenceAlias, package.Targets[1].Kind);
    }

    [Fact]
    public void PackageEnumValuesMatchTheNativeNameTablesAndKnownKindRejectsOutOfRangeTypes()
    {
        var locationNames = new[]
        {
            "near reference", "in cell", "near package start", "near editor location", "resolved from search result",
            "resolved from search result", "near linked reference", "at package location (unproven: no type 7 arm found, RE-015)",
            "quest alias", "location handle (derived)", "named special reference",
            "input ID matched against the data-input set (RE-015)", "near self", "entire editor location cell", "alias collection item",
        };
        Assert.Equal(locationNames.Length, Enum.GetValues<PackageLocationType>().Length);
        foreach (var type in Enum.GetValues<PackageLocationType>())
            Assert.Equal(locationNames[(int)type], RadicleEnvironment.PackageLocationTypeName((int)type));
        var targetNames = new[]
        {
            "specific reference", "object id", "object type", "linked reference", "quest reference alias", "special reference",
            "self", "keyword", "alias collection item",
        };
        Assert.Equal(targetNames.Length, Enum.GetValues<PackageTargetType>().Length);
        foreach (var type in Enum.GetValues<PackageTargetType>())
            Assert.Equal(targetNames[(int)type], RadicleEnvironment.PackageTargetTypeName((int)type));
        Assert.True(new PackageLocation(0, 14, 0, null, null, null).IsKnownKind);
        Assert.False(new PackageLocation(0, 15, 0, null, null, null).IsKnownKind);
        Assert.True(new PackageTarget(0, 8, 0, 0, null).IsKnownKind);
        Assert.False(new PackageTarget(0, -1, 0, 0, null).IsKnownKind);
    }

    [Fact]
    public void IdleGetterCopiesStringsConditionsAndSelectionBytes()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("IDLE", new Rec("IDLE", 0x800, new[] {
            ("ANAM", U32(0x810, 0)), ("DATA", new byte[] { 255, 254, 0x81, 9, 0x34, 0x12 }), ("DNAM", Z("graph.hkx")),
            ("ENAM", Z("event")), ("GNAM", Z("animation.hkx")), ("CTDA", Condition(14)), ("CIS1", Z("operand")) }))));
        Idle idle;
        using (var env = RadicleEnvironment.Load(new[] { path })) idle = env.Idle(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.Equal(new IdleData(255, 254, 0x81, 9, 0x1234), idle.Data); Assert.Equal(new FormKey("Behavior.esm", 0x810), idle.Parent);
        Assert.Null(idle.Previous); Assert.Equal("graph.hkx", idle.BehaviorGraph); Assert.Equal("event", idle.AnimationEvent); Assert.Equal("animation.hkx", idle.AnimationFile);
        var c = Assert.Single(idle.Conditions); Assert.Equal((ushort)14, c.Function); Assert.Equal(-7, c.Param1); Assert.Equal("operand", c.Parameter1String);
    }

    [Fact]
    public void PackageProcedureGetterCopiesInputsNodesLeafRangesAndNameTables()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("PACK", new Rec("PACK", 0x800, new[] {
            ("PKCU", U32(2, 0, 9)), ("ANAM", Z("Int")), ("CNAM", U32(5)), ("ANAM", Z("Bool")), ("CNAM", new byte[] { 1 }),
            ("UNAM", new byte[] { 0 }), ("UNAM", new byte[] { 1 }), ("XNAM", new byte[] { 7 }),
            ("ANAM", Z("Sequence")), ("CITC", U32(1)), ("CTDA", Condition(14)), ("PRCB", U32(1, 0)), ("ANAM", Z("Procedure")),
            ("CITC", U32(0)), ("PNAM", Z("Travel")), ("FNAM", U32(1)), ("UNAM", new byte[] { 0 }), ("BNAM", Z("Target")),
            ("PNAM", U32(1)), ("POBA", Array.Empty<byte>()) }))));
        PackageProcedureTree tree;
        using (var env = RadicleEnvironment.Load(new[] { path })) tree = env.PackageProcedure(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.True(tree.Decoded); Assert.Equal((nuint)1, tree.RegionBegin); Assert.Equal((nuint)19, tree.RegionEnd); Assert.Equal((byte)7, tree.NextInputId);
        Assert.Equal(2, tree.Inputs.Count); Assert.Equal("Int", tree.Inputs[0].TypeName); Assert.Equal((nuint)1, tree.Inputs[0].SubrecordBegin);
        Assert.Equal((nuint)3, tree.Inputs[0].SubrecordEnd); Assert.Equal((byte)0, tree.Inputs[0].Index);
        Assert.Equal("Bool", tree.Inputs[1].TypeName); Assert.Equal((byte)1, tree.Inputs[1].Index);
        Assert.Equal(2, tree.Nodes.Count);
        Assert.False(tree.Nodes[0].IsLeaf); Assert.Equal("Sequence", tree.Nodes[0].Name); Assert.Equal(1u, tree.Nodes[0].ConditionCount);
        Assert.Equal(1u, tree.Nodes[0].ChildCount); Assert.Equal(0u, tree.Nodes[0].Flags); Assert.Equal(new nuint[] { 1 }, tree.Nodes[0].Children);
        Assert.True(tree.Nodes[1].IsLeaf); Assert.Equal("Travel", tree.Nodes[1].Name); Assert.Null(tree.Nodes[1].Flags);
        Assert.Equal(PackageBranchType.Sequence, tree.Nodes[0].BranchType);
        Assert.Equal(PackageBranchType.Procedure, tree.Nodes[1].BranchType);
        Assert.Equal(1u, tree.Nodes[1].LeafFlags);
        Assert.Equal("Target", tree.Inputs[0].DisplayName);
        Assert.Equal(1u, tree.Inputs[0].InputFlags);
        Assert.Equal((ushort)14, Assert.Single(tree.Nodes[0].Conditions).Function);
        Assert.Equal((nuint)15, tree.Nodes[1].OpaqueBegin); Assert.Equal((nuint)16, tree.Nodes[1].OpaqueEnd);
        Assert.Equal("near reference", RadicleEnvironment.PackageLocationTypeName(0)); Assert.Null(RadicleEnvironment.PackageLocationTypeName(15));
        Assert.Equal("alias collection item", RadicleEnvironment.PackageTargetTypeName(8)); Assert.Null(RadicleEnvironment.PackageTargetTypeName(9));
    }

    [Fact]
    public void PackageProcedureResolvesNestedBranchesBindingsTypedInputsConditionsAndTemplates()
    {
        using var temp = new TempDirectory();
        var tmplPkdt = U32(0).Concat(new byte[] { 0x13, 0, 1, 0, 0, 0, 0, 0 }).ToArray();
        var instPkdt = U32(0).Concat(new byte[] { 0x12, 0, 0, 0, 0, 0, 0, 0 }).ToArray();
        var pfo2 = U32(0x10, 0x20).Concat(new byte[] { 4, 0, 8, 0, 2, 0, 0, 0 }).ToArray();
        var pdto = new byte[] { 1, 0, 0, 0, (byte)'G', (byte)'R', (byte)'E', (byte)'E' };
        var path = temp.Write("PackExec.esm", Build(1, Array.Empty<string>(), Top("PACK",
            new Rec("PACK", 0x800, new[] {
                ("PKDT", tmplPkdt), ("PKCU", U32(5, 0, 3)),
                ("ANAM", Z("Location")), ("PLDT", U32(0, 0x820, 128, 0)),
                ("ANAM", Z("SingleRef")), ("PTDA", U32(0, 0x821, 1)),
                ("ANAM", Z("Bool")), ("CNAM", new byte[] { 1 }),
                ("ANAM", Z("Float")), ("CNAM", F32(2.5f)),
                ("ANAM", Z("Topic")), ("PDTO", pdto),
                ("UNAM", new byte[] { 1 }), ("UNAM", new byte[] { 3 }), ("UNAM", new byte[] { 5 }),
                ("UNAM", new byte[] { 7 }), ("UNAM", new byte[] { 9 }), ("XNAM", new byte[] { 10 }),
                ("ANAM", Z("Sequence")), ("CITC", U32(1)), ("CTDA", Condition(14)), ("CIS1", Z("BranchOp")), ("PRCB", U32(2, 5)),
                ("ANAM", Z("Simultaneous")), ("CITC", U32(0)), ("PRCB", U32(1, 0)),
                ("ANAM", Z("Procedure")), ("CITC", U32(1)), ("CTDA", Condition(15)), ("CIS2", Z("LeafOp")),
                ("PNAM", Z("Travel")), ("FNAM", U32(1)), ("PKC2", new byte[] { 1 }), ("PKC2", new byte[] { 0xFF }), ("PKC2", new byte[] { 5 }),
                ("PFO2", pfo2),
                ("ANAM", Z("Stacked")), ("CITC", U32(0)), ("PRCB", U32(1, 0)),
                ("ANAM", Z("Procedure")), ("CITC", U32(0)), ("PNAM", Z("UseItemAt")), ("FNAM", U32(1)),
                ("PKC2", new byte[] { 1 }), ("PKC2", new byte[] { 3 }), ("PKC2", new byte[] { 7 }),
                ("UNAM", new byte[] { 1 }), ("BNAM", Z("Travel Destination")), ("PNAM", U32(1)),
                ("UNAM", new byte[] { 3 }), ("BNAM", Z("Item Target")), ("PNAM", U32(1)),
                ("POBA", Array.Empty<byte>()) }),
            new Rec("PACK", 0x801, new[] {
                ("PKDT", instPkdt), ("PKCU", U32(1, 0x800, 3)),
                ("ANAM", Z("Location")), ("PLDT", U32(0, 0x825, 64, 0)),
                ("UNAM", new byte[] { 1 }), ("POBA", Array.Empty<byte>()) }))));
        PackageProcedureTree rawTemplate;
        PackageProcedureTree resolvedInstance;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            rawTemplate = env.PackageProcedure(env.Winner(new FormKey("PackExec.esm", 0x800))!.Value);
            resolvedInstance = env.ResolvePackageProcedure(env.Winner(new FormKey("PackExec.esm", 0x801))!.Value);
        }
        Assert.True(rawTemplate.Decoded);
        Assert.False(rawTemplate.ResolvedFromTemplate);
        Assert.Equal(3u, rawTemplate.Version);
        Assert.Equal(5, rawTemplate.Inputs.Count);
        Assert.Equal("Travel Destination", rawTemplate.Inputs[0].DisplayName);
        Assert.Equal(1u, rawTemplate.Inputs[0].InputFlags);
        Assert.Equal(new FormKey("PackExec.esm", 0x820), rawTemplate.Inputs[0].Location!.Form);
        Assert.Equal(128, rawTemplate.Inputs[0].Location!.Radius);
        Assert.Equal(new FormKey("PackExec.esm", 0x821), rawTemplate.Inputs[1].Target!.Form);
        Assert.Equal(1, rawTemplate.Inputs[1].Target!.CountOrDistance);
        Assert.True(rawTemplate.Inputs[2].Boolean);
        Assert.Equal(2.5f, rawTemplate.Inputs[3].Real);
        Assert.Equal(1u, rawTemplate.Inputs[4].Topic!.Type);
        Assert.Equal("GREE", rawTemplate.Inputs[4].Topic!.Subtype);

        Assert.Equal(5, rawTemplate.Nodes.Count);
        Assert.Equal(PackageBranchType.Sequence, rawTemplate.Nodes[0].BranchType);
        Assert.Equal("BranchOp", Assert.Single(rawTemplate.Nodes[0].Conditions).Parameter1String);
        Assert.Equal(PackageBranchType.Simultaneous, rawTemplate.Nodes[1].BranchType);
        Assert.Equal("Travel", rawTemplate.Nodes[2].Name);
        Assert.Equal(new byte[] { 1, 0xFF, 5 }, rawTemplate.Nodes[2].InputBindings);
        Assert.Equal("LeafOp", Assert.Single(rawTemplate.Nodes[2].Conditions).Parameter2String);
        Assert.Equal(new PackageFlagOverride(0x10u, 0x20u, 4, 8, 2), rawTemplate.Nodes[2].FlagOverride);
        Assert.Equal(PackageBranchType.Stacked, rawTemplate.Nodes[3].BranchType);
        Assert.Equal("UseItemAt", rawTemplate.Nodes[4].Name);
        Assert.Equal(new byte[] { 1, 3, 7 }, rawTemplate.Nodes[4].InputBindings);

        Assert.True(resolvedInstance.Decoded);
        Assert.True(resolvedInstance.ResolvedFromTemplate);
        Assert.Equal(new FormKey("PackExec.esm", 0x800), resolvedInstance.TemplatePackage);
        Assert.Equal(5, resolvedInstance.Nodes.Count);
        Assert.Equal("UseItemAt", resolvedInstance.Nodes[4].Name);
        Assert.Equal("Travel Destination", resolvedInstance.Inputs[0].DisplayName);
        Assert.False(resolvedInstance.Inputs[0].FromTemplate);
        Assert.Equal(new FormKey("PackExec.esm", 0x825), resolvedInstance.Inputs[0].Location!.Form);
        Assert.Equal(64, resolvedInstance.Inputs[0].Location!.Radius);
        Assert.True(resolvedInstance.Inputs[1].FromTemplate);
        Assert.Equal((nuint)0, resolvedInstance.Inputs[1].SubrecordBegin);
        Assert.Equal(new FormKey("PackExec.esm", 0x821), resolvedInstance.Inputs[1].Target!.Form);
        Assert.Equal((nuint)0, resolvedInstance.Nodes[2].OpaqueBegin);
    }

    [Fact]
    public void PackageProcedureFallsBackToOneOpaqueRegionForUnregisteredLeafNames()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("PACK", new Rec("PACK", 0x800, new[] {
            ("PKCU", U32(0, 0, 9)), ("ANAM", Z("Procedure")), ("CITC", U32(0)), ("PNAM", Z("Dance")), ("POBA", Array.Empty<byte>()) }))));
        PackageProcedureTree tree;
        using (var env = RadicleEnvironment.Load(new[] { path })) tree = env.PackageProcedure(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
        Assert.False(tree.Decoded); Assert.Empty(tree.Inputs); Assert.Empty(tree.Nodes); Assert.Null(tree.NextInputId);
        Assert.Equal((nuint)1, tree.RegionBegin); Assert.Equal((nuint)4, tree.RegionEnd);
    }

    [Fact]
    public void RaceSubgraphsAndFurnitureKeywordsCopyRowsNullLinksAndEmptyBlocks()
    {
        using var temp = new TempDirectory();
        var flags = new byte[] { 2, 0, 1, 0 };
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(),
            Top("RACE", new Rec("RACE", 0x800, new[] { ("SAKD", U32(0x810)), ("STKD", U32(0)), ("SGNM", Z("graph.hkx")), ("SAPT", Z("a/b")),
                ("SAPT", Z("a")), ("SRAF", flags), ("SRAF", new byte[] { 0, 0, 0, 0 }) })),
            Top("FURN", new Rec("FURN", 0x801, new[] { ("KSIZ", U32(2)), ("KWDA", U32(0x812, 0)) }))));
        IReadOnlyList<RaceSubgraphRow> rows;
        IReadOnlyList<FormKey?> keywords;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            rows = env.RaceSubgraphs(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
            keywords = env.FurnitureKeywords(env.Winner(new FormKey("Behavior.esm", 0x801))!.Value);
        }
        Assert.Equal(2, rows.Count);
        Assert.Equal((ushort)2, rows[0].Role); Assert.Equal((ushort)1, rows[0].Perspective); Assert.Equal("graph.hkx", rows[0].BehaviorGraph);
        Assert.Equal(new FormKey?[] { new FormKey("Behavior.esm", 0x810) }, rows[0].ActorKeywords);
        Assert.Equal(new FormKey?[] { null }, rows[0].TargetKeywords); Assert.Equal(new[] { "a/b", "a" }, rows[0].PathPrefixes);
        Assert.Empty(rows[1].ActorKeywords); Assert.Empty(rows[1].TargetKeywords); Assert.Empty(rows[1].PathPrefixes);
        Assert.Null(rows[1].BehaviorGraph); Assert.Equal((ushort)0, rows[1].Role);
        Assert.Equal(new FormKey?[] { new FormKey("Behavior.esm", 0x812), null }, keywords);
    }
}

public class BehaviorAuthoringTests
{
    [Fact]
    public void PackageDiscriminatedFieldsAndIdleStringsRoundTripThroughReaders()
    {
        using var temp = new TempDirectory();
        var input = temp.Write("Behavior.esp", Build(0, Array.Empty<string>(),
            Top("PACK", new Rec("PACK", 0x800, new[] { ("PKDT", new byte[12]), ("PSDT", new byte[12]),
                ("CNAM", U32(0x801)), ("PKCU", U32(1,0,9)), ("ANAM", Z("Integer")), ("CNAM", U32(0x802)),
                ("PLDT", U32(4,0x802)), ("PLDT", U32(6,0, uint.MaxValue)), ("PLDT", U32(0xAABBCC06,0,0)),
                ("PTDA", U32(4,33,0)), ("XNAM", Array.Empty<byte>()), ("POBA", Array.Empty<byte>()), ("INAM", U32(0)),
                ("POEA", Array.Empty<byte>()), ("INAM", U32(0)), ("POCA", Array.Empty<byte>()), ("INAM", U32(0)) })),
            Top("CSTY", new Rec("CSTY",0x801, new[] { ("DATA", U32(0)) })),
            Top("MISC", new Rec("MISC",0x802, Array.Empty<(string,byte[])>())),
            Top("IDLE", new Rec("IDLE",0x803, new[] { ("ANAM",new byte[8]), ("DATA",new byte[6]), ("ENAM",Z("event")) }))));
        var pack = new FormKey("Behavior.esp",0x800);
        var idle = new FormKey("Behavior.esp",0x803);
        var output = System.IO.Path.Combine(temp.Path,"out","Behavior.esp");
        using (var plugin = PluginFile.Read(input))
        {
            Assert.Equal(1,plugin.FieldCount(pack,"PACK\\CombatStyle"));
            Assert.True(plugin.SetScalar(pack,"PACK\\Month","-1"));
            Assert.True(plugin.SetScalar(pack,"PACK\\DurationMinutes","4294967295"));
            Assert.True(plugin.SetScalar(pack,"PACK\\LocationRadius","-2",1));
            Assert.True(plugin.SetScalar(pack,"PACK\\TargetAlias","-3"));
            Assert.True(plugin.SetFormLink(pack,"PACK\\LocationObject",null));
            Assert.True(plugin.SetFormLink(pack,"PACK\\Idles",idle,2));
            Assert.True(plugin.SetString(idle,"IDLE\\AnimationEvent","edited"));
            Assert.True(plugin.SetScalar(idle,"IDLE\\ReplayDelay","65535"));
            var before = plugin.ToBytes();
            Assert.False(plugin.SetScalar(pack,"PACK\\LocationRadius","1",0));
            Assert.False(plugin.SetScalar(pack,"PACK\\LocationRadius","1",2));
            Assert.Equal(Status.InvalidArgument,Assert.Throws<RadicleException>(() => plugin.RemoveSubrecord(pack,"PKCU")).Status);
            Assert.Equal(before,plugin.ToBytes());
            plugin.Write(output);
        }
        using var env = RadicleEnvironment.Load(new[] { output });
        var decoded = env.Package(env.Winner(pack)!.Value);
        Assert.Equal(uint.MaxValue,decoded.Schedule!.DurationMinutes); Assert.Equal((sbyte)-1,decoded.Schedule.Month);
        Assert.Equal(2,decoded.Locations.Count); Assert.Null(decoded.Locations[0].Radius); Assert.Null(decoded.Locations[0].Form);
        Assert.Equal(-2,decoded.Locations[1].Radius); Assert.Equal(-3,unchecked((int)decoded.Targets[0].Value));
        Assert.Equal(idle,decoded.ChangeIdle); Assert.Equal(U32(0x802),decoded.Opaque.Single(p => p.Signature=="CNAM").Bytes);
        var animation = env.Idle(env.Winner(idle)!.Value);
        Assert.Equal("edited",animation.AnimationEvent); Assert.Equal((ushort)65535,animation.Data!.ReplayDelay);
    }

    [Fact]
    public void CreateDefaultsAndOptionalStringAddRemoveArePublic()
    {
        using var plugin = PluginFile.Create("Behavior.esp");
        var style = plugin.CreateRecord("CSTY","NewStyle");
        Assert.True(plugin.SetScalar(style,"CSTY\\OffensiveMult","0.75"));
        Assert.False(plugin.SetScalar(new FormKey("Behavior.esp",0x999),"CSTY\\OffensiveMult","1"));
        Assert.Equal(Status.InvalidArgument,Assert.Throws<RadicleException>(() => plugin.SetScalar(style,"CSTY\\NoSuchField","1")).Status);
        var idle = plugin.CreateRecord("IDLE","NewIdle");
        Assert.True(plugin.AddSubrecord(idle,"DNAM")); Assert.True(plugin.SetString(idle,"IDLE\\BehaviorGraph","new.hkx"));
        Assert.True(plugin.RemoveSubrecord(idle,"DNAM"));
        Assert.Equal(Status.InvalidArgument,Assert.Throws<RadicleException>(() => plugin.CreateRecord("PACK","Refused")).Status);
        Assert.Equal(Status.InvalidArgument,Assert.Throws<RadicleException>(() => plugin.RemoveSubrecord(style,"CSGD")).Status);
    }
}
