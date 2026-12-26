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

    private static byte[] PairedCondition(uint runOn) => new byte[] { 0xE1, 0, 0, 0 }.Concat(U32(0)).Concat(BitConverter.GetBytes((ushort)14))
        .Concat(new byte[2]).Concat(U32(0, 0, runOn, 0, uint.MaxValue)).ToArray();

    [Fact]
    public void IdlePairedGetterClassifiesKillmoveSingleActorAndContainerIdles()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Behavior.esm", Build(1, Array.Empty<string>(), Top("IDLE",
            new Rec("IDLE", 0x800, new[] {
                ("ANAM", U32(0x810, 0x811)), ("DATA", new byte[] { 1, 2, 0x0C, 3, 0x10, 0 }), ("DNAM", Z("Actors\\Character\\Behaviors\\0_Master.hkx")),
                ("ENAM", Z("pa_KillMove1HMDecap")), ("GNAM", Z("Actors\\Character\\Animations\\Paired\\KillMove_1HM.hkx")), ("CTDA", PairedCondition(3)) }),
            new Rec("IDLE", 0x801, new[] {
                ("ANAM", U32(0x810, 0)), ("DATA", new byte[] { 0, 0, 0, 1, 0, 0 }), ("DNAM", Z("Actors\\Character\\Behaviors\\0_Master.hkx")),
                ("ENAM", Z("IdleSalute")), ("CTDA", PairedCondition(0)) }),
            new Rec("IDLE", 0x802, new[] { ("ANAM", U32(0, 0)), ("DATA", new byte[] { 0, 0, 0x03, 0, 0, 0 }) }))));
        IdlePaired killmove, single, container;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            killmove = env.IdlePaired(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
            single = env.IdlePaired(env.Winner(new FormKey("Behavior.esm", 0x801))!.Value);
            container = env.IdlePaired(env.Winner(new FormKey("Behavior.esm", 0x802))!.Value);
        }
        Assert.True(killmove.IsPaired); Assert.True(killmove.IsKillmove); Assert.True(killmove.HasTargetCondition);
        Assert.Equal((byte)2, killmove.ActorCount); Assert.Equal(3u, killmove.ActorSlotMask);
        Assert.Equal(new FormKey("Behavior.esm", 0x810), killmove.Parent); Assert.Equal(new FormKey("Behavior.esm", 0x811), killmove.Previous);
        Assert.Equal("pa_KillMove1HMDecap", killmove.AnimationEvent);
        Assert.Equal("Actors\\Character\\Animations\\Paired\\KillMove_1HM.hkx", killmove.PairedClipPath);
        Assert.Equal(3u, Assert.Single(killmove.Conditions).RunOn);
        Assert.False(single.IsPaired); Assert.False(single.IsKillmove); Assert.False(single.HasTargetCondition);
        Assert.Equal((byte)1, single.ActorCount); Assert.Equal(1u, single.ActorSlotMask);
        Assert.True(container.IsParent); Assert.True(container.IsSequence); Assert.False(container.IsPaired);
        Assert.Equal((byte)0, container.ActorCount); Assert.Equal(0u, container.ActorSlotMask);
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
            Top("RACE", new Rec("RACE", 0x800, new[] { ("NAM3", Array.Empty<byte>()), ("MNAM", Array.Empty<byte>()), ("MODL", Z("male.hkx")),
                ("SAKD", U32(0x810)), ("STKD", U32(0)), ("SGNM", Z("graph.hkx")), ("SAPT", Z("a/b")),
                ("SAPT", Z("a")), ("SRAF", flags), ("SRAF", new byte[] { 0, 0, 0, 0 }) })),
            Top("FURN", new Rec("FURN", 0x801, new[] { ("KSIZ", U32(2)), ("KWDA", U32(0x812, 0)) }))));
        IReadOnlyList<RaceSubgraphRow> rows;
        IReadOnlyList<FormKey?> keywords;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            rows = env.RaceSubgraphs(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value);
            keywords = env.FurnitureKeywords(env.Winner(new FormKey("Behavior.esm", 0x801))!.Value);
            // Regression: the managed root graph call swaps the sexes or returns a freed or empty path.
            Assert.Equal(new RaceBehaviorGraphs("male.hkx", null), env.RaceBehaviorGraphs(env.Winner(new FormKey("Behavior.esm", 0x800))!.Value));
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

public class GameplayRulesTests
{
    [Fact]
    public void SpawnLevelReportsTheStoredLevelAndTheZoneLevel()
    {
        using var temp = new TempDirectory();
        using var env = LoadWithLevelScaling(temp, 0.5f, RichNpc());
        var npc = env.Winner(Key(Npc))!.Value;
        Assert.Equal(new ActorLevelResult(12, 12, LevelReason.Fixed, 0), env.ActorLevelForSpawn(npc, 50, 0));
        var zoned = env.ActorLevelForSpawn(npc, 50, 0, Key(Zone));
        Assert.Equal(12u, zoned.Level);
        Assert.Equal(30u, zoned.ZoneLevel);
        Assert.Equal(LevelReason.Fixed, zoned.Reason);
        Assert.Equal(30u, env.EncounterZoneLevel(Key(Zone), 50));
    }

    [Fact]
    public void ZoneLevelIsUnprovenWithoutTheLevelScalingSetting()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var npc = env.Winner(Key(Npc))!.Value;
        var unproven = env.ActorLevelForSpawn(npc, 50, 0, Key(Zone));
        Assert.Equal((0u, LevelReason.ZoneUnproven), (unproven.ZoneLevel, unproven.Reason));
        Assert.Null(env.EncounterZoneLevel(Key(Zone), 50));
        Assert.Equal(10u, env.EncounterZoneLevel(Key(Zone), 5));
    }

    [Fact]
    public void SpawnLevelRefusesAKeyThatIsNotAZone()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var npc = env.Winner(Key(Npc))!.Value;
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => env.ActorLevelForSpawn(npc, 50, 0, Key(FactionD))).Status);
    }

    [Fact]
    public void CombatProfileReportsTheStoredStyleOrTheUnprovenFallback()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc(), NpcWithoutStyle());
        var own = env.CombatProfile(env.Winner(Key(Npc))!.Value);
        Assert.Equal(new CombatProfileResult(Key(Npc), Key(Style), CombatStyleSource.OwnRecord), own);
        var absent = env.CombatProfile(env.Winner(Key(NoStyleNpc))!.Value);
        Assert.Null(absent.Style);
        Assert.Equal(CombatStyleSource.AbsentFallbackUnproven, absent.Source);
    }

    [Fact]
    public void CrimeRulesDecodeTheStoredValues()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var rules = env.CrimeRules(env.Winner(Key(CrimeFaction))!.Value);
        Assert.Equal(Key(CrimeFaction), rules.Faction);
        Assert.Equal(new CrimeValuesResult(1, 1, 10, 20, 30, 40, 50), rules.Values);
        Assert.Equal(0.5f, rules.StealMultiplier);
        Assert.Equal((ushort)60, rules.Escape);
        Assert.Equal((ushort)70, rules.Werewolf);
        Assert.Null(rules.SharedCrimeList);
    }

    [Fact]
    public void OwnershipFollowsTheRequiredFactionRank()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var members = new[] { new NpcFaction(Key(FactionA), 3) };
        Assert.True(env.OwnershipAllowed(Key(FactionA), Key(Npc), members, 2));
        Assert.False(env.OwnershipAllowed(Key(FactionA), Key(Npc), members, 4));
        Assert.True(env.OwnershipAllowed(Key(Npc), Key(Npc), System.Array.Empty<NpcFaction>(), 99));
    }
}

public class ActorStateTests
{
    private static FormKey Key(string plugin, uint local) => new(plugin, local);

    private static ActorStateRecord Populated(byte[]? tail = null) => new(
        new ActorReference(ActorRefKind.Plugin, Key("Fallout4.esm", 0xABCD), 0, null, 0),
        ActorStateFlags.Enabled | ActorStateFlags.Dead, Key("Fallout4.esm", 0x12345),
        (1.5f, -2.25f, 3.0f), (0f, 90f, 0f), 1.25f,
        new[] { new ActorInventoryEntry(Key("Fallout4.esm", 0x0F), 3), new ActorInventoryEntry(Key("DLC01.esm", 0x10), -1) },
        new[] { new ActorValueModifierEntry("Health", 25f), new ActorValueModifierEntry("Armor", -4.5f) },
        new[] { new ActorFactionEntry(Key("Fallout4.esm", 0x1C1F1), 2) },
        Key("Fallout4.esm", 0x2B1E1), null,
        new ActorReference(ActorRefKind.Created, null, 77, Key("Fallout4.esm", 0xBEEF), 0x1122334455667788ul),
        500, 42, tail ?? Array.Empty<byte>());

    private static ActorStateRecord Empty() => new(
        new ActorReference(ActorRefKind.Plugin, null, 0, null, 0), ActorStateFlags.None, null,
        (0f, 0f, 0f), (0f, 0f, 0f), 0f, Array.Empty<ActorInventoryEntry>(), Array.Empty<ActorValueModifierEntry>(),
        Array.Empty<ActorFactionEntry>(), null, null, null, 0, 0, Array.Empty<byte>());

    private static void AssertSame(ActorStateRecord expected, ActorStateRecord actual)
    {
        Assert.Equal(expected.Ref, actual.Ref);
        Assert.Equal(expected.Flags, actual.Flags);
        Assert.Equal(expected.Cell, actual.Cell);
        Assert.Equal(expected.Position, actual.Position);
        Assert.Equal(expected.Rotation, actual.Rotation);
        Assert.Equal(expected.Scale, actual.Scale);
        Assert.Equal(expected.Inventory, actual.Inventory);
        Assert.Equal(expected.ActorValues, actual.ActorValues);
        Assert.Equal(expected.Factions, actual.Factions);
        Assert.Equal(expected.ForcedPackage, actual.ForcedPackage);
        Assert.Equal(expected.CurrentPackage, actual.CurrentPackage);
        Assert.Equal(expected.CombatTarget, actual.CombatTarget);
        Assert.Equal(expected.Bounty, actual.Bounty);
        Assert.Equal(expected.SpawnLevel, actual.SpawnLevel);
        Assert.Equal(expected.UnknownTail, actual.UnknownTail);
    }

    private static Status StatusOf(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Fact]
    public void PopulatedStateSurvivesEncodeDecodeAndReencodeByteForByte()
    {
        var bytes = ActorStateCodec.Encode(Populated());
        Assert.Equal("RASV", System.Text.Encoding.ASCII.GetString(bytes, 0, 4));
        var decoded = ActorStateCodec.Decode(bytes);
        AssertSame(Populated(), decoded);
        Assert.Equal(bytes, ActorStateCodec.Encode(decoded));
    }

    [Fact]
    public void EmptyStateRoundTripsWithEmptyListsAndNoneKeys()
    {
        var bytes = ActorStateCodec.Encode(Empty());
        var decoded = ActorStateCodec.Decode(bytes);
        AssertSame(Empty(), decoded);
        Assert.Null(decoded.Ref.Form);
        Assert.Null(decoded.CombatTarget);
        Assert.Equal(bytes, ActorStateCodec.Encode(decoded));
    }

    [Fact]
    public void UnknownTrailingBytesAndUnnamedFlagBitsSurvive()
    {
        var tail = new byte[] { 0xDE, 0xAD, 0xBE };
        var bytes = ActorStateCodec.Encode(Populated()).Concat(tail).ToArray();
        BitConverter.GetBytes((uint)(bytes.Length - 12)).CopyTo(bytes, 8);
        var decoded = ActorStateCodec.Decode(bytes);
        Assert.Equal(tail, decoded.UnknownTail);
        Assert.Equal(bytes, ActorStateCodec.Encode(decoded));
        Assert.Equal(bytes, ActorStateCodec.Encode(Populated(tail)));

        var flags = (ActorStateFlags)0x80000005u;
        Assert.Equal(flags, ActorStateCodec.Decode(ActorStateCodec.Encode(Populated() with { Flags = flags })).Flags);
    }

    [Fact]
    public void TextCarriesItsByteLengthSoNonAsciiAndEmbeddedNulSurvive()
    {
        var cell = Key("Plügin\0B.esp", 9);
        var decoded = ActorStateCodec.Decode(ActorStateCodec.Encode(Populated() with
        {
            Cell = cell,
            ActorValues = new[] { new ActorValueModifierEntry("Ägility", 1f) },
        }));
        Assert.Equal(cell, decoded.Cell);
        Assert.Equal("Ägility", decoded.ActorValues.Single().ActorValue);
    }

    [Fact]
    public void CreatedRefsOfOneBaseKeepDistinctIdentities()
    {
        var first = Empty() with { Ref = new ActorReference(ActorRefKind.Created, null, 1001, Key("Fallout4.esm", 0xBEEF), 7) };
        var second = first with { Ref = first.Ref with { CreatedId = 1002, SpawnSeed = 8 } };
        var a = ActorStateCodec.Decode(ActorStateCodec.Encode(first));
        var b = ActorStateCodec.Decode(ActorStateCodec.Encode(second));
        Assert.Equal(ActorRefKind.Created, a.Ref.Kind);
        Assert.Equal((1001u, 7ul), (a.Ref.CreatedId, a.Ref.SpawnSeed));
        Assert.Equal((1002u, 8ul), (b.Ref.CreatedId, b.Ref.SpawnSeed));
        Assert.Equal(a.Ref.Base, b.Ref.Base);
    }

    [Fact]
    public void EncodeRefusesBadInputWithInvalidArgument()
    {
        var longName = new string('p', ActorStateCodec.MaxStringBytes + 1);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => ActorStateCodec.Encode(Populated() with { Cell = Key(longName, 0) })));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => ActorStateCodec.Encode(Populated() with { CurrentPackage = Key("", 5) })));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => ActorStateCodec.Encode(Populated() with
        {
            Ref = new ActorReference((ActorRefKind)2, null, 0, null, 0),
        })));
        var factions = Enumerable.Repeat(new ActorFactionEntry(Key("Fallout4.esm", 1), 0), ActorStateCodec.MaxListEntries + 1).ToArray();
        Assert.Equal(Status.InvalidArgument, StatusOf(() => ActorStateCodec.Encode(Populated() with { Factions = factions })));
    }

    [Fact]
    public void DecodeRefusesBadBlobsWithParseError()
    {
        var good = ActorStateCodec.Encode(Populated());
        var badMagic = (byte[])good.Clone();
        badMagic[0] = (byte)'X';
        Assert.Equal(Status.ParseError, StatusOf(() => ActorStateCodec.Decode(badMagic)));
        var badVersion = (byte[])good.Clone();
        BitConverter.GetBytes(2u).CopyTo(badVersion, 4);
        Assert.Equal(Status.ParseError, StatusOf(() => ActorStateCodec.Decode(badVersion)));
        Assert.Equal(Status.ParseError, StatusOf(() => ActorStateCodec.Decode(good.AsSpan(0, good.Length - 1).ToArray())));
        Assert.Equal(Status.ParseError, StatusOf(() => ActorStateCodec.Decode(ReadOnlySpan<byte>.Empty)));
    }
}

public class BodyPartDataTests
{
    private const string PluginName = "Bptd.esp";

    private static byte[] BodyPartDataPlugin() => Build(0, Array.Empty<string>(),
        Top("BPTD",
            new Rec("BPTD", 0x800, new[]
            {
                ("EDID", Bytes.Z("BodyParts")),
                ("BPTN", Bytes.U32(0x00000001)),
                ("BPND", Bytes.F32(1.5f, 0.25f)),
            })));

    [Fact]
    public void BodyPartDataRoundTripsByteIdentically()
    {
        using var temp = new TempDirectory();
        var source = temp.Write(PluginName, BodyPartDataPlugin());

        using var plugin = PluginFile.Read(source);

        Assert.Equal(BodyPartDataPlugin(), plugin.ToBytes());
    }

    [Fact]
    public void BodyPartDataExposesTheSubrecordsItStores()
    {
        using var temp = new TempDirectory();
        var source = temp.Write(PluginName, BodyPartDataPlugin());

        using var environment = RadicleEnvironment.Load(new[] { source });
        var records = environment.PluginRecords(0).Where(r => environment.Info(r).Signature == "BPTD").ToList();
        var record = Assert.Single(records);

        var info = environment.Info(record);
        Assert.Equal("BPTD", info.Signature);
        Assert.False(info.Deleted);

        var payload = environment.ReadPayload(record);
        Assert.Equal(new[] { "EDID", "BPTN", "BPND" }, payload.Subrecords.Select(s => s.Signature));
        Assert.Equal(Bytes.Z("BodyParts"), payload.Subrecords[0].Bytes);
        Assert.Equal(Bytes.U32(0x00000001), payload.Subrecords[1].Bytes);
        Assert.Equal(Bytes.F32(1.5f, 0.25f), payload.Subrecords[2].Bytes);
    }
}

public class FactionReactionTests
{
    [Fact]
    public void EmptyFactionListsReportNoRelationWithoutDecider()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Build(0x1, Array.Empty<string>(),
            Top("FACT", new Rec("FACT", 0x830, new[] { ("EDID", Z("Owners")) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var outcome = env.FactionReaction(Array.Empty<FormKey>(), Array.Empty<FormKey>());
        Assert.Equal(CombatReaction.Neutral, outcome.Reaction);
        Assert.Equal(ReactionReason.NoRelation, outcome.Reason);
        Assert.Null(outcome.DeciderActorFaction);
        Assert.Null(outcome.DeciderTargetFaction);
    }

    [Fact]
    public void SingleRelationReportsEnemyWithDeciderKeys()
    {
        using var temp = new TempDirectory();
        using var env = GameplayFixture.Load(temp, GameplayFixture.RichNpc());
        var outcome = env.FactionReaction(new[] { GameplayFixture.Key(GameplayFixture.FactionA) },
            new[] { GameplayFixture.Key(GameplayFixture.FactionB) });
        Assert.Equal(CombatReaction.Enemy, outcome.Reaction);
        Assert.Equal(ReactionReason.Relation, outcome.Reason);
        Assert.Equal(GameplayFixture.Key(GameplayFixture.FactionA), outcome.DeciderActorFaction);
        Assert.Equal(GameplayFixture.Key(GameplayFixture.FactionB), outcome.DeciderTargetFaction);
    }

    [Fact]
    public void CrossPairsKeepTheMinimumModifierDecider()
    {
        using var temp = new TempDirectory();
        using var env = GameplayFixture.Load(temp, GameplayFixture.RichNpc());
        var outcome = env.FactionReaction(new[] { GameplayFixture.Key(GameplayFixture.FactionC) },
            new[] { GameplayFixture.Key(GameplayFixture.FactionD), GameplayFixture.Key(GameplayFixture.FactionE) });
        Assert.Equal(CombatReaction.Enemy, outcome.Reaction);
        Assert.Equal(ReactionReason.Relation, outcome.Reason);
        Assert.Equal(GameplayFixture.Key(GameplayFixture.FactionC), outcome.DeciderActorFaction);
        Assert.Equal(GameplayFixture.Key(GameplayFixture.FactionE), outcome.DeciderTargetFaction);
    }
}
