using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class AuthoringTests
{
    private static int IndexOf(byte[] bytes, string text) =>
        bytes.AsSpan().IndexOf(Encoding.ASCII.GetBytes(text));

    private static void AssertOrder(byte[] bytes, params string[] signatures)
    {
        var positions = signatures.Select(s => IndexOf(bytes, s)).ToArray();
        Assert.All(positions, p => Assert.True(p >= 0));
        Assert.Equal(positions.OrderBy(p => p), positions);
    }

    private static Rec Named(string signature, uint formId, string editorId, params (string, byte[])[] subrecords) =>
        new(signature, formId, new[] { ("EDID", Z(editorId)) }.Concat(subrecords).ToArray());

    [Fact]
    public void ListStructHedrOnamAndTextWrappersReachTheNativeLibrary()
    {
        using var dir = new TempDirectory();
        using var plugin = PluginFile.Read(dir.Write("Edit.esp", Build(0, Array.Empty<string>(),
            Top("MISC", Named("MISC", 0x801, "One"), Named("MISC", 0x802, "Two")),
            Top("FLST", Named("FLST", 0x800, "List", ("LNAM", U32(0x801)), ("LNAM", U32(0x802)))),
            Top("COBJ", Named("COBJ", 0x810, "Recipe", ("INTV", new byte[] { 5, 0 }))))));
        var list = new FormKey("Edit.esp", 0x800);
        var recipe = new FormKey("Edit.esp", 0x810);
        var missing = new FormKey("Edit.esp", 0x8FF);

        Assert.True(plugin.ListMove(list, "FLST\\Items", 0, 1));
        Assert.False(plugin.ListMove(list, "FLST\\Items", 0, 9));
        Assert.True(plugin.ResetStruct(recipe, "INTV"));
        Assert.False(plugin.ResetStruct(recipe, "INTV"));
        Assert.Null(plugin.ResetStruct(missing, "INTV"));
        Assert.True(plugin.RepairHedrCount());
        Assert.False(plugin.RepairHedrCount());
        Assert.Equal(OnamUpdate.NotAMaster, plugin.UpdateOnam());

        using var imported = PluginFile.ImportText(plugin.ExportText(Path.Combine(dir.Path, "out")));
        Assert.Equal(plugin.ToBytes(), imported.ToBytes());

        Assert.Equal(2, plugin.ListClear(list, "FLST\\Items"));
        Assert.Null(plugin.ListClear(missing, "FLST\\Items"));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.ListMove(list, "FLST\\Items", -1, 0));
    }

    [Fact]
    public void PatchingAndCheckWrappersReachTheNativeLibrary()
    {
        using var dir = new TempDirectory();
        var misc = Top("MISC", Named("MISC", 0x801, "One"), Named("MISC", 0x802, "Two"), Named("MISC", 0x803, "Three"));
        Grp Items(params uint[] ids) =>
            Top("FLST", Named("FLST", 0x800, "List", ids.Select(id => ("LNAM", U32(id))).ToArray()));
        var paths = new[]
        {
            dir.Write("A.esp", Build(0, Array.Empty<string>(), misc, Items(0x801), Top("QUST", Named("QUST", 0x820, "Quest")))),
            dir.Write("B.esp", Build(0, new[] { "A.esp" }, Items(0x801, 0x802))),
            dir.Write("C.esp", Build(0, new[] { "A.esp" }, Items(0x801, 0x803))),
        };
        using var env = RadicleEnvironment.Load(paths);

        Assert.Contains("\"findings\"", env.ValidatePlugin("A.esp"));
        var options = new PluginValidationOptions("{\"records\":[{\"editorId\":\"NotThere\",\"type\":\"MISC\"}]}",
            "error", new[] { dir.Path });
        Assert.DoesNotContain("\"errors\":0", env.ValidatePlugin("A.esp", options));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(
            () => env.ValidatePlugin("A.esp", new PluginValidationOptions(MinimumSeverity: "loud"))).Status);
        Assert.Contains("\"truncated\"", env.CheckQuest("A.esp", new FormKey("A.esp", 0x820)));
        Assert.Null(env.CheckQuest("A.esp", new FormKey("A.esp", 0x800)));
        Assert.Contains("\"records\"", env.FindUnreachable("A.esp"));
        Assert.Contains("\"cycles\"", env.FindLeveledListCycles());

        using var merged = PluginFile.Create("Patch.esp");
        Assert.Contains("\"applied\":true", env.MergedPatch(merged, apply: true));
        using var full = PluginFile.Create("Patch.esp");
        Assert.Contains("\"applied\":true", env.FullMergedPatch(full, new[] { "B.esp", "C.esp" }, apply: true));
        using var reverted = PluginFile.Create("Patch.esp");
        Assert.Contains("\"candidates\":[]", env.RevertOverrides("C.esp", signature: "MISC"));
        Assert.Contains("\"reverted\":1", env.RevertOverrides("C.esp", reverted, "FLST", apply: true));
        Assert.Contains("\"candidates\":[]",
            env.RevertOverrides("C.esp", component: new FormKey("A.esp", 0x801)));
        Assert.Throws<ArgumentNullException>(() => env.RevertOverrides("C.esp", apply: true));

        using var target = PluginFile.Create("Target.esp");
        Assert.Contains("\"applied\":true", target.MergePlugins(env, new[] { "B.esp" }, apply: true));
    }

    [Fact]
    public void CreateAddAndRemoveRoundTripThroughTheNativeLibrary()
    {
        using var plugin = PluginFile.Create("Authoring.esp");
        var armor = plugin.CreateRecord("ARMO", "NewArmor");
        Assert.Equal("Authoring.esp", armor.Plugin);

        Assert.True(plugin.AddSubrecord(armor, "MICO"));
        Assert.True(plugin.AddSubrecord(armor, "ICON"));
        Assert.True(plugin.AddSubrecord(armor, "ICON"));
        var bytes = plugin.ToBytes();
        AssertOrder(bytes, "EDID", "ICON", "MICO", "DATA");
        Assert.Equal(IndexOf(bytes, "ICON"), bytes.AsSpan().LastIndexOf(Encoding.ASCII.GetBytes("ICON")));

        Assert.True(plugin.RemoveSubrecord(armor, "MICO"));
        Assert.False(plugin.RemoveSubrecord(armor, "MICO"));
        Assert.False(plugin.RemoveSubrecord(armor, "ICON", 1));
        Assert.True(IndexOf(plugin.ToBytes(), "MICO") < 0);
    }

    [Fact]
    public void RawRecordAndSubrecordBytesRoundTripThroughTheNativeLibrary()
    {
        using var plugin = PluginFile.Create("Authoring.esp");
        var record = plugin.CreateRawRecord("GLOB");
        Assert.Equal(0x800u, record.LocalId);
        var malformed = new byte[] { 0xA1, 0xB2, 0xC3 };

        Assert.True(plugin.SetSubrecordBytes(record, "FLTV", malformed));
        Assert.True(plugin.SetSubrecordBytes(record, "EDID", Encoding.ASCII.GetBytes("Raw\0")));
        Assert.True(plugin.SetSubrecordBytes(record, "ZERO", ReadOnlySpan<byte>.Empty));
        var bytes = plugin.ToBytes();
        AssertOrder(bytes, "FLTV", "EDID", "ZERO");
        Assert.True(bytes.AsSpan().IndexOf(malformed) >= 0);

        Assert.True(plugin.SetSubrecordBytes(record, "FLTV", new byte[] { 0xD4 }));
        var replaced = plugin.ToBytes();
        Assert.True(replaced.AsSpan().IndexOf(malformed) < 0);
        Assert.Equal(IndexOf(replaced, "FLTV"), replaced.AsSpan().LastIndexOf(Encoding.ASCII.GetBytes("FLTV")));

        Assert.False(plugin.SetSubrecordBytes(new Radicle.Interop.FormKey("Authoring.esp", 0x8FF), "FLTV", malformed));
        Assert.False(plugin.SetSubrecordBytes(record, "FLTV", malformed, 5));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetSubrecordBytes(record, "FLT", malformed)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRawRecord("CELL")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRawRecord("LAND")).Status);
        Assert.Throws<ArgumentNullException>(() => plugin.CreateRawRecord(null!));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.SetSubrecordBytes(record, "FLTV", malformed, -1));
        Assert.Equal(0x801u, plugin.CreateRawRecord("GLOB", 131).LocalId);
    }

    [Fact]
    public void CellChildrenAndRawCompressedPayloadRoundTripThroughTheNativeLibrary()
    {
        using var plugin = PluginFile.Create("Authoring.esp");
        var world = plugin.CreateRawRecord("WRLD");
        var top = plugin.CreateWorldspacePersistentCell(world);
        var grid = plugin.CreateExteriorCell(world, 3, -2, "Grid");
        var persistent = plugin.CreateRawCellChild(top, "REFR", persistent: true, localId: 0xA00);
        var land = plugin.CreateRawCellChild(grid, "LAND", localId: 0xA01, formVersion: 131);
        var next = plugin.CreateRawCellChild(grid, "ACHR");
        Assert.Equal(0xA00u, persistent.LocalId);
        Assert.Equal(0xA01u, land.LocalId);
        Assert.Equal(0xA02u, next.LocalId);

        var broken = new byte[] { 0x4E, 0x4F, 0x54, 0x5A, 0x4C, 0x49, 0x42, 0xFF, 0xEE };
        Assert.True(plugin.SetSubrecordBytes(persistent, "NAME", new byte[] { 1, 2, 3, 4 }));
        Assert.True(plugin.SetRecordRawCompressedPayload(persistent, 77, broken));
        Assert.True(plugin.ToBytes().AsSpan().IndexOf(broken) >= 0);
        Assert.False(plugin.SetRecordRawCompressedPayload(new Radicle.Interop.FormKey("Authoring.esp", 0x8FF), 1, broken));

        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRawCellChild(grid, "LAND", persistent: true)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRawCellChild(grid, "REFR", localId: 0xA00)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateWorldspacePersistentCell(world)).Status);
        Assert.Throws<ArgumentNullException>(() => plugin.CreateRawCellChild(grid, null!));
    }

    [Fact]
    public void RefusalsMapToExceptionsOrFalse()
    {
        using var plugin = PluginFile.Create("Authoring.esp");
        var armor = plugin.CreateRecord("ARMO", "NewArmor");
        var missing = new Radicle.Interop.FormKey("Authoring.esp", 0x8FF);

        Assert.False(plugin.AddSubrecord(missing, "ICON"));
        Assert.False(plugin.RemoveSubrecord(missing, "ICON"));
        foreach (var signature in new[] { "DESC", "KWDA", "ICO" })
        {
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.AddSubrecord(armor, signature)).Status);
        }
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.RemoveSubrecord(armor, "DATA")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRecord("BPTD", "X")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRecord("CLAS", "X")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.CreateRecord("ARMO", "\u4e2d")).Status);
        Assert.Throws<ArgumentException>(() => plugin.CreateRecord("ARMO", "A\0B"));
        Assert.Throws<ArgumentNullException>(() => plugin.AddSubrecord(armor, null!));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.RemoveSubrecord(armor, "ICON", -1));
        Assert.Equal(0x801u, plugin.CreateRecord("LVSP", "List").LocalId);
    }

    [Fact]
    public void CoupledSubrecordsAreRefusedWithoutChangingBytes()
    {
        using var temp = new TempDirectory();
        var fixture = Build(0, Array.Empty<string>(),
            Top("ARMO", new Rec("ARMO", 0x800, new[] { ("EDID", Z("Armor")), ("MOD2", Z("a.nif")), ("DESC", Z("Desc")), ("DATA", new byte[12]) })),
            Top("PROJ", new Rec("PROJ", 0x801, new[] { ("EDID", Z("Shot")), ("OBND", new byte[12]), ("DEST", new byte[8]), ("DSTD", new byte[20]), ("DSTF", Array.Empty<byte>()), ("DATA", new byte[92]), ("DNAM", new byte[4]), ("NAM1", Z("m.nif")), ("VNAM", new byte[4]) })));
        using var plugin = PluginFile.Read(temp.Write("Authoring.esp", fixture));
        var armor = new Radicle.Interop.FormKey("Authoring.esp", 0x800);
        var projectile = new Radicle.Interop.FormKey("Authoring.esp", 0x801);
        var before = plugin.ToBytes();

        foreach (var (key, signature) in new[] { (projectile, "MODL"), (projectile, "DEST"), (projectile, "DSTD") })
        {
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.AddSubrecord(key, signature)).Status);
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.RemoveSubrecord(key, signature)).Status);
        }
        foreach (var signature in new[] { "MOD2", "MOD4" })
        {
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.RemoveSubrecord(armor, signature)).Status);
        }
        Assert.Equal(before, plugin.ToBytes());
        Assert.True(plugin.RemoveSubrecord(armor, "DESC"));
        Assert.True(IndexOf(plugin.ToBytes(), "MOD2") >= 0);
    }
}

public class WritebackTests : IClassFixture<WorldFixture>
{
    private readonly WorldFixture _world;

    public WritebackTests(WorldFixture world) => _world = world;

    private static FormKey M(uint id) => new("Master.esm", id);

    [Fact]
    public void OverridesEditsSavesAndReloads()
    {
        using var temp = new TempDirectory();
        var output = Path.Combine(temp.Path, "Edits.esp");
        using (var env = RadicleEnvironment.Load(new[] { _world.Master }))
        using (var plugin = PluginFile.Create("Edits.esp"))
        {
            var refr = env.Winner(M(0x803))!.Value;
            Assert.Equal(PlacedCopyStatus.Inserted, plugin.CopyPlacedOverride(env, refr));
            Assert.Equal(PlacedCopyStatus.AlreadyExists, plugin.CopyPlacedOverride(env, refr));
            Assert.Equal(PlacedCopyStatus.Replaced, plugin.CopyPlacedOverride(env, refr, overwrite: true));
            var created = plugin.CopyPlacedNew(env, refr);
            Assert.Equal(new FormKey("Edits.esp", 0x800), created);

            Assert.True(plugin.SetTransform(M(0x803), new Vector3(1, 2, 3), new Vector3(0, 0, 0.25f)));
            Assert.True(plugin.SetScale(M(0x803), null));
            Assert.True(plugin.SetEditorId(M(0x803), "Moved"));
            Assert.True(plugin.SetRecordFlags(M(0x803), 0x800));
            Assert.True(plugin.SetComments(M(0x803), null));
            Assert.True(plugin.SetLocationReference(env, M(0x803), M(0x831)));
            Assert.True(plugin.SetOwnership(env, M(0x803), M(0x830), noCrime: true, factionRank: 2));
            Assert.True(plugin.SetEnableParent(env, M(0x803), null, 0));
            Assert.True(plugin.SetLinkedReferences(env, M(0x803), new[] { new LinkedReference(null, M(0x804)), new LinkedReference(M(0x830), M(0x821)) }));
            Assert.True(plugin.SetActivateParentDelay(M(0x803), 0, 4.0f));
            Assert.False(plugin.SetActivateParentDelay(M(0x803), 3, 4.0f));
            Assert.False(plugin.SetTeleport(env, M(0x803), M(0x804), new Vector3(0, 0, 0), new Vector3(0, 0, 0)));
            Assert.False(plugin.SetPrimitive(M(0x803), new Vector3(1, 1, 1), 1));
            Assert.False(plugin.SetComments(M(0x999), "x"));
            var error = Assert.Throws<RadicleException>(() => plugin.SetOwnership(env, M(0x803), new FormKey("Nope.esm", 1), false, null));
            Assert.Equal(Status.InvalidArgument, error.Status);
            plugin.SortMasters(env);
            plugin.Write(output);
            Assert.Equal(File.ReadAllBytes(output), plugin.ToBytes());
        }

        using var reloaded = RadicleEnvironment.Load(new[] { _world.Master, output });
        var winner = reloaded.Winner(M(0x803))!.Value;
        var info = reloaded.Info(winner);
        Assert.Equal(1, info.PluginIndex);
        Assert.Equal("Moved", info.EditorId);
        Assert.Equal(0x800u, info.RecordFlags);
        var placed = reloaded.PlacedReference(winner);
        Assert.Equal(new Vector3(1, 2, 3), placed.Position);
        Assert.Null(placed.Scale);
        Assert.Null(placed.Comments);
        Assert.Equal(M(0x831), placed.LocationReference);
        Assert.Equal(M(0x830), placed.Owner);
        Assert.True(placed.NoCrime);
        Assert.Equal(2, placed.FactionRank);
        Assert.Null(placed.EnableParent);
        Assert.Equal(new[] { M(0x804), M(0x821) }, placed.LinkedReferences.Select(l => l.Reference!.Value));
        Assert.Equal(4.0f, placed.ActivateParents.Single().Delay);
        Assert.Contains(reloaded.CellChildren(M(0x802)), c => reloaded.Info(c.Record).FormKey == new FormKey("Edits.esp", 0x800));

        using var reread = PluginFile.Read(output);
        Assert.Equal(File.ReadAllBytes(output), reread.ToBytes());
    }

    [Fact]
    public void MovesAPlacedReferenceWithinItsCellAndRefusesAMissingTargetCell()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });
        using var plugin = PluginFile.Create("Moves.esp");
        Assert.Equal(PlacedCopyStatus.Inserted, plugin.CopyPlacedOverride(env, env.Winner(M(0x803))!.Value));

        Assert.Equal(PlacedMoveStatus.Moved, plugin.MoveTransform(M(0x803), new Vector3(5000, 9000, 30), new Vector3(0, 0, 0)));
        var error = Assert.Throws<RadicleException>(() => plugin.MoveTransform(M(0x803), new Vector3(0, 0, 0), new Vector3(0, 0, 0)));
        Assert.Equal(Status.NotFound, error.Status);
    }

    private static byte[] Ctda(RadicleCondition c) =>
        new[] { c.FlagsByte, (byte)0, (byte)0, (byte)0 }.Concat(U32(c.ComparisonRaw)).Concat(BitConverter.GetBytes(c.Function))
            .Concat(BitConverter.GetBytes(c.Unknown2)).Concat(BitConverter.GetBytes(c.Param1)).Concat(BitConverter.GetBytes(c.Param2))
            .Concat(U32(c.RunOn, c.Reference)).Concat(BitConverter.GetBytes(c.Unknown3)).ToArray();

    [Fact]
    public void ReadsAndReplacesARecordConditionList()
    {
        using var temp = new TempDirectory();
        var first = new RadicleCondition(0x20, 0x3F800000u, 1, 0, 0x800, 0, 0, 0, -1, "Hello", null);
        var second = new RadicleCondition(0x01, 0u, 0x10, 0, -1, 3, 0, 0x800, -1, null, null);
        var source = temp.Write("Conditions.esp", Build(0, Array.Empty<string>(),
            Top("PERK", new Rec("PERK", 0x800, new[] { ("EDID", Z("Perk")), ("CTDA", Ctda(first)), ("CIS1", Z("Hello")), ("CTDA", Ctda(second)) }))));
        var key = new FormKey("Conditions.esp", 0x800);
        using (var env = RadicleEnvironment.Load(new[] { source }))
        {
            Assert.Equal<RadicleCondition>(new[] { first, second }, env.Conditions(env.Winner(key)!.Value));
        }

        using (var plugin = PluginFile.Read(source))
        {
            Assert.Equal(ConditionWriteStatus.Unchanged, plugin.SetConditions(key, null, new[] { first, second }));
            Assert.Equal(ConditionWriteStatus.Updated, plugin.SetConditions(key, null, new[] { second, first }));
            Assert.Equal(ConditionWriteStatus.Unchanged, plugin.SetConditions(key, null, new[] { second, first }));
            Directory.CreateDirectory(Path.Combine(temp.Path, "out"));
            var output = Path.Combine(temp.Path, "out", "Conditions.esp");
            plugin.Write(output);
            using var reloaded = RadicleEnvironment.Load(new[] { output });
            Assert.Equal<RadicleCondition>(new[] { second, first }, reloaded.Conditions(reloaded.Winner(key)!.Value));
        }
    }

    // Constraint: Regression: the engine typed condition parameters itself, so a float parameter was read as an int, an alias-switched slot as a FormID, a master-indexed id against the wrong plugin, and one bad FormID failed the whole list.
    [Fact]
    public void ReadsTypedConditionParameters()
    {
        using var temp = new TempDirectory();
        var stageDone = new RadicleCondition(0x04, 0x801u, 59, 0, 0x801, 10, 2, 0x01000802u, -1, null, null);
        var withinDistance = new RadicleCondition(0x00, 0u, 639, 0, 0x01000802, BitConverter.SingleToInt32Bits(5.5f), 0, 0, -1, null, null);
        var aliasSwitched = new RadicleCondition(0x02, 0u, 639, 0, 3, 0, 0, 0, -1, null, null);
        var badRace = new RadicleCondition(0x00, 0u, 69, 0, 0x07000800, 0, 0, 0, -1, null, null);
        var unknown = new RadicleCondition(0x00, 0u, 3, 0, 7, 9, 0, 0, -1, null, null);
        var variable = new RadicleCondition(0x00, 0u, 629, 0, 0x801, 0, 0, 0, -1, null, "MyVar");
        var source = temp.Write("Typed.esp", Build(0, new[] { "Master.esm" },
            Top("PERK", new Rec("PERK", 0x01000800, new[]
            {
                ("EDID", Z("Typed")), ("CTDA", Ctda(stageDone)), ("CTDA", Ctda(withinDistance)), ("CTDA", Ctda(aliasSwitched)),
                ("CTDA", Ctda(badRace)), ("CTDA", Ctda(unknown)), ("CTDA", Ctda(variable)), ("CIS2", Z("MyVar")),
            }))));
        using var env = RadicleEnvironment.Load(new[] { _world.Master, source });
        var record = env.Winner(new FormKey("Typed.esp", 0x800))!.Value;
        var typed = env.ConditionParameters(record, env.Conditions(record));

        Assert.Equal(6, typed.Count);
        Assert.Equal("GetStageDone", typed[0].FunctionName);
        Assert.Equal(new RadicleConditionParam(ConditionParamKind.Form, "quest", 0x801, 0, null, M(0x801), false), typed[0].Param1);
        Assert.Equal(new RadicleConditionParam(ConditionParamKind.Other, "quest_stage", 10, 10, null, null, false), typed[0].Param2);
        Assert.Equal(new RadicleConditionParam(ConditionParamKind.Form, "global", 0x801, 0, null, M(0x801), false), typed[0].Comparison);
        Assert.Equal(new RadicleConditionParam(ConditionParamKind.Form, "reference", 0x01000802, 0, null, new FormKey("Typed.esp", 0x802), false), typed[0].Reference);

        Assert.Equal(new FormKey("Typed.esp", 0x802), typed[1].Param1.Form);
        Assert.Equal(ConditionParamKind.Float, typed[1].Param2.Kind);
        Assert.Equal(5.5, typed[1].Param2.Number);
        Assert.Equal(ConditionParamKind.Float, typed[1].Comparison.Kind);

        Assert.Equal(new RadicleConditionParam(ConditionParamKind.Index, "reference", 3, 3, null, null, false), typed[2].Param1);

        Assert.Equal(ConditionParamKind.Form, typed[3].Param1.Kind);
        Assert.Null(typed[3].Param1.Form);
        Assert.True(typed[3].Param1.FormUnresolved);

        Assert.Null(typed[4].FunctionName);
        Assert.Equal(ConditionParamKind.None, typed[4].Param1.Kind);
        Assert.Equal(7, typed[4].Param1.Raw);

        Assert.Equal(M(0x801), typed[5].Param1.Form);
        Assert.Equal(new RadicleConditionParam(ConditionParamKind.String, "string", 0, 0, "MyVar", null, false), typed[5].Param2);
    }

    private static bool Has(byte[] bytes, string text) => bytes.AsSpan().IndexOf(System.Text.Encoding.ASCII.GetBytes(text)) >= 0;

    [Fact]
    public void HeaderSettersSurviveWriteAndReload()
    {
        using var temp = new TempDirectory();
        var output = Path.Combine(temp.Path, "Header.esp");
        using (var plugin = PluginFile.Create("Header.esp"))
        {
            plugin.SetAuthor("Nomad");
            plugin.SetDescription("Header description");
            plugin.SetMasterFlag(true);
            plugin.SetLocalizedFlag(true);
            Assert.True(Has(plugin.ToBytes(), "Nomad"));
            Assert.True(Has(plugin.ToBytes(), "Header description"));
            plugin.Write(output);
        }

        using var env = RadicleEnvironment.Load(new[] { output });
        var info = Assert.Single(env.Plugins);
        Assert.True(info.MasterFlag);
        Assert.True(info.Localized);
    }

    private static byte[] RemapSource() => Build(0, new[] { "Fallout4.esm", "Drop.esm", "Keep.esp" },
        Top("KYWD", new Rec("KYWD", 0x03000800, new[] { ("EDID", Z("Local")) }),
            new Rec("KYWD", 0x0200009A, new[] { ("EDID", Z("KeepRecord")) })));

    [Fact]
    public void RemapMastersDropsAnUnusedMasterAndRefusesAUsedOneWithoutChange()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Patch.esp", RemapSource());
        using var plugin = PluginFile.Read(path);
        var before = plugin.CollectFormKeys().OrderBy(k => k, StringComparer.Ordinal).ToArray();
        Assert.Contains("000800:Patch.esp", before);
        Assert.Contains("00009A:Keep.esp", before);

        var refused = Assert.Throws<RadicleException>(() =>
            plugin.RemapMasters(new[] { new PluginMaster("Fallout4.esm") }));
        Assert.Contains("destination master table", refused.Message);
        Assert.Equal(before, plugin.CollectFormKeys().OrderBy(k => k, StringComparer.Ordinal).ToArray());

        plugin.RemapMasters(new[] { new PluginMaster("Fallout4.esm"), new PluginMaster("Keep.esp") });
        var output = Path.Combine(temp.Path, "out", "Patch.esp");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        plugin.Write(output);
        using var reloaded = PluginFile.Read(output);
        var after = reloaded.CollectFormKeys();
        Assert.Contains("000800:Patch.esp", after);
        Assert.Contains("00009A:Keep.esp", after);
        Assert.False(Has(reloaded.ToBytes(), "Drop.esm"));
    }

    [Fact]
    public void CopiesARecordAsAnOverrideAndAsANewRecord()
    {
        using var source = PluginFile.Create("Source.esp");
        using var target = PluginFile.Create("Target.esp");
        var key = source.CreateRecord("ARMO", "NewArmor");

        Assert.Equal(RecordCopyStatus.Inserted, target.CopyRecordOverride(source, key));
        Assert.Equal(RecordCopyStatus.AlreadyExists, target.CopyRecordOverride(source, key));
        Assert.Equal(RecordCopyStatus.Replaced, target.CopyRecordOverride(source, key, overwrite: true));
        var missing = Assert.Throws<RadicleException>(() => target.CopyRecordOverride(source, new FormKey(key.Plugin, 0x8FF)));
        Assert.Equal(Status.NotFound, missing.Status);

        var created = target.CopyRecordAsNew(source, key, editorId: "ArmorCopy");
        Assert.Equal("Target.esp", created.Plugin);
        Assert.True(Has(target.ToBytes(), "ArmorCopy"));
    }

    [Fact]
    public void FactionEyesAndComponentWritersEditTheRecords()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Authoring.esp", Build(0, Array.Empty<string>(),
            Top("MISC", new Rec("MISC", 0x800, new[] { ("EDID", Z("Item")), ("CVPA", U32(0x804, 1)) })),
            Top("ARMO", new Rec("ARMO", 0x804, new[] { ("EDID", Z("Plain")) })))));
        var faction = plugin.CreateFaction("TestFaction", "Test Faction");
        Assert.True(plugin.AddFactionRelation(faction, faction, 5, 1));
        Assert.True(plugin.SetFactionRelation(faction, 0, faction, 7, 2));
        Assert.True(plugin.AddFactionRank(faction, 0, new FactionRankDraft(new DialogueText(NameKind.Inline, "Recruit", 0), null)));
        Assert.True(plugin.SetFactionRank(faction, 0, 1, new FactionRankDraft(new DialogueText(NameKind.Inline, "Captain", 0), null)));
        Assert.True(Has(plugin.ToBytes(), "Captain"));
        Assert.False(Has(plugin.ToBytes(), "Recruit"));
        Assert.True(plugin.RemoveFactionRank(faction, 0));
        Assert.False(Has(plugin.ToBytes(), "Captain"));
        Assert.True(plugin.RemoveFactionRelation(faction, 0));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.RemoveFactionRelation(faction, 5)).Status);
        Assert.False(plugin.RemoveFactionRelation(new FormKey("Authoring.esp", 0x8FF), 0));

        var item = new FormKey("Authoring.esp", 0x800);
        var plain = new FormKey("Authoring.esp", 0x804);
        Assert.True(plugin.SetComponents(item, new[] { new RecordComponent(plain, 7) }));
        Assert.True(plugin.ToBytes().AsSpan().IndexOf(U32(0x804, 7)) >= 0);
        Assert.False(plugin.SetComponents(new FormKey("Authoring.esp", 0x999), new[] { new RecordComponent(plain, 7) }));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.SetComponents(plain, new[] { new RecordComponent(plain, 7) })).Status);
    }
}

public class PetWriteTests : IClassFixture<WorldFixture>
{
    private const string Velocities = "REFR\\WaterCurrentVelocities";
    private readonly WorldFixture _world;

    public PetWriteTests(WorldFixture world) => _world = world;

    private static FormKey M(uint id) => new("Master.esm", id);

    private static FormKey P(uint id) => new("Pet.esp", id);

    private static byte[] FlatPlugin() => Build(0, System.Array.Empty<string>(),
        Top("FLST",
            new Rec("FLST", 0x800, System.Array.Empty<(string, byte[])>(), 0x20),
            new Rec("FLST", 0x801, System.Array.Empty<(string, byte[])>()),
            new Rec("FLST", 0x802, new[] { ("LNAM", U32(0x801)) }),
            new Rec("FLST", 0x803, new[] { ("LNAM", U32(0x800)), ("LNAM", U32(0x801)) })),
        Top("REFR", new Rec("REFR", 0x804, new[] { ("XHLT", U32(50)), ("XWCN", U32(3)), ("XWCU", F32(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12)) })));

    private static byte[] NestedPlugin() => Build(0, System.Array.Empty<string>(),
        Top("CELL", new Grp(0, 2, new Node[] { new Grp(0, 3, new Node[]
        {
            new Rec("CELL", 0x800, new[] { ("DATA", new byte[] { 1 }) }),
            new Grp(0x800, 6, new Node[] { new Grp(0x800, 8, new Node[] { new Rec("REFR", 0x801, System.Array.Empty<(string, byte[])>()) }) }),
        }) })));

    [Fact]
    public void SchemaIsDerivedFromTheTables()
    {
        var rows = RecordFieldSchema.For("REFR");
        Assert.Equal(FieldKind.Scalar, rows.Single(r => r.Path == "REFR\\HealthPercent").Kind);
        Assert.Equal(FieldKind.CountedArray, rows.Single(r => r.Path == "REFR\\WaterCurrentVelocities").Kind);
        Assert.Throws<ArgumentNullException>(() => RecordFieldSchema.For(null!));
    }

    [Fact]
    public void FieldAndListEditsRoundTripAndKeepTheCounter()
    {
        using var temp = new TempDirectory();
        var source = temp.Write("src/Pet.esp", FlatPlugin());
        var output = Path.Combine(temp.Path, "out", "Pet.esp");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        using (var plugin = PluginFile.Read(source))
        {
            Assert.True(plugin.SetField(P(0x804), "REFR\\HealthPercent", "75"));
            Assert.False(plugin.SetField(P(0x999), "REFR\\HealthPercent", "75"));
            Assert.Throws<RadicleException>(() => plugin.SetField(P(0x800), "REFR\\HealthPercent", "75"));

            Assert.Equal(2, plugin.ListSize(P(0x803), "FLST\\Items"));
            Assert.Throws<RadicleException>(() => plugin.ListInsert(P(0x803), "FLST\\Items", 1, P(0x850)));
            Assert.True(plugin.ListInsert(P(0x803), "FLST\\Items", 1, P(0x802)));
            Assert.True(plugin.ListRemove(P(0x803), "FLST\\Items", 0));
            Assert.False(plugin.ListInsert(P(0x803), "FLST\\Items", 9, P(0x802)));
            Assert.Equal(2, plugin.ListSize(P(0x803), "FLST\\Items"));
            Assert.False(plugin.TryListSize(P(0x999), "FLST\\Items", out _));

            Assert.Equal(3, plugin.ListSize(P(0x804), Velocities));
            Assert.True(plugin.ListInsert(P(0x804), Velocities, 1));
            Assert.Equal(4, plugin.ListSize(P(0x804), Velocities));
            Assert.True(plugin.ListRemove(P(0x804), Velocities, 0));
            Assert.Equal(3, plugin.ListSize(P(0x804), Velocities));
            plugin.Write(output);
        }

        using var env = RadicleEnvironment.Load(new[] { output });
        var refr = env.Winner(P(0x804))!.Value;
        var list = env.Winner(P(0x803))!.Value;
        Assert.Equal("75", env.GetField(refr, "REFR\\HealthPercent"));
        Assert.True(env.TryListSize(list, "FLST\\Items", out var itemCount));
        Assert.Equal(2, itemCount);
        Assert.Contains("000802", env.GetField(list, "FLST\\Items", 0));
        Assert.Null(env.GetField(list, "FLST\\Items", 5));
        var velocities = env.GetField(refr, Velocities);
        Assert.NotNull(velocities);
        Assert.Equal(32, velocities.Length);
        Assert.True(env.TryListSize(refr, Velocities, out var velocityCount));
        Assert.Equal(3, velocityCount);
        var winners = RecordFieldWinners.Read(env, "REFR\\HealthPercent");
        var winner = Assert.Single(winners);
        Assert.Equal("75", winner.Text);
        Assert.Equal(P(0x804), winner.Key);
        var schema = RecordFieldSchemaEx.For("REFR");
        Assert.Contains(schema, row => row.Path == "REFR\\HealthPercent" && row.Kind == FieldKind.Scalar);
    }

    // Regression: the fifth EXPL DATA link is the Placed Object; a schema row that moves or drops it would hand HazardHost the Impact Data Set or Spawn Projectile link, and a null link or a DATA-less EXPL must read as no object rather than a key or an error.
    [Fact]
    public void ExplosionPlacedObjectReadsTheFifthDataLink()
    {
        using var temp = new TempDirectory();
        var data = new byte[84];
        BitConverter.GetBytes(0x801u).CopyTo(data, 12);
        BitConverter.GetBytes(0x802u).CopyTo(data, 16);
        BitConverter.GetBytes(0x803u).CopyTo(data, 20);
        var path = temp.Write("src/Pet.esp", Build(0, System.Array.Empty<string>(),
            Top("EXPL",
                new Rec("EXPL", 0x800, new[] { ("DATA", data) }),
                new Rec("EXPL", 0x801, new[] { ("DATA", new byte[84]) }),
                new Rec("EXPL", 0x804, System.Array.Empty<(string, byte[])>())),
            Top("FLST", new Rec("FLST", 0x805, System.Array.Empty<(string, byte[])>()))));

        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal(P(0x802), env.ExplosionPlacedObject(env.Winner(P(0x800))!.Value));
        Assert.Null(env.ExplosionPlacedObject(env.Winner(P(0x801))!.Value));
        Assert.Null(env.ExplosionPlacedObject(env.Winner(P(0x804))!.Value));
        Assert.Throws<RadicleException>(() => env.ExplosionPlacedObject(env.Winner(P(0x805))!.Value));
    }

    [Fact]
    public void MaintenanceCallsMapMissingRecordsAndCounts()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("src/Pet.esp", FlatPlugin()));

        Assert.Equal(new DeletedCleanup(0, 1), plugin.CleanDeleted());
        Assert.Equal(new DeletedCleanup(0, 1), plugin.CleanDeleted());
        Assert.Equal(0, plugin.RenumberAll(0x800));
        Assert.Equal(5, plugin.RenumberAll(0x900));
        Assert.Equal(P(0x910), plugin.RenumberFormId(P(0x900), 0x910));
        Assert.Null(plugin.RenumberFormId(P(0x999), 0x911));
        Assert.Throws<RadicleException>(() => plugin.RenumberFormId(P(0x901), 0x910));
        Assert.Equal(1, plugin.RetargetLinks(P(0x902), P(0x901), P(0x910)));
        Assert.Equal(0, plugin.RetargetLinks(P(0x902), P(0x901), P(0x910)));
        Assert.Null(plugin.RetargetLinks(P(0x999), P(0x901), P(0x910)));
        Assert.True(plugin.RemoveRecord(P(0x910)));
        Assert.False(plugin.RemoveRecord(P(0x910)));
    }

    [Fact]
    public void NestedRecordsRenumberThroughChildGroups()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("src/Pet.esp", NestedPlugin());
        using var plugin = PluginFile.Read(path);
        var before = plugin.ToBytes();
        Assert.Equal(2, plugin.RenumberAll(0x900));
        Assert.Equal(P(0x910), plugin.RenumberFormId(P(0x901), 0x910));
        var after = plugin.ToBytes();
        Assert.NotEqual(before, after);

        var output = temp.Write("out/Pet.esp", after);
        using var env = RadicleEnvironment.Load(new[] { output });
        Assert.NotNull(env.Winner(P(0x900)));
        Assert.NotNull(env.Winner(P(0x910)));
        Assert.Null(env.Winner(P(0x800)));
        Assert.Null(env.Winner(P(0x801)));
    }

    [Fact]
    public void LocalizedFieldWriteRoundTripsThroughTheSavedStringTables()
    {
        using var temp = new TempDirectory();
        var bytes = Build(0x80, System.Array.Empty<string>(),
            Top("GMST", new Rec("GMST", 0x800, new[] { ("EDID", Z("sLabel")), ("DATA", U32(0x1234)) })));
        var source = temp.Write("src/Pet.esp", bytes);
        temp.Write("src/Strings/Pet_en.STRINGS", StringsWriter.Table((0x1234, "Label")));
        var output = Path.Combine(temp.Path, "out", "Pet.esp");
        var outStrings = Path.Combine(temp.Path, "out", "Strings");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        using (var plugin = PluginFile.Read(source))
        {
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetField(P(0x800), "GMST\\StringValue", "x")).Status);
            Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SaveStrings(outStrings, "en")).Status);
            plugin.LoadStrings(Path.Combine(temp.Path, "src", "Strings"), "en");
            Assert.True(plugin.SetField(P(0x800), "GMST\\StringValue", "Café"));
            plugin.Write(output);
            plugin.SaveStrings(outStrings, "en");
        }

        using var env = RadicleEnvironment.Load(new[] { output });
        using var strings = StringTables.Load(env, outStrings);
        Assert.Equal("Café", strings.RecordText(env.Winner(P(0x800))!.Value, "GMST\\StringValue"));
    }

    // Detects: the assets overload of LoadStrings not reaching the archived tables, so a copy into a plain plugin fails.
    [Fact]
    public void ArchivedStringsResolveWhenCopyingIntoAPlainPlugin()
    {
        using var temp = new TempDirectory();
        var source = temp.Write("Data/Pet.esp", Build(0x80, System.Array.Empty<string>(),
            Top("GMST", new Rec("GMST", 0x800, new[] { ("EDID", Z("sLabel")), ("DATA", U32(0x1234)) }))));
        var archive = temp.Write("Data/Pet - Main.ba2",
            Ba2Writer.General(("Strings\\Pet_en.STRINGS", StringsWriter.Table((0x1234, "Archived")))));
        using var assets = AssetResolver.OpenRoots(System.Array.Empty<string>(), new[] { archive });
        using var plugin = PluginFile.Read(source);
        using var patch = PluginFile.Create("Patch.esp");
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => patch.CopyRecordOverride(plugin, P(0x800))).Status);
        plugin.LoadStrings(null, "en", assets);
        Assert.Equal(RecordCopyStatus.Inserted, patch.CopyRecordOverride(plugin, P(0x800)));
        Assert.Contains("Archived", System.Text.Encoding.UTF8.GetString(patch.ToBytes()));
    }

    [Fact]
    public void CopyRecordVersionInsertsReplacesAndTheLightFlagReadsBack()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });
        using var plugin = PluginFile.Create("Patch.esp");
        var version = env.Winner(M(0x810))!.Value;
        Assert.Equal(RecordCopyStatus.Inserted, plugin.CopyRecordVersion(env, version));
        Assert.Equal(RecordCopyStatus.AlreadyExists, plugin.CopyRecordVersion(env, version));
        Assert.Equal(RecordCopyStatus.Replaced, plugin.CopyRecordVersion(env, version, overwrite: true));
        Assert.True(plugin.RemoveRecord(M(0x810)));

        plugin.SetLightFlag(true);
        Assert.NotEqual(0u, BitConverter.ToUInt32(plugin.ToBytes(), 8) & 0x200u);
        plugin.SetLightFlag(false);
        Assert.Equal(0u, BitConverter.ToUInt32(plugin.ToBytes(), 8) & 0x200u);
    }
}

public class PluginCoreMigrationTests
{
    [Fact]
    public void CreateEmptyCollectCollisionLayersAndCountChangedSubrecords()
    {
        using var empty = PluginCoreOps.CreateEmpty("Fresh.esl");
        Assert.Empty(PluginCoreOps.CollectCollisionLayers(empty));
        Assert.Equal(0, PluginCoreOps.CountChangedSubrecords(empty, empty, new FormKey("Fresh.esl", 0x801)));

        var root = Directory.CreateTempSubdirectory("radicle_plugin_core_diff_");
        try
        {
            var prevDir = Directory.CreateDirectory(Path.Combine(root.FullName, "prev"));
            var currDir = Directory.CreateDirectory(Path.Combine(root.FullName, "curr"));
            var prevPath = Path.Combine(prevDir.FullName, "Diff.esp");
            var currPath = Path.Combine(currDir.FullName, "Diff.esp");
            File.WriteAllBytes(prevPath, Build(0, Array.Empty<string>(),
                Top("RACE", new Rec("RACE", 0x801, new[] { ("EDID", Z("OldRace")) }))));
            File.WriteAllBytes(currPath, Build(0, Array.Empty<string>(),
                Top("RACE", new Rec("RACE", 0x801, new[] { ("EDID", Z("NewRace")) }))));

            using var prev = PluginFile.Read(prevPath);
            using var curr = PluginFile.Read(currPath);
            Assert.Equal(1, PluginCoreOps.CountChangedSubrecords(prev, curr, new FormKey("Diff.esp", 0x801)));
        }
        finally
        {
            root.Delete(recursive: true);
        }
    }

    [Fact]
    public void ArmorRacesDecodesRacesAndDefaultRace()
    {
        var root = Directory.CreateTempSubdirectory("radicle_plugin_core_armor_");
        try
        {
            var path = Path.Combine(root.FullName, "Armor.esp");
            File.WriteAllBytes(path, Build(0, Array.Empty<string>(),
                Top("RACE",
                    new Rec("RACE", 0x801, new[] { ("EDID", Z("HumanRace")) }),
                    new Rec("RACE", 0x802, new[] { ("EDID", Z("GhoulRace")) })),
                Top("ARMA",
                    new Rec("ARMA", 0x810, new[] { ("RNAM", U32(0x801)), ("MODL", U32(0x802)) })),
                Top("ARMO",
                    new Rec("ARMO", 0x820, new[] { ("RNAM", U32(0x802)), ("MODL", U32(0x810)) }))));

            using var env = RadicleEnvironment.Load(new[] { path });
            var armor = env.Winner(new FormKey("Armor.esp", 0x820));
            Assert.NotNull(armor);

            var races = PluginCoreOps.DecodeArmorRaces(env, armor!.Value);
            Assert.Equal(2, races.Races.Count);
            Assert.Equal(0x801u, races.Races[0].LocalId);
            Assert.Equal(0x802u, races.Races[1].LocalId);
            Assert.NotNull(races.DefaultRace);
            Assert.Equal(0x802u, races.DefaultRace!.Value.LocalId);
        }
        finally
        {
            root.Delete(recursive: true);
        }
    }
}

public class RecordReferencesTests
{
    private static RadicleEnvironment Load(TempDirectory temp)
    {
        var baseBytes = PluginWriter.Build(0, Array.Empty<string>(),
            PluginWriter.Top("WEAP", new Rec("WEAP", 0x800, Array.Empty<(string, byte[])>())));
        var patchBytes = PluginWriter.Build(0, new[] { "Base.esm" },
            PluginWriter.Top("MISC", new Rec("MISC", 0x01000801, new[] { ("NAME", Bytes.U32(0x800)) })));
        return RadicleEnvironment.Load(new[] { temp.Write("Base.esm", baseBytes), temp.Write("Patch.esp", patchBytes) });
    }

    [Fact]
    public void InboundLinksCarryTheLinkingRecordAndSubrecord()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var inbound = Assert.Single(env.ReferencedBy(new FormKey("Base.esm", 0x800)));
        Assert.Equal(new FormKey("Patch.esp", 0x801), inbound.Record);
        Assert.Equal(1, inbound.PluginIndex);
        Assert.Equal("NAME", inbound.Subrecord);
        Assert.Equal(0UL, inbound.Offset);
    }

    [Fact]
    public void AnUnknownKeyHasNoLinks()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Empty(env.ReferencedBy(new FormKey("Base.esm", 0x999)));
    }
}
