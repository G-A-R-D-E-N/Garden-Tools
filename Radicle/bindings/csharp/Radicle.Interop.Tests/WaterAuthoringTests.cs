using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class WaterAuthoringTests
{
    private const string Plugin = "Water.esm";

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey Full = K(0x800), Short = K(0x801), Bare = K(0x802),
        Matt = K(0x810), Sndr = K(0x811), Spel = K(0x812), Imgs = K(0x813), Misc = K(0x814);

    private static byte[] Visual(int size)
    {
        var dnam = new byte[size];
        for (var offset = 0; offset + 4 <= Math.Min(size, 200); offset += 4) BitConverter.GetBytes(offset + 0.5f).CopyTo(dnam, offset);
        foreach (var color in new[] { 4, 8, 36, 96, 192, 196 })
        {
            if (color + 4 > size) continue;
            dnam[color] = 0x10;
            dnam[color + 1] = 0x20;
            dnam[color + 2] = 0x30;
            dnam[color + 3] = 0xFF;
        }
        if (size > 200) dnam[200] = 1;
        return dnam;
    }

    private static byte[] Source(uint flags = 1)
    {
        var edid = ("EDID", Z("Other"));
        var others = new[] { ("MATT", 0x810u), ("SNDR", 0x811u), ("SPEL", 0x812u), ("IMGS", 0x813u), ("MISC", 0x814u) };
        return Build(flags, Array.Empty<string>(),
            new[]
            {
                Top("WATR",
                    new Rec("WATR", 0x800, new[]
                    {
                        ("EDID", Z("Lake")), ("FULL", Z("Lake water")), ("ANAM", new byte[] { 0x50 }), ("FNAM", new byte[] { 1 }),
                        ("TNAM", U32(0x810)), ("SNAM", U32(0x811)), ("XNAM", U32(0x812)), ("YNAM", U32(0x812)), ("INAM", U32(0x813)),
                        ("DATA", Array.Empty<byte>()), ("DNAM", Visual(201)), ("GNAM", Enumerable.Repeat((byte)0xAB, 12).ToArray()),
                        ("NAM0", F32(1, 2, 3)), ("NAM1", F32(4, 5, 6)), ("NAM2", Z("water\\n1.dds")), ("NAM3", Z("water\\n2.dds")),
                        ("NAM4", Z("water\\n3.dds")),
                    }),
                    new Rec("WATR", 0x801, new[]
                    {
                        ("EDID", Z("Old")), ("ANAM", new byte[] { 0x27 }), ("FNAM", new byte[] { 0 }), ("XNAM", U32(0x812)),
                        ("INAM", U32(0x813)), ("DATA", Array.Empty<byte>()), ("DNAM", Visual(188)), ("GNAM", new byte[12]),
                        ("NAM0", F32(0, 0, 0)), ("NAM1", F32(0, 0, 0)), ("NAM2", Z("a.dds")), ("NAM3", Z("b.dds")), ("NAM4", Z("c.dds")),
                    }),
                    new Rec("WATR", 0x802, new[] { ("EDID", Z("Bare")), ("FNAM", new byte[] { 0 }), ("DNAM", Visual(201)) })),
            }.Concat(others.Select(o => Top(o.Item1, new Rec(o.Item1, o.Item2, new[] { edid })))).ToArray());
    }

    private static Status Refusal(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Fact]
    public void VisualFieldsColorsAndLinksSurviveReload()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.SetScalar(Full, "WATR\\DepthAmount", "2048"));
        Assert.True(plugin.SetScalar(Full, "WATR\\ShallowColorGreen", "200"));
        Assert.True(plugin.SetScalar(Full, "WATR\\LightColorBlue", "9"));
        Assert.True(plugin.SetScalar(Full, "WATR\\ScreenSpaceReflections", "0"));
        Assert.True(plugin.SetScalar(Full, "WATR\\Layer2UVScale", "50"));
        Assert.True(plugin.SetScalar(Full, "WATR\\Flags", "4"));
        Assert.True(plugin.SetScalar(Full, "WATR\\LinearVelocityZ", "-3.5"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetScalar(Full, "WATR\\ShallowColorRed", "256")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetScalar(Full, "WATR\\ScreenSpaceReflections", "2")));
        Assert.False(plugin.SetScalar(Short, "WATR\\SiltAmount", "1"));
        Assert.False(plugin.SetScalar(Short, "WATR\\DarkColorBlue", "1"));
        Assert.True(plugin.SetScalar(Short, "WATR\\Layer3NoiseFalloff", "123"));
        Assert.True(plugin.SetString(Full, "WATR\\Layer1NoiseTexture", "water\\new.dds"));
        Assert.True(plugin.SetString(Full, "WATR\\Name", "Pond"));
        Assert.False(plugin.SetString(Bare, "WATR\\Name", "Pond"));
        Assert.Equal(1, plugin.FieldCount(Full, "WATR\\ImageSpace"));
        Assert.Equal(0, plugin.FieldCount(Short, "WATR\\ContactSpell"));
        Assert.True(plugin.SetFormLink(Full, "WATR\\OpenSound", null));
        Assert.True(plugin.SetFormLink(Full, "WATR\\MaterialUnused", Matt));
        Assert.True(plugin.SetFormLink(Full, "WATR\\ContactSpell", Spel));
        Assert.False(plugin.SetFormLink(Short, "WATR\\ContactSpell", Spel));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Full, "WATR\\ImageSpace", null)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Full, "WATR\\ImageSpace", Misc)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Full, "WATR\\OpenSound", Imgs)));
        var edited = plugin.ToBytes();
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var water = env.Water(env.Winner(Full)!.Value);
        Assert.Equal((byte?)4, water.Flags);
        Assert.Equal(2048f, water.Visual!.FogDepthAmount);
        Assert.Equal(new ByteColor(0x10, 200, 0x30), water.Visual.FogShallowColor);
        Assert.Equal(new ByteColor(0x10, 0x20, 9), water.Visual.SiltLightColor);
        Assert.False(water.Visual.ScreenSpaceReflections);
        Assert.Equal(50f, water.Noise[1].UvScale);
        Assert.Equal("water\\new.dds", water.Noise[0].Texture);
        Assert.Equal((1f, 2f, -3.5f), water.LinearVelocity);
        var old = env.Water(env.Winner(Short)!.Value);
        Assert.Null(old.Visual!.SiltAmount);
        Assert.Equal(123f, old.Noise[2].NoiseFalloff);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
        Assert.Equal(1, reloaded.FieldCount(Full, "WATR\\OpenSound"));
    }

    [Fact]
    public void OptionalSubrecordsAddRemoveAndLocalizedNameIsRefused()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.AddSubrecord(Bare, "SNAM"));
        Assert.True(plugin.SetFormLink(Bare, "WATR\\OpenSound", Sndr));
        Assert.True(plugin.AddSubrecord(Bare, "NAM0"));
        Assert.True(plugin.SetScalar(Bare, "WATR\\LinearVelocityY", "2"));
        Assert.True(plugin.AddSubrecord(Bare, "NAM2"));
        Assert.True(plugin.SetString(Bare, "WATR\\Layer1NoiseTexture", "n.dds"));
        foreach (var refused in new[] { "TNAM", "XNAM", "YNAM", "INAM", "DATA", "GNAM" })
            Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Bare, refused)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Bare, "DNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Bare, "FNAM")));
        Assert.True(plugin.RemoveSubrecord(Full, "GNAM"));
        Assert.False(plugin.RemoveSubrecord(Full, "GNAM"));
        Assert.True(plugin.RemoveSubrecord(Full, "TNAM"));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var bare = env.Water(env.Winner(Bare)!.Value);
        Assert.Equal((0f, 2f, 0f), bare.LinearVelocity);
        Assert.Equal("n.dds", bare.Noise[0].Texture);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(1, reloaded.FieldCount(Bare, "WATR\\OpenSound"));
        Assert.Equal(0, reloaded.FieldCount(Full, "WATR\\MaterialUnused"));

        var localizedPath = Path.Combine(temp.Path, "Localized", Plugin);
        Directory.CreateDirectory(Path.GetDirectoryName(localizedPath)!);
        File.WriteAllBytes(localizedPath, Source(0x81));
        using var localized = PluginFile.Read(localizedPath);
        Assert.Equal(Status.InvalidArgument, Refusal(() => localized.SetString(Full, "WATR\\Name", "Pond")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => localized.AddSubrecord(Bare, "FULL")));
        Assert.True(localized.SetString(Full, "WATR\\Layer3NoiseTexture", "l.dds"));
    }

    [Fact]
    public void CreatesWaterFromTheXEditDefaults()
    {
        using var temp = new TempDirectory();
        var path = Path.Combine(temp.Path, "Created", Plugin);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using (var plugin = PluginFile.Create(Plugin))
        {
            var water = plugin.CreateRecord("WATR", "NewWater");
            Assert.Equal(0x800u, water.LocalId);
            Assert.Equal(0, plugin.FieldCount(water, "WATR\\OpenSound"));
            Assert.True(plugin.SetScalar(water, "WATR\\Layer1UVScale", "64"));
            Assert.True(plugin.AddSubrecord(water, "NAM2"));
            Assert.True(plugin.SetString(water, "WATR\\Layer1NoiseTexture", "water\\c.dds"));
            plugin.Write(path);
        }

        using var env = RadicleEnvironment.Load(new[] { path });
        var created = env.Water(env.Winner(K(0x800))!.Value);
        Assert.Equal((byte?)0, created.Flags);
        Assert.Equal(8192f, created.Visual!.FogDepthAmount);
        Assert.Equal(0.6f, created.Visual.FogColorShallowRange);
        Assert.Equal(100000f, created.Visual.InteriorSpecularRadius);
        Assert.Equal(64f, created.Noise[0].UvScale);
        Assert.Equal(100f, created.Noise[1].UvScale);
        Assert.Equal(300f, created.Noise[2].NoiseFalloff);
        Assert.Equal(0f, created.Visual.SiltAmount);
        Assert.True(created.Visual.ScreenSpaceReflections);
        Assert.Equal("water\\c.dds", created.Noise[0].Texture);
        Assert.Null(created.LinearVelocity);
    }
}

public class WrldFieldTests
{
    private const string Plugin = "World.esp";

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey World = K(0x0C05);
    private static readonly Radicle.Interop.FormKey ShortWorld = K(0x0C06);

// Constraint: source:Radicle/schema/fallout4/fields.json; WLEV carries two per-level members in one 4-byte payload, MHDT starts with two i16 heights, and OFST/CLSZ are 2x2 u32 grids sized by NAM0/NAM9.
    private static byte[] Fixture()
    {
        var mhdt = new byte[12];
        BitConverter.GetBytes((short)-2).CopyTo(mhdt, 0);
        BitConverter.GetBytes((short)-1).CopyTo(mhdt, 2);
        BitConverter.GetBytes((short)3).CopyTo(mhdt, 4);
        BitConverter.GetBytes((short)4).CopyTo(mhdt, 6);
        BitConverter.GetBytes(0x0B0A0908u).CopyTo(mhdt, 8);
        return Build(0, Array.Empty<string>(),
            Top("WRLD",
                new Rec("WRLD", 0x00000C05, new[]
                {
                    ("EDID", Z("OffsetWorld")),
                    ("NAM0", F32(0f, 0f)),
                    ("NAM9", F32(1f, 1f)),
                    ("WLEV", new byte[] { 0xDF, 0x19, 0x07, 0x0C }),
                    ("MHDT", mhdt),
                    ("OFST", U32(11, 12, 13, 14)),
                    ("CLSZ", U32(21, 22, 23, 24)),
                }),
                new Rec("WRLD", 0x00000C06, new[]
                {
                    ("EDID", Z("ShortOffsetWorld")),
                    ("MHDT", new byte[4]),
                })));
    }

    private static PluginFile Open(TempDirectory temp) => PluginFile.Read(temp.Write(Plugin, Fixture()));

// Constraint: Detects a regression where WLEV/MHDT became unreachable through the managed field-text marshaler, where the OFST/CLSZ grids stopped exposing row-major cells, or where a short payload reported a value instead of NOT_FOUND.
    [Fact]
    public void FieldTextReadsWlevMhdtAndTwoDimensionalGrids()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.Equal("7", plugin.FieldText(World, "WRLD\\LevelWidth"));
        Assert.Equal("12", plugin.FieldText(World, "WRLD\\LevelHeight"));
        Assert.Equal("-2", plugin.FieldText(World, "WRLD\\MaxHeightMinX"));
        Assert.Equal("4", plugin.FieldText(World, "WRLD\\MaxHeightMaxY"));

        Assert.Equal("11", plugin.FieldText(World, "WRLD\\Offset"));
        Assert.Equal("14", plugin.FieldText(World, "WRLD\\Offset", 3));
        Assert.Equal("23", plugin.FieldText(World, "WRLD\\CellSize", 2));
        Assert.Equal(4, plugin.FieldCount(World, "WRLD\\Offset"));
        Assert.False(plugin.TryFieldText(World, "WRLD\\Offset", out _, 4));

        Assert.False(plugin.TryFieldText(ShortWorld, "WRLD\\MaxHeightMinX", out var missing));
        Assert.Equal(string.Empty, missing);
        Assert.Throws<KeyNotFoundException>(() => plugin.FieldText(ShortWorld, "WRLD\\MaxHeightMinX"));
        Assert.False(plugin.TryFieldText(ShortWorld, "WRLD\\MaxHeightCellTopLeft", out _));
        Assert.False(plugin.TryFieldText(K(0x0C99), "WRLD\\LevelWidth", out _));
    }

// Constraint: Detects a regression where WLEV/MHDT or a grid cell could not be edited through SetScalar, or where the edits did not survive a save and fresh read.
    [Fact]
    public void SetScalarWritesLevelMaxHeightAndGridCells()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetScalar(World, "WRLD\\LevelHeight", "40"));
        Assert.True(plugin.SetScalar(World, "WRLD\\MaxHeightMinX", "-300"));
        Assert.True(plugin.SetScalar(World, "WRLD\\Offset", "99", 1));
        Assert.True(plugin.SetScalar(World, "WRLD\\CellSize", "77", 3));

        var output = temp.Write("saved/" + Plugin, plugin.ToBytes());
        using var reloaded = PluginFile.Read(output);
        Assert.Equal("40", reloaded.FieldText(World, "WRLD\\LevelHeight"));
        Assert.Equal("-300", reloaded.FieldText(World, "WRLD\\MaxHeightMinX"));
        Assert.Equal("99", reloaded.FieldText(World, "WRLD\\Offset", 1));
        Assert.Equal("77", reloaded.FieldText(World, "WRLD\\CellSize", 3));
    }
}

public class HlodFieldTests
{
    private static byte[] Slot(string mesh)
    {
        var slot = new byte[260];
        var text = Z(mesh);
        Array.Copy(text, slot, text.Length);
        return slot;
    }

    private static byte[] WaterVisual()
    {
        var dnam = new byte[201];
        BitConverter.GetBytes(1500f).CopyTo(dnam, 0);
        dnam[4] = 10;
        dnam[5] = 20;
        dnam[6] = 30;
        BitConverter.GetBytes(0.25f).CopyTo(dnam, 128);
        BitConverter.GetBytes(300f).CopyTo(dnam, 176);
        dnam[200] = 1;
        return dnam;
    }

    [Fact]
    public void DecodesDistantLodWaterTypeAndWaterRecords()
    {
        using var temp = new TempDirectory();
        var plugin = temp.Write("Fields.esm", Build(0x1, Array.Empty<string>(),
            Top("STAT",
                new Rec("STAT", 0x800, new[] { ("MNAM", Slot(@"Meshes\LOD\a_lod_0.nif").Concat(Slot(@"Meshes\LOD\a_lod_1.nif")).ToArray()) }),
                new Rec("STAT", 0x801, Array.Empty<(string, byte[])>())),
            Top("ACTI", new Rec("ACTI", 0x810, new[] { ("WNAM", U32(0x840)) })),
            Top("WATR", new Rec("WATR", 0x840, new[]
            {
                ("FNAM", new byte[] { 0x05 }), ("DNAM", WaterVisual()), ("NAM0", F32(1, 2, 3)),
                ("NAM2", Z(@"Textures\water\noise.dds")),
            })),
            Top("CELL", new Grp(0, 2, new Node[]
            {
                new Grp(0, 3, new Node[]
                {
                    new Rec("CELL", 0x820, new[] { ("DATA", new byte[] { 1 }), ("XCWT", U32(0x840)) }),
                }),
            })),
            Top("WRLD", new Rec("WRLD", 0x830, new[]
            {
                ("EDID", Z("World")), ("DNAM", F32(-2048, 0)), ("NAM3", U32(0x840)), ("NAM4", F32(-1024)),
            }))));
        using var env = RadicleEnvironment.Load(new[] { plugin });
        FormKey K(uint id) => new("Fields.esm", id);

        var lod = env.StaticDistantLod(env.Winner(K(0x800))!.Value);
        Assert.Equal(2, lod.LevelCount);
        Assert.Equal(@"Meshes\LOD\a_lod_0.nif", lod.Meshes[0]);
        Assert.Equal(@"Meshes\LOD\a_lod_1.nif", lod.Meshes[1]);
        Assert.Null(lod.Meshes[2]);
        Assert.Null(lod.Meshes[3]);

        var none = env.StaticDistantLod(env.Winner(K(0x801))!.Value);
        Assert.Equal(0, none.LevelCount);
        Assert.All(none.Meshes, m => Assert.Null(m));

        Assert.Equal(K(0x840), env.ActivatorWaterType(env.Winner(K(0x810))!.Value));

        var water = env.Water(env.Winner(K(0x840))!.Value);
        Assert.Equal((byte?)5, water.Flags);
        Assert.Equal(1500f, water.Visual!.FogDepthAmount);
        Assert.Equal(new ByteColor(10, 20, 30), water.Visual.FogShallowColor);
        Assert.Equal(0.25f, water.Noise[0].WindDirection);
        Assert.Equal(300f, water.Noise[0].NoiseFalloff);
        Assert.Equal(@"Textures\water\noise.dds", water.Noise[0].Texture);
        Assert.Null(water.Noise[1].Texture);
        Assert.Equal((1f, 2f, 3f), water.LinearVelocity);
        Assert.True(water.Visual.ScreenSpaceReflections);

        Assert.Equal(K(0x840), env.Cell(env.Winner(K(0x820))!.Value).Water);

        var world = env.Worldspace(env.Winner(K(0x830))!.Value);
        Assert.Equal(K(0x840), world.LodWater);
        Assert.Equal(-1024f, world.LodWaterHeight);
    }
}

public class VanillaEnumTests
{
    private static string Master() =>
        Path.Combine(Environment.GetEnvironmentVariable("FO4_DATA_DIR")!, "Fallout4.esm");

    private static Record Form(RadicleEnvironment env, uint id) => env.Winner(new FormKey("Fallout4.esm", id))!.Value;

    [Fact]
    public void EnumValuesEqualTheConstantsTheEngineHardCodes()
    {
        Assert.Equal(new[] { 1, 2, 4 }, new[] { FurnitureAnimType.Sit, FurnitureAnimType.Lay, FurnitureAnimType.Lean }.Select(a => (int)a));
        Assert.Equal(0x8000_0000u, (uint)FurnitureMarkerFlag.IsSleepFurniture);
        Assert.Equal(0x003F_FFFFu, (uint)FurnitureMarkerFlag.InteractionPointMask);
        Assert.Equal(0x0200_0000u, (uint)FurnitureRecordFlag.PowerArmor);
        Assert.Equal(new[] { 1, 2, 4, 8, 16 },
            new[] { FurnitureMarkerSides.Front, FurnitureMarkerSides.Rear, FurnitureMarkerSides.Right, FurnitureMarkerSides.Left, FurnitureMarkerSides.Other }.Select(e => (int)e));
        Assert.Equal(new[] { 1, 2, 4, 8, 16 },
            new[] { FurnitureEntryTypes.Front, FurnitureEntryTypes.Behind, FurnitureEntryTypes.Right, FurnitureEntryTypes.Left, FurnitureEntryTypes.Up }.Select(e => (int)e));
        Assert.Equal(new[] { 2, 7, 8, 9 },
            new[] { FurnitureBenchType.Weapons, FurnitureBenchType.Armor, FurnitureBenchType.PowerArmor, FurnitureBenchType.RobotMod }.Select(b => (int)b));
        Assert.Equal(new[] { 0, 2, 3, 12 },
            new[] { PackageLocationType.NearReference, PackageLocationType.NearPackageStart, PackageLocationType.NearEditorLocation, PackageLocationType.NearSelf }.Select(t => (int)t));
        Assert.Equal(0, (int)PackageTargetType.SpecificReference);
        Assert.Equal(Enumerable.Range(0, 15), Enum.GetValues<PackageLocationType>().Select(t => (int)t));
        Assert.Equal(Enumerable.Range(0, 9), Enum.GetValues<PackageTargetType>().Select(t => (int)t));
    }

    [DataFileFact("Fallout4.esm")]
    public void FurnitureEnumsMatchTheVanillaMaster()
    {
        using var env = RadicleEnvironment.Load(new[] { Master() });

        var sit = env.Furniture(Form(env, 0x4CD2));
        Assert.Equal(0x4000_0001u, sit.MarkerFlags);
        Assert.Equal(FurnitureMarkerFlag.HasModel | (FurnitureMarkerFlag)1, sit.MarkerFlagSet);
        Assert.False(sit.IsSleepFurniture);
        Assert.False(sit.IsPowerArmor);
        Assert.All(sit.EntryPoints, e => Assert.Equal(FurnitureAnimType.Sit, e.Animation));
        Assert.All(sit.EntryPoints, e => Assert.Equal(FurnitureEntryTypes.Front | FurnitureEntryTypes.Right | FurnitureEntryTypes.Left, e.Entries));

        var bed = env.Furniture(Form(env, 0x20C40));
        Assert.Equal(0x8800_0001u, bed.MarkerFlags);
        Assert.Equal(FurnitureMarkerFlag.IsSleepFurniture | FurnitureMarkerFlag.MustExitToTalk | (FurnitureMarkerFlag)1, bed.MarkerFlagSet);
        Assert.True(bed.IsSleepFurniture);
        Assert.False(bed.IsPowerArmor);

        var frame = env.Furniture(Form(env, 0x34309));
        Assert.True(frame.IsPowerArmor);
        Assert.True(frame.RecordFlagSet.HasFlag(FurnitureRecordFlag.PowerArmor | FurnitureRecordFlag.HasContainer));
        Assert.Equal(FurnitureBenchType.PowerArmor, frame.BenchKind);

        var perch = env.Furniture(Form(env, 0x126301));
        Assert.Equal(FurnitureMarkerFlag.IsPerch | FurnitureMarkerFlag.HasModel | (FurnitureMarkerFlag)1, perch.MarkerFlagSet);
        Assert.True(perch.RecordFlagSet.HasFlag(FurnitureRecordFlag.IsPerch));
        Assert.False(perch.IsPowerArmor);

        var all = new List<FurnitureRecord>();
        foreach (var record in env.WinnersOf("FURN"))
        {
            try { all.Add(env.Furniture(record)); }
            catch (RadicleException) { }
        }
        Assert.True(all.Count > 400);
        var entries = all.SelectMany(f => f.EntryPoints).ToList();
        Assert.All(entries, e => Assert.True(Enum.IsDefined(e.Animation), $"anim type {e.AnimType}"));
        Assert.All(entries, e => Assert.Equal(0, e.EntryPoints & ~0x1F));
        Assert.Contains(entries, e => e.Animation == FurnitureAnimType.Sit);
        Assert.Contains(all, f => f.IsSleepFurniture);
        Assert.Contains(all, f => f.IsPowerArmor);
        Assert.All(all, f => Assert.Equal(f.MarkerFlags is { } m && (m & 0x8000_0000u) != 0, f.IsSleepFurniture));
        Assert.All(all.Where(f => f.BenchType is { }), f => Assert.True(Enum.IsDefined(f.BenchKind!.Value), $"bench {f.BenchType}"));
    }

    [DataFileFact("Fallout4.esm")]
    public void PackageEnumsMatchTheVanillaMaster()
    {
        using var env = RadicleEnvironment.Load(new[] { Master() });

        bool HasLocation(uint id, PackageLocationType kind) => env.Package(Form(env, id)).Locations.Any(l => l.Kind == kind);
        bool HasTarget(uint id, PackageTargetType kind) => env.Package(Form(env, id)).Targets.Any(t => t.Kind == kind);
        Assert.True(HasLocation(0x2CBC, PackageLocationType.NearReference));
        Assert.True(HasLocation(0x2CC8, PackageLocationType.InCell));
        Assert.True(HasLocation(0x2A838, PackageLocationType.NearPackageStart));
        Assert.True(HasLocation(0x2CB1, PackageLocationType.NearEditorLocation));
        Assert.True(HasLocation(0x2CB5, PackageLocationType.EditorLocationCell));
        Assert.True(HasTarget(0x2CB6, PackageTargetType.SpecificReference));
        Assert.True(HasTarget(0x20C3F, PackageTargetType.ObjectId));
        Assert.True(HasTarget(0x2CE0, PackageTargetType.LinkedReference));

        var locations = new List<PackageLocation>();
        var targets = new List<PackageTarget>();
        foreach (var record in env.WinnersOf("PACK"))
        {
            var package = env.Package(record);
            locations.AddRange(package.Locations);
            targets.AddRange(package.Targets);
        }
        Assert.All(locations, l => Assert.True(l.IsKnownKind, $"location type {l.Type}"));
        Assert.All(targets, t => Assert.True(t.IsKnownKind, $"target type {t.Type}"));
        var locationKinds = locations.Select(l => l.Kind).ToHashSet();
        var expectedLocations = new[]
        {
            PackageLocationType.NearReference, PackageLocationType.InCell, PackageLocationType.NearPackageStart,
            PackageLocationType.NearEditorLocation, PackageLocationType.NearLinkedReference, PackageLocationType.QuestAlias,
            PackageLocationType.LocationHandle, PackageLocationType.NamedSpecialReference, PackageLocationType.DataInputIdMatch,
            PackageLocationType.NearSelf, PackageLocationType.EditorLocationCell, PackageLocationType.AliasCollectionItem,
        };
        Assert.All(expectedLocations, kind => Assert.Contains(kind, locationKinds));
        Assert.Equal(Enum.GetValues<PackageTargetType>().ToHashSet(), targets.Select(t => t.Kind).ToHashSet());
    }
}
