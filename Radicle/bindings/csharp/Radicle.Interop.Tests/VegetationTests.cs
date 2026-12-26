using System.Globalization;
using System.IO;
using System.Linq;
using System;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class VegetationTests
{
    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    [InlineData(33)]
    public void GrassUsesPresentPrefixAndNonmatchingTreeWindStaysOpaque(int size)
    {
        using var temp = new TempDirectory();
        var data = Enumerable.Repeat((byte)1, size).ToArray();
        var path = temp.Write("Vegetation.esm", Build(1, Array.Empty<string>(),
            Top("GRAS", new Rec("GRAS", 0x800, new[] { ("DATA", data) })),
            Top("TREE", new Rec("TREE", 0x801, new[] { ("CNAM", data) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var grass = env.Grass(env.Winner(new FormKey("Vegetation.esm", 0x800))!.Value)!;
        Assert.Equal(size == 0 ? 0 : 1, grass.Density);
        Assert.Equal(size < 29 ? 0 : 1, grass.Flags);
        Assert.Null(env.Tree(env.Winner(new FormKey("Vegetation.esm", 0x801))!.Value).Wind);
    }
    [Fact]
    public void GrassGetterPreservesEncodedFieldsAndExistingMetadata()
    {
        using var temp = new TempDirectory();
        var data = new byte[] { 0xFE, 4, 90, 0xAA, 0xF4, 1, 0xCC, 0xBB }.Concat(U32(7))
            .Concat(F32(32, 0.2f, 0.5f, 10)).Concat(new byte[] { 0x81, 0xBB, 0xCC, 0xDD }).ToArray();
        var path = temp.Write("Vegetation.esm", Build(1, Array.Empty<string>(), Top("GRAS",
            new Rec("GRAS", 0x800, new[] { ("DATA", data), ("MODL", Z("grass.nif")), ("OBND", new byte[12]) }),
            new Rec("GRAS", 0x801, Array.Empty<(string, byte[])>()))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var record = env.Winner(new FormKey("Vegetation.esm", 0x800))!.Value;
        Assert.Equal(new Grass(0xFE, 4, 90, 500, 7, 32, 0.2f, 0.5f, 10, 0x81), env.Grass(record));
        Assert.Equal("grass.nif", env.Info(record).ModelPath); Assert.Equal(new Bounds(), env.Info(record).Bounds);
        Assert.Null(env.Grass(env.Winner(new FormKey("Vegetation.esm", 0x801))!.Value));
    }

    [Fact]
    public void TreeGetterCopiesWindAndHarvestFields()
    {
        using var temp = new TempDirectory();
        var wind = Enumerable.Range(0, 12).Select(i => (float)i).ToArray();
        var path = temp.Write("Vegetation.esm", Build(1, Array.Empty<string>(), Top("TREE", new Rec("TREE", 0x800,
            new[] { ("CNAM", F32(wind)), ("PFIG", U32(0x810)), ("SNAM", U32(0x811)), ("PFPC", new byte[] { 1, 2, 3, 4 }) }))));
        Tree tree;
        using (var env = RadicleEnvironment.Load(new[] { path })) tree = env.Tree(env.Winner(new FormKey("Vegetation.esm", 0x800))!.Value);
        Assert.Equal(wind, tree.Wind); Assert.Equal(new byte[] { 1, 2, 3, 4 }, tree.Harvest.Seasons);
        Assert.Equal(new FormKey("Vegetation.esm", 0x810), tree.Harvest.Ingredient);
        Assert.Equal(new FormKey("Vegetation.esm", 0x811), tree.Harvest.Sound);
    }

    [Fact]
    public void FloraGetterPreservesFlagsAndHarvestAbsence()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Vegetation.esm", Build(1, Array.Empty<string>(), Top("FLOR",
            new Rec("FLOR", 0x800, new[] { ("FNAM", new byte[] { 0x34, 0x80 }), ("PFIG", U32(0x812)), ("PFPC", new byte[] { 5, 6, 7, 8 }) }),
            new Rec("FLOR", 0x801, Array.Empty<(string, byte[])>()))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var flora = env.Flora(env.Winner(new FormKey("Vegetation.esm", 0x800))!.Value);
        Assert.Equal((ushort)0x8034, flora.Flags); Assert.Equal(new byte[] { 5, 6, 7, 8 }, flora.Harvest.Seasons);
        Assert.Equal(new FormKey("Vegetation.esm", 0x812), flora.Harvest.Ingredient); Assert.Null(flora.Harvest.Sound);
        var absent = env.Flora(env.Winner(new FormKey("Vegetation.esm", 0x801))!.Value);
        Assert.Null(absent.Flags); Assert.Null(absent.Harvest.Seasons); Assert.Null(absent.Harvest.Ingredient);
    }

    [Fact]
    public void LandscapeGrassesGetterCopiesRepeatedLinksInOrder()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Vegetation.esm", Build(1, Array.Empty<string>(), Top("LTEX", new Rec("LTEX", 0x800,
            new[] { ("GNAM", U32(0x810)), ("GNAM", U32(0)), ("GNAM", U32(0x810)) }))));
        FormKey?[] keys;
        using (var env = RadicleEnvironment.Load(new[] { path }))
            keys = env.LandscapeGrasses(env.Winner(new FormKey("Vegetation.esm", 0x800))!.Value).ToArray();
        Assert.Equal(new FormKey?[] { new("Vegetation.esm", 0x810), null, new("Vegetation.esm", 0x810) }, keys);
    }
}

public class VegetationEditTests
{
    private static readonly FormKey GrassKey = new("Vegetation.esm", 0x800);
    private static readonly FormKey TreeKey = new("Vegetation.esm", 0x801);
    private static readonly FormKey FloraKey = new("Vegetation.esm", 0x802);

    private static byte[] GrassData() => new byte[] { 0xFE, 4, 90, 0xA5, 0xF4, 1, 0xA5, 0xA5 }.Concat(U32(3))
        .Concat(F32(32, 0.2f, 0.5f, 10)).Concat(new byte[] { 0x81, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5 }).ToArray();

    private static byte[] Source(byte[]? cnam = null, byte[]? grass = null) => Build(1, Array.Empty<string>(),
        Top("GRAS", new Rec("GRAS", 0x800, new[] { ("DATA", grass ?? GrassData()) })),
        Top("TREE", new Rec("TREE", 0x801, new[] { ("CNAM", cnam ?? F32(Enumerable.Range(1, 12).Select(i => (float)i).ToArray())), ("PFPC", new byte[] { 1, 2, 3, 4 }) })),
        Top("FLOR", new Rec("FLOR", 0x802, new[] { ("FNAM", new byte[] { 0x34, 0x80 }), ("PFPC", new byte[] { 5, 6, 7, 8 }) })));

    [Fact]
    public void EditsSaveReloadAndTouchOnlyTheRequestedBytes()
    {
        using var temp = new TempDirectory();
        var source = Source();
        var path = temp.Write("Vegetation.esm", source);
        using var plugin = PluginFile.Read(path);
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\Density", "254"));
        Assert.Equal(source, plugin.ToBytes());
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(GrassKey, "GRAS\\UnitsFromWaterType", "4294967296")).Status);
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\Density", "21"));
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\UnitsFromWaterType", "4294967295"));
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\UnitsFromWaterType", "6"));
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\PositionRange", "1e10"));
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\PositionRange", "32"));
        Assert.True(plugin.SetScalar(GrassKey, "GRAS\\WavePeriod", (12.5f).ToString(CultureInfo.InvariantCulture)));
        Assert.True(plugin.SetScalar(TreeKey, "TREE\\LeafFrequency", (-3.5f).ToString(CultureInfo.InvariantCulture)));
        Assert.True(plugin.SetScalar(TreeKey, "TREE\\Winter", "250"));
        Assert.True(plugin.SetScalar(FloraKey, "FLOR\\Flags", "513"));
        Assert.True(plugin.SetScalar(FloraKey, "FLOR\\Spring", "9"));
        var edited = plugin.ToBytes();
        Assert.Equal(source.Length, edited.Length);
        Assert.Equal(1 + 1 + 1 + 2 + 1 + 2 + 1, source.Zip(edited).Count(pair => pair.First != pair.Second));
        plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        var grass = env.Grass(env.Winner(GrassKey)!.Value)!;
        Assert.Equal(new Grass(21, 4, 90, 500, 6, 32, 0.2f, 0.5f, 12.5f, 0x81), grass);
        var tree = env.Tree(env.Winner(TreeKey)!.Value);
        Assert.Equal(-3.5f, tree.Wind![11]);
        Assert.Equal(1f, tree.Wind[0]);
        Assert.Equal(new byte[] { 1, 2, 3, 250 }, tree.Harvest.Seasons);
        var flora = env.Flora(env.Winner(FloraKey)!.Value);
        Assert.Equal((ushort)513, flora.Flags);
        Assert.Equal(new byte[] { 9, 6, 7, 8 }, flora.Harvest.Seasons);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
    }

    [Fact]
    public void RefusedEditsLeaveTheBytesUntouched()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Vegetation.esm", Source(cnam: new byte[44], grass: new byte[3]));
        using var plugin = PluginFile.Read(path);
        var before = plugin.ToBytes();
        Assert.False(plugin.SetScalar(new FormKey("Vegetation.esm", 0x999), "GRAS\\Density", "1"));
        Assert.False(plugin.SetScalar(GrassKey, "GRAS\\Flags", "1"));
        Assert.False(plugin.SetScalar(TreeKey, "TREE\\TrunkFlexibility", "1"));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(TreeKey, "GRAS\\Density", "1")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(GrassKey, "GRAS\\Nope", "1")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(FloraKey, "FLOR\\Flags", "65536")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(FloraKey, "FLOR\\Spring", "abc")).Status);
        Assert.False(plugin.SetScalar(GrassKey, "GRAS\\UnitsFromWaterType", "8"));
        Assert.Throws<ArgumentNullException>(() => plugin.SetScalar(GrassKey, null!, "1"));
        Assert.Throws<ArgumentNullException>(() => plugin.SetScalar(GrassKey, "GRAS\\Density", null!));
        Assert.Equal(before, plugin.ToBytes());
    }

    [Theory]
    [InlineData("nan")]
    [InlineData("inf")]
    [InlineData("1e39")]
    public void NonFiniteAndOutOfRangeFloatsAreRefused(string value)
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Vegetation.esm", Source());
        using var plugin = PluginFile.Read(path);
        var before = plugin.ToBytes();
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => plugin.SetScalar(GrassKey, "GRAS\\PositionRange", value)).Status);
        Assert.Equal(before, plugin.ToBytes());
    }
}

public class VegetationAuthoringTests
{
    private const string Plugin = "Vegetation.esm";

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey Gras = K(0x800), Tree = K(0x801), TreeBare = K(0x802), Flor = K(0x803),
        Ltex = K(0x804), LtexBare = K(0x805), Sndr = K(0x810), Misc = K(0x811), Stat = K(0x812);

    private static byte[] Hex(string text) => Convert.FromHexString(text);

    private static byte[] Source()
    {
        var edid = ("EDID", Z("Veg"));
        var obnd = ("OBND", new byte[12]);
        var modl = ("MODL", Z("m.nif"));
        var seasons = new byte[] { 1, 2, 3, 4 };
        var cnam = F32(Enumerable.Range(1, 12).Select(i => (float)i).ToArray());
        return Build(1, Array.Empty<string>(),
            Top("GRAS",
                new Rec("GRAS", 0x800, new[] { edid, obnd, modl, ("DATA", Hex("1e005a00000000000000000000000042cdcc4c3e0000003f0000204100000000")) }),
                new Rec("GRAS", 0x806, new[] { edid, obnd, modl })),
            Top("TREE",
                new Rec("TREE", 0x801, new[] { edid, obnd, modl, ("PFPC", seasons), ("CNAM", cnam) }),
                new Rec("TREE", 0x802, new[] { edid, obnd, modl, ("CNAM", cnam) })),
            Top("FLOR", new Rec("FLOR", 0x803, new[] { edid, obnd, ("FULL", U32(7)), modl, ("KSIZ", U32(1)), ("KWDA", U32(0x810)),
                ("FNAM", new byte[2]), ("PFIG", U32(0x811)), ("SNAM", U32(0x810)), ("PFPC", seasons) })),
            Top("LTEX",
                new Rec("LTEX", 0x804, new[] { edid, ("MNAM", U32(0)), ("HNAM", Hex("1e1e")), ("SNAM", Hex("1e")), ("GNAM", U32(0x800)), ("GNAM", U32(0x806)) }),
                new Rec("LTEX", 0x805, new[] { edid, ("MNAM", U32(0)), ("HNAM", Hex("1e1e")), ("SNAM", Hex("1e")) })),
            Top("SNDR", new Rec("SNDR", 0x810, new[] { edid })),
            Top("MISC", new Rec("MISC", 0x811, new[] { edid })),
            Top("STAT", new Rec("STAT", 0x812, new[] { edid })));
    }

    private static Status Refusal(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Theory]
    [InlineData("TREE", "TREE\\Ingredient", "PFIG", "MISC")]
    [InlineData("TREE", "TREE\\HarvestSound", "SNAM", "SNDR")]
    [InlineData("FLOR", "FLOR\\Ingredient", "PFIG", "MISC")]
    [InlineData("FLOR", "FLOR\\HarvestSound", "SNAM", "SNDR")]
    [InlineData("LTEX", "LTEX\\Grasses", "GNAM", "GRAS")]
    public void MalformedLinkPayloadsRefuseWithoutChangingBytes(string record, string field, string subrecord, string targetType)
    {
        foreach (var size in new[] { 0, 3, 5, 8 })
        {
            using var temp = new TempDirectory();
            var source = Build(1, Array.Empty<string>(),
                Top(record, new Rec(record, 0x820, new[] { (subrecord, new byte[size]) })),
                Top(targetType, new Rec(targetType, 0x821, new[] { ("EDID", Z("Target")) })));
            using var plugin = PluginFile.Read(temp.Write(Plugin, source));
            Assert.Equal(Status.InvalidArgument, Refusal(() =>
            {
                if (record == "LTEX") plugin.FormLinkListSet(K(0x820), field, 0, K(0x821));
                else plugin.SetFormLink(K(0x820), field, K(0x821));
            }));
            Assert.Equal(source, plugin.ToBytes());
        }
    }

    [Fact]
    public void LinkEditsEnforceTargetTypesAndNullabilityAndSurviveReload()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.SetFormLink(Flor, "FLOR\\Ingredient", Misc));
        Assert.True(plugin.SetFormLink(Flor, "FLOR\\Ingredient", null));
        Assert.True(plugin.SetFormLink(Flor, "FLOR\\HarvestSound", Sndr));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Flor, "FLOR\\Ingredient", Stat)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Flor, "FLOR\\HarvestSound", null)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Flor, "FLOR\\HarvestSound", Misc)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Flor, "FLOR\\HarvestSound", new Radicle.Interop.FormKey("Other.esm", 1))));
        Assert.False(plugin.SetFormLink(Tree, "TREE\\Ingredient", Misc));
        Assert.True(plugin.AddSubrecord(Tree, "PFIG"));
        Assert.True(plugin.AddSubrecord(Tree, "SNAM"));
        Assert.True(plugin.SetFormLink(Tree, "TREE\\Ingredient", Stat));
        Assert.True(plugin.SetFormLink(Tree, "TREE\\HarvestSound", Sndr));
        Assert.True(plugin.SetFormLink(Tree, "TREE\\HarvestSound", null));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Tree, "TREE\\Ingredient", Sndr)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Tree, "TREE\\HarvestSound", Misc)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Flor, "TREE\\HarvestSound", Sndr)));
        Assert.False(plugin.SetFormLink(Flor, "FLOR\\HarvestSound", Sndr, 1));
        var edited = plugin.ToBytes();
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var flora = env.Flora(env.Winner(Flor)!.Value);
        Assert.Null(flora.Harvest.Ingredient);
        Assert.Equal(Sndr, flora.Harvest.Sound);
        var tree = env.Tree(env.Winner(Tree)!.Value);
        Assert.Equal(Stat, tree.Harvest.Ingredient);
        Assert.Null(tree.Harvest.Sound);
        Assert.Equal(new byte[] { 1, 2, 3, 4 }, tree.Harvest.Seasons);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
    }

    [Fact]
    public void LandscapeGrassesEditCountAddRemoveAndDecode()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);
        var grass2 = K(0x806);

        Assert.Equal(2, plugin.FormLinkListCount(Ltex, "LTEX\\Grasses"));
        Assert.Equal(0, plugin.FormLinkListCount(LtexBare, "LTEX\\Grasses"));
        Assert.Throws<System.Collections.Generic.KeyNotFoundException>(() => plugin.FormLinkListCount(K(0x999), "LTEX\\Grasses"));
        Assert.True(plugin.FormLinkListSet(Ltex, "LTEX\\Grasses", 1, Gras));
        var settled = plugin.ToBytes();
        Assert.True(plugin.FormLinkListSet(Ltex, "LTEX\\Grasses", 1, Gras));
        Assert.Equal(settled, plugin.ToBytes());
        Assert.False(plugin.FormLinkListSet(Ltex, "LTEX\\Grasses", 2, Gras));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.FormLinkListSet(Ltex, "LTEX\\Grasses", 0, null)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.FormLinkListSet(Ltex, "LTEX\\Grasses", 0, Stat)));
        Assert.Equal(settled, plugin.ToBytes());
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Ltex, "GNAM")));

        Assert.True(plugin.FormLinkListInsert(Ltex, "LTEX\\Grasses", 2, Gras));
        Assert.Equal(3, plugin.FormLinkListCount(Ltex, "LTEX\\Grasses"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.FormLinkListInsert(Ltex, "LTEX\\Grasses", 0, Stat)));
        Assert.True(plugin.RemoveSubrecord(Ltex, "GNAM", 0));
        Assert.False(plugin.RemoveSubrecord(Ltex, "GNAM", 2));
        Assert.True(plugin.FormLinkListInsert(LtexBare, "LTEX\\Grasses", 0, Gras));
        Assert.True(plugin.FormLinkListInsert(LtexBare, "LTEX\\Grasses", 1, grass2));
        Assert.True(plugin.RemoveSubrecord(LtexBare, "GNAM", 1));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Ltex, "SNAM")));
        var edited = plugin.ToBytes();
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal(new Radicle.Interop.FormKey?[] { Gras, Gras }, env.LandscapeGrasses(env.Winner(Ltex)!.Value));
        Assert.Equal(new Radicle.Interop.FormKey?[] { Gras }, env.LandscapeGrasses(env.Winner(LtexBare)!.Value));
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
    }

    [Fact]
    public void OptionalSubrecordsAddAndRemoveWhileRequiredAndCoupledOnesAreRefused()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write(Plugin, Source()));

        Assert.True(plugin.AddSubrecord(TreeBare, "PFPC"));
        Assert.True(plugin.AddSubrecord(TreeBare, "PFPC"));
        Assert.True(plugin.RemoveSubrecord(Tree, "PFPC"));
        Assert.False(plugin.RemoveSubrecord(Tree, "PFPC"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Tree, "CNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Flor, "PFPC")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Flor, "FULL")));
        foreach (var coupled in new[] { "KSIZ", "KWDA", "MODL", "DEST" })
        {
            Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Flor, coupled)));
            Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Flor, coupled)));
        }
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Flor, "PRPS")));
        Assert.True(plugin.RemoveSubrecord(Flor, "SNAM"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Flor, "SNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Gras, "DATA")));
        Assert.True(plugin.RemoveSubrecord(Ltex, "GNAM", 1));
    }

    [Fact]
    public void CreatedVegetationRecordsDecodeWithTheirDefaultsAfterSaveAndReload()
    {
        using var temp = new TempDirectory();
        var path = Path.Combine(temp.Path, "Created", Plugin);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using (var plugin = PluginFile.Create(Plugin))
        {
            var newGras = plugin.CreateRecord("GRAS", "NewGrass");
            var newTree = plugin.CreateRecord("TREE", "NewTree");
            var newFlor = plugin.CreateRecord("FLOR", "NewFlora");
            var newLtex = plugin.CreateRecord("LTEX", "NewLand");
            Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.CreateRecord("BPTD", "X")));
            Assert.True(plugin.AddSubrecord(newFlor, "FNAM"));
            Assert.True(plugin.SetScalar(newFlor, "FLOR\\Flags", "513"));
            Assert.True(plugin.SetScalar(newGras, "GRAS\\Density", "44"));
            Assert.True(plugin.AddSubrecord(newTree, "PFIG"));
            Assert.True(plugin.FormLinkListInsert(newLtex, "LTEX\\Grasses", 0, newGras));
            plugin.Write(path);
            Assert.Equal(new[] { 0x800u, 0x801u, 0x802u, 0x803u }, new[] { newGras.LocalId, newTree.LocalId, newFlor.LocalId, newLtex.LocalId });
        }

        using var env = RadicleEnvironment.Load(new[] { path });
        var grass = env.Grass(env.Winner(K(0x800))!.Value)!;
        Assert.Equal(new Grass(44, 0, 90, 0, 0, 32f, 0.2f, 0.5f, 10f, 0), grass);
        var tree = env.Tree(env.Winner(K(0x801))!.Value);
        Assert.Equal(new float[] { 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1 }, tree.Wind);
        Assert.Null(tree.Harvest.Ingredient);
        var flora = env.Flora(env.Winner(K(0x802))!.Value);
        Assert.Equal((ushort)513, flora.Flags);
        Assert.Equal(new byte[] { 0, 0, 0, 0 }, flora.Harvest.Seasons);
        Assert.Equal(new Radicle.Interop.FormKey?[] { K(0x800) }, env.LandscapeGrasses(env.Winner(K(0x803))!.Value));
    }
}

public class SpawnTests
{
    private const uint Npc = 0x862, NpcPicked = 0x872, LvlnEmpty = 0x870, LvlnOne = 0x87F, Armor = 0x910;
    private const uint ItemOne = 0xB00, ItemTwo = 0xB01;
    private const uint Placed = 0x930, PlacedParent = 0x931, PlacedLeveled = 0x932, Zone = 0x940;

    private static FormKey Key(uint local) => new("Base.esm", local);

    private static Rec NpcRecord(uint id) => new("NPC_", id, new[] { ("EDID", Z("Npc")), ("ACBS", new byte[20]) });

    private static Rec Leveled(string signature, uint id, byte flags, params (ushort Level, uint Item, ushort Count)[] entries) =>
        new(signature, id, new[] { ("EDID", Z("Leveled")), ("LVLD", new byte[] { 0 }), ("LVLM", new byte[] { 0 }),
                ("LVLF", new[] { flags }), ("LLCT", new[] { (byte)entries.Length }) }
            .Concat(entries.Select(e => ("LVLO", BitConverter.GetBytes(e.Level).Concat(new byte[2])
                .Concat(BitConverter.GetBytes(e.Item)).Concat(BitConverter.GetBytes(e.Count)).Concat(new byte[2]).ToArray())))
            .ToArray());

    private static Rec Reference(uint id, uint baseId, params (string Sig, byte[] Data)[] extra) =>
        new("REFR", id, new[] { ("NAME", U32(baseId)) }.Concat(extra).ToArray());

    private static RadicleEnvironment Load(TempDirectory temp)
    {
        var path = temp.Write("Base.esm", Build(0x1, Array.Empty<string>(),
            Top("NPC_", NpcRecord(Npc), NpcRecord(NpcPicked)),
            Top("LVLN", new Rec("LVLN", LvlnEmpty, new[] { ("EDID", Z("LeveledNpc")) }), Leveled("LVLN", LvlnOne, 0x01, (1, NpcPicked, 1))),
            Top("LVLI", Leveled("LVLI", ItemOne, 0x01, (1, Armor, 4)), Leveled("LVLI", ItemTwo, 0x01, (1, Armor, 2), (1, NpcPicked, 6),
                (5, Armor, 9))),
            Top("ARMO", new Rec("ARMO", Armor, new[] { ("EDID", Z("Armor")), ("BOD2", U32(0x8)) })),
            Top("ECZN", new Rec("ECZN", Zone, new[] { ("EDID", Z("Zone")), ("DATA", U32(0, 0).Concat(new byte[] { 0, 7, 0, 50 }).ToArray()) })),
            Top("REFR",
                Reference(Placed, Npc, ("XCNT", U32(3)), ("XLCM", U32(2)), ("XEZN", U32(Zone)),
                    ("XESP", U32(PlacedParent).Concat(new byte[] { 0x01, 0, 0, 0 }).ToArray())),
                Reference(PlacedParent, LvlnEmpty),
                Reference(PlacedLeveled, LvlnOne))));
        return RadicleEnvironment.Load(new[] { path });
    }

    private static Status StatusOf(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Fact]
    public void LeveledPickPicksTheOnlyEntryWithAndWithoutAnOverride()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        foreach (var flags in new[] { LeveledFlagsOverride.None, LeveledFlagsOverride.UseAll, LeveledFlagsOverride.CalculateForEach })
        {
            var pick = env.LeveledPick(Key(LvlnOne), 1, 0, flags);
            Assert.Equal(LeveledPickReason.Picked, pick.Reason);
            Assert.Equal(new[] { Key(NpcPicked) }, pick.Entries);
        }
    }

    [Fact]
    public void LeveledPickReportsItsReasonInsteadOfAStatus()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var empty = env.LeveledPick(Key(LvlnEmpty), 1, 0);
        Assert.Equal(LeveledPickReason.NoEntryAtLevel, empty.Reason);
        Assert.Empty(empty.Entries);
        Assert.Equal(LeveledPickReason.NotLeveledList, env.LeveledPick(Key(Armor), 1, 0).Reason);
        Assert.Equal(LeveledPickReason.ListMissing, env.LeveledPick(Key(0x999), 1, 0).Reason);
    }

    [Fact]
    public void LeveledPickRefusesBadLevelAndBadMask()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPick(Key(LvlnOne), 0, 0)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPick(Key(LvlnOne), 0x10000u, 0)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPick(Key(LvlnOne), 1, 0, (LeveledFlagsOverride)0x08)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPick(Key(LvlnOne), 1, 0, (LeveledFlagsOverride)0x01)));
    }

    [Fact]
    public void LeveledPickCountMultipliesWhenTheFlagIsClearAndRollsWhenForced()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var multiplied = env.LeveledPickCount(Key(LvlnOne), 1, 0, 3);
        Assert.Equal(LeveledPickReason.Picked, multiplied.Reason);
        Assert.Equal((1u, 3u), (multiplied.Rolls, multiplied.Multiplier));
        Assert.Equal(new[] { Key(NpcPicked) }, multiplied.Entries);

        var rolled = env.LeveledPickCount(Key(LvlnOne), 1, 0, 3, LeveledFlagsOverride.CalculateForEach);
        Assert.Equal((3u, 1u), (rolled.Rolls, rolled.Multiplier));
        Assert.Equal(new[] { Key(NpcPicked), Key(NpcPicked), Key(NpcPicked) }, rolled.Entries);

        var none = env.LeveledPickCount(Key(LvlnEmpty), 1, 0, 4, LeveledFlagsOverride.CalculateForEach);
        Assert.Equal(LeveledPickReason.NoEntryAtLevel, none.Reason);
        Assert.Equal(4u, none.Rolls);
        Assert.Empty(none.Entries);
    }

    [Fact]
    public void LeveledPickCountReportsTheRowCountOfEveryEntry()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var single = env.LeveledPickCount(Key(ItemOne), 1, 0, 1);
        Assert.Equal(new[] { Key(Armor) }, single.Entries);
        Assert.Equal(new ushort[] { 4 }, single.EntryCounts);

        var all = env.LeveledPickCount(Key(ItemTwo), 1, 0, 1, LeveledFlagsOverride.UseAll);
        Assert.Equal(new[] { Key(Armor), Key(NpcPicked) }, all.Entries);
        Assert.Equal(new ushort[] { 2, 6 }, all.EntryCounts);

        var rolled = env.LeveledPickCount(Key(ItemOne), 1, 0, 3, LeveledFlagsOverride.CalculateForEach);
        Assert.Equal(new ushort[] { 4, 4, 4 }, rolled.EntryCounts);

        Assert.Empty(env.LeveledPickCount(Key(LvlnEmpty), 1, 0, 4, LeveledFlagsOverride.CalculateForEach).EntryCounts);
    }

    [Fact]
    public void LeveledPickCountRefusesBadCountLevelAndMask()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPickCount(Key(LvlnOne), 1, 0, 0)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPickCount(Key(LvlnOne), 1, 0, 0x8000u)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPickCount(Key(LvlnOne), 0, 0, 1)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.LeveledPickCount(Key(LvlnOne), 1, 0, 1, (LeveledFlagsOverride)0x01)));
    }

    [Fact]
    public void EnableStateFollowsTheParentAndHonoursOverrides()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var placed = env.Winner(Key(Placed))!.Value;
        var verdict = env.RefEnableState(placed);
        Assert.False(verdict.Enabled);
        Assert.Equal(EnableStop.Root, verdict.Stop);
        Assert.Equal(1u, verdict.ChainLength);
        Assert.Equal(Key(PlacedParent), verdict.Deciding);

        var overridden = env.RefEnableState(placed, new[] { new RefEnableOverride(Key(PlacedParent), false) });
        Assert.True(overridden.Enabled);
        Assert.Equal(EnableStop.Overridden, overridden.Stop);

        var duplicate = new[] { new RefEnableOverride(Key(PlacedParent), false), new RefEnableOverride(Key(PlacedParent), true) };
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.RefEnableState(placed, duplicate)));
    }

    [Fact]
    public void EnableStateRefusesANonPlacedRecordAndAForeignRecord()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.RefEnableState(env.Winner(Key(Armor))!.Value)));
        using var otherTemp = new TempDirectory();
        using var other = Load(otherTemp);
        Assert.Throws<ArgumentException>(() => other.RefEnableState(env.Winner(Key(Placed))!.Value));
    }

    [Fact]
    public void PlacedActorSpawnDecodesCountModifierZoneAndEnableState()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var spawn = env.PlacedActorSpawn(env.Winner(Key(Placed))!.Value, 1, 0);
        Assert.Equal(SpawnBaseKind.Npc, spawn.BaseKind);
        Assert.Equal(Key(Npc), spawn.Base);
        Assert.Equal(3, spawn.Count);
        Assert.Equal(2, spawn.LevelModifier);
        Assert.False(spawn.Enable.Enabled);
        Assert.Equal(Key(Zone), spawn.EncounterZone);
        Assert.Equal(Key(Npc), spawn.ResolvedBase);
        Assert.Equal(7, spawn.ZoneMinLevel);
        Assert.False(spawn.LevelRuleVerified);
        Assert.Equal(0u, spawn.ResolvedLevel);
    }

    [Fact]
    public void PlacedActorSpawnResolvesALeveledBaseAtThePlayerLevel()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var spawn = env.PlacedActorSpawn(env.Winner(Key(PlacedLeveled))!.Value, 1, 0);
        Assert.Equal(SpawnBaseKind.LeveledNpc, spawn.BaseKind);
        Assert.Equal(Key(NpcPicked), spawn.ResolvedBase);
        Assert.Null(spawn.EncounterZone);
        Assert.Null(spawn.ZoneMinLevel);
        Assert.Null(spawn.Count);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.PlacedActorSpawn(env.Winner(Key(PlacedLeveled))!.Value, 0, 0)));
    }

    [Fact]
    public void ScriptSpawnPlanPicksTheNpcAndEchoesTheModifier()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var plan = env.ScriptSpawnPlan(Key(Npc), 1, 0, 2);
        Assert.Equal(SpawnBaseKind.Npc, plan.BaseKind);
        Assert.Equal(LeveledPickReason.Picked, plan.Reason);
        Assert.Equal(new[] { Key(Npc) }, plan.Entries);
        Assert.Equal(2, plan.LevelModifier);
        Assert.Null(env.ScriptSpawnPlan(Key(Npc), 1, 0).LevelModifier);
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.ScriptSpawnPlan(Key(Npc), 0, 0)));
    }
}
