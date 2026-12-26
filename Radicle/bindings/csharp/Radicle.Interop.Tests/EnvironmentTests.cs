using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public sealed class WorldFixture : IDisposable
{
    public WorldFixture()
    {
        Directory = new TempDirectory();
        var stat = new Rec("STAT", 0x810, new[] { ("EDID", Z("Rock")), ("OBND", new byte[12]), ("MODL", Z("Rocks\\Rock01.nif")) });
        var refr = new Rec("REFR", 0x803, new[]
        {
            ("EDID", Z("RockRef")), ("NAME", U32(0x810)), ("XAPD", new byte[] { 1 }), ("XAPR", U32(0x804).Concat(F32(0.5f)).ToArray()),
            ("XOWN", U32(0x830, 0, 0)), ("XESP", U32(0x804, 1)), ("XLKR", U32(0, 0x804)), ("XSCL", F32(2)),
            ("DATA", F32(10, 20, 30, 0, 0, 1.5f)), ("MNAM", Z("note")),
        });
        var achr = new Rec("ACHR", 0x804, new[] { ("NAME", U32(0x810)), ("DATA", F32(0, 0, 0, 0, 0, 0)) });
        var land = new Rec("LAND", 0x805, new[]
        {
            ("DATA", U32(1)),
            ("VHGT", F32(-1024).Concat(new byte[] { 1 }).Concat(new byte[1091]).ToArray()),
            ("BTXT", U32(0x811).Concat(new byte[] { 0, 0, 0xFF, 0xFF }).ToArray()),
            ("ATXT", U32(0x810).Concat(new byte[] { 0, 0, 0, 0 }).ToArray()),
            ("VTXT", new byte[] { 0, 0, 0, 0 }.Concat(F32(1)).ToArray()),
        });
        var interiorRef = new Rec("REFR", 0x821, new[] { ("NAME", U32(0x810)), ("DATA", F32(1, 1, 1, 0, 0, 0)) });
        Master = Directory.Write("Master.esm", Build(0x1, Array.Empty<string>(),
            Top("STAT", stat),
            Top("FACT", new Rec("FACT", 0x830, new[] { ("EDID", Z("Owners")) })),
            Top("LCTN", new Rec("LCTN", 0x831, Array.Empty<(string, byte[])>())),
            Top("CELL", new Grp(0, 2, new Node[] { new Grp(0, 3, new Node[]
            {
                new Rec("CELL", 0x820, new[] { ("DATA", new byte[] { 1 }), ("EDID", Z("Vault")) }),
                new Grp(0x820, 6, new Node[] { new Grp(0x820, 8, new Node[] { interiorRef }) }),
            }) })),
            Top("WRLD",
                new Rec("WRLD", 0x800, new[] { ("EDID", Z("World")), ("DNAM", F32(-2048, 0)) }),
                new Grp(0x800, 1, new Node[]
                {
                    new Rec("CELL", 0x801, new[] { ("DATA", new byte[] { 2 }) }),
                    new Grp(0x801, 6, new Node[] { new Grp(0x801, 8, Array.Empty<Node>()) }),
                    new Grp(0, 4, new Node[] { new Grp(0, 5, new Node[]
                    {
                        new Rec("CELL", 0x802, new[] { ("DATA", new byte[] { 2 }), ("XCLC", U32(1, 2, 0)) }),
                        new Grp(0x802, 6, new Node[] { new Grp(0x802, 9, new Node[] { refr, achr, land }) }),
                    }) }),
                }))));
        Patch = Directory.Write("Patch.esp", Build(0, new[] { "Master.esm" },
            Top("WRLD",
                new Rec("WRLD", 0x800, new[] { ("EDID", Z("World")), ("DNAM", F32(-2048, 0)) }),
                new Grp(0x800, 1, new Node[] { new Grp(0, 4, new Node[] { new Grp(0, 5, new Node[]
                {
                    new Rec("CELL", 0x802, new[] { ("DATA", new byte[] { 2 }), ("XCLC", U32(1, 2, 0)) }),
                    new Grp(0x802, 6, new Node[] { new Grp(0x802, 9, new Node[]
                    {
                        new Rec("REFR", 0x803, new[] { ("EDID", Z("RockRef")), ("NAME", U32(0x810)), ("DATA", F32(99, 0, 0, 0, 0, 0)) }),
                    }) }),
                }) }) }))));
    }

    public TempDirectory Directory { get; }
    public string Master { get; }
    public string Patch { get; }

    public void Dispose() => Directory.Dispose();
}

public class EnvironmentTests : IClassFixture<WorldFixture>
{
    private readonly WorldFixture _world;

    public EnvironmentTests(WorldFixture world) => _world = world;

    private static FormKey M(uint id) => new("Master.esm", id);

    [Fact]
    public void FormKeyEqualityIgnoresPluginCase()
    {
        Assert.Equal(new FormKey("Strong_PA.esp", 0x808), new FormKey("strong_PA.esp", 0x808));
        Assert.Single(new HashSet<FormKey> { new("Strong_PA.esp", 0x808), new("strong_PA.esp", 0x808) });
        Assert.NotEqual(new FormKey("Strong_PA.esp", 0x808), new FormKey("Strong_PA.esp", 0x809));
        Assert.Single(new HashSet<FormKey> { default, default });
    }

    // Constraint: detects an engine actor value resolving to another form than records link to, or a recorded or unknown name answering.
    [Fact]
    public void EngineActorValuesResolveWithoutARecord()
    {
        Assert.Equal(new FormKey("Fallout4.esm", 0x32E), RadicleEnvironment.EngineActorValue("PowerGenerated"));
        Assert.Equal(new FormKey("Fallout4.esm", 0x330), RadicleEnvironment.EngineActorValue("powerrequired"));
        Assert.Equal(new FormKey("Fallout4.esm", 0x331), RadicleEnvironment.EngineActorValue("Food"));
        Assert.Equal(new FormKey("Fallout4.esm", 0x332), RadicleEnvironment.EngineActorValue("Water"));
        Assert.Null(RadicleEnvironment.EngineActorValue("Safety"));
        Assert.Null(RadicleEnvironment.EngineActorValue("PowerRadiation"));
    }

    [Fact]
    public void LandscapeHeightsAndBlendDecodeTheCellLand()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        var land = env.CellLandscape(M(0x802))!.Value;
        Assert.Equal(-8184f, env.LandscapeHeights(land)!.Heights[0]);
        var blend = env.LandscapeBlend(land);
        Assert.Equal(M(0x811), blend.Base[0]);
        Assert.Equal(M(0x810), blend.Layers[0].Texture);
        Assert.Equal(1f, blend.Layers[0].Weights[0]);
    }

    [Fact]
    public void LandscapeHeightAndBlendWeightAtReadTheGridCell()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        var land = env.CellLandscape(M(0x802))!.Value;
        var grid = env.LandscapeHeights(land)!;
        Assert.Equal((float?)grid.Heights[0], env.LandscapeHeightAt(land, 0, 0));
        Assert.Equal((float?)grid.Heights[5 * 33 + 7], env.LandscapeHeightAt(land, 5, 7));
        Assert.Equal((float?)grid.Heights[1088], env.LandscapeHeightAt(land, 32, 32));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.LandscapeHeightAt(land, 33, 0)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.LandscapeHeightAt(land, 0, -1)).Status);

        var blend = env.LandscapeBlend(land);
        Assert.Equal((float?)1f, env.LandscapeBlendWeightAt(land, 0, 0, 0));
        Assert.Equal((float?)blend.Layers[0].Weights[3 * 33 + 4], env.LandscapeBlendWeightAt(land, 0, 3, 4));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.LandscapeBlendWeightAt(land, 0, 0, 33)).Status);
        Assert.Throws<ArgumentOutOfRangeException>(() => env.LandscapeBlendWeightAt(land, -1, 0, 0));
        Assert.Throws<ArgumentOutOfRangeException>(() => env.LandscapeBlendWeightAt(land, blend.Layers.Count, 0, 0));
    }

    [Fact]
    public void LoadsPluginsAndResolvesVersions()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        Assert.Equal(new[] { "Master.esm", "Patch.esp" }, env.Plugins.Select(p => p.Filename));
        Assert.True(env.Plugins[0].MasterFlag);
        Assert.Equal(new[] { "Master.esm" }, env.Plugins[1].Masters);
        Assert.Equal(1, env.FindPlugin("PATCH.ESP"));
        Assert.Null(env.FindPlugin("Missing.esp"));

        var versions = env.Versions(M(0x803));
        Assert.Equal(2, versions.Count);
        var winner = env.Winner(M(0x803))!.Value;
        Assert.Equal(versions[1], winner);
        var info = env.Info(winner);
        Assert.Equal(M(0x803), info.FormKey);
        Assert.Equal("REFR", info.Signature);
        Assert.Equal(1, info.PluginIndex);
        Assert.Equal("RockRef", info.EditorId);
        Assert.Null(env.Winner(M(0x999)));
        Assert.Empty(env.Versions(M(0x999)));

        Assert.Equal(M(0x820), env.Info(env.FindEditorId("vault")!.Value).FormKey);
        Assert.Null(env.FindEditorId("Vault", "STAT"));
        Assert.Single(env.WinnersOf("STAT"));
        Assert.Equal(new[] { M(0x810), M(0x830), M(0x831), M(0x820), M(0x821), M(0x800), M(0x801), M(0x802), M(0x803), M(0x804), M(0x805) },
                     env.PluginRecords(0).Select(r => env.Info(r).FormKey));
        var stat = env.Winner(M(0x810))!.Value;
        Assert.Equal("Rocks\\Rock01.nif", env.PrimaryModelPath(stat));
        Assert.Equal("Rocks\\Rock01.nif", env.Info(stat).ModelPath);
        Assert.NotNull(env.Info(stat).Bounds);
        Assert.Throws<RadicleException>(() => env.PluginRecords(5));
    }

    [Fact]
    public void WalksWorldsCellsAndReferences()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        var world = env.Worldspace(env.Winner(M(0x800))!.Value);
        Assert.Equal(-2048f, world.DefaultLandHeight);
        Assert.Equal(M(0x801), env.Info(env.WorldspaceTopCell(M(0x800))!.Value).FormKey);
        Assert.Equal(new[] { M(0x802) }, env.WorldspaceCells(M(0x800)).Select(r => env.Info(r).FormKey));
        Assert.Equal(new[] { M(0x820) }, env.InteriorCells().Select(r => env.Info(r).FormKey));
        var cell = env.Cell(env.Winner(M(0x802))!.Value);
        Assert.Equal((1, 2), cell.Grid);
        Assert.Equal(M(0x800), cell.Worldspace);

        var children = env.CellChildren(M(0x802));
        Assert.Equal(new[] { M(0x803), M(0x804), M(0x805) }, children.Select(c => env.Info(c.Record).FormKey));
        Assert.Equal(1, env.Info(children[0].Record).PluginIndex);
        Assert.All(children, c => Assert.False(c.Persistent));
        Assert.True(env.CellChildren(M(0x820)).Single().Persistent);
        var container = env.Container(children[1].Record);
        Assert.Equal(9, container.GroupType);
        Assert.Equal(M(0x802), container.Cell);
        Assert.Equal(M(0x805), env.Info(env.CellLandscape(M(0x802))!.Value).FormKey);
        Assert.Equal(1u, env.Landscape(env.CellLandscape(M(0x802))!.Value).Flags);

        var original = env.PlacedReference(env.Versions(M(0x803))[0]);
        Assert.Equal("REFR", original.Signature);
        Assert.Equal(M(0x810), original.Base);
        Assert.Equal(new Vector3(10, 20, 30), original.Position);
        Assert.Equal(2f, original.Scale);
        Assert.Equal(M(0x830), original.Owner);
        Assert.Equal(M(0x804), original.EnableParent);
        Assert.Equal((byte)1, original.EnableParentFlags);
        Assert.Equal(M(0x804), original.LinkedReferences.Single().Reference);
        Assert.Null(original.LinkedReferences.Single().Keyword);
        Assert.Equal(0.5f, original.ActivateParents.Single().Delay);
        Assert.Equal("note", original.Comments);
        Assert.Equal(new Vector3(99, 0, 0), env.PlacedReference(children[0].Record).Position);
        Assert.Throws<RadicleException>(() => env.PlacedReference(env.Winner(M(0x810))!.Value));
    }

    [Fact]
    public void ExposesEmittanceOnlyWhenXemiIsPresent()
    {
        using var directory = new TempDirectory();
        var path = directory.Write("Emit.esp", Build(0, Array.Empty<string>(),
            Top("REFR",
                new Rec("REFR", 0x800, new[] { ("NAME", U32(0x801)), ("XEMI", U32(0x802)), ("DATA", F32(0, 0, 0, 0, 0, 0)) }),
                new Rec("REFR", 0x803, new[] { ("NAME", U32(0x801)), ("DATA", F32(0, 0, 0, 0, 0, 0)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var withXemi = env.PlacedReference(env.Winner(new FormKey("Emit.esp", 0x800))!.Value);
        Assert.Equal(new FormKey("Emit.esp", 0x802), withXemi.Emittance);
        var withoutXemi = env.PlacedReference(env.Winner(new FormKey("Emit.esp", 0x803))!.Value);
        Assert.Null(withoutXemi.Emittance);
    }

    // Regression: the managed marker list must return the winning XMRK references of one worldspace, readable through PlacedReference.
    [Fact]
    public void WorldspaceMapMarkersReturnPlacedMarkersOfThatWorldOnly()
    {
        using var directory = new TempDirectory();
        Rec Marker(uint id, string name) => new("REFR", id, new[]
        {
            ("NAME", U32(0x890)), ("XMRK", Array.Empty<byte>()), ("FNAM", new byte[] { 3 }), ("FULL", Z(name)), ("TNAM", new byte[] { 12, 0 }),
        });
        Node Cell(uint id, int group, Rec reference) => new Grp(id, 6, new Node[] { new Grp(id, group, new Node[] { reference }) });
        var path = directory.Write("Markers.esm", Build(1, Array.Empty<string>(),
            Top("WRLD",
                new Rec("WRLD", 0x800, Array.Empty<(string, byte[])>()),
                new Grp(0x800, 1, new Node[]
                {
                    new Rec("CELL", 0x801, new[] { ("DATA", new byte[] { 2, 0 }) }),
                    Cell(0x801, 8, Marker(0x810, "Sanctuary")),
                    new Grp(0, 4, new Node[] { new Grp(0, 5, new Node[]
                    {
                        new Rec("CELL", 0x802, new[] { ("DATA", new byte[] { 2 }), ("XCLC", U32(1, 2, 0)) }),
                        Cell(0x802, 9, new Rec("REFR", 0x811, new[] { ("NAME", U32(0x890)) })),
                    }) }),
                }),
                new Rec("WRLD", 0x850, Array.Empty<(string, byte[])>()),
                new Grp(0x850, 1, new Node[]
                {
                    new Rec("CELL", 0x851, new[] { ("DATA", new byte[] { 2, 0 }) }),
                    Cell(0x851, 8, Marker(0x852, "Elsewhere")),
                }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var markers = env.WorldspaceMapMarkers(new FormKey("Markers.esm", 0x800));
        var only = Assert.Single(markers);
        Assert.Equal(new FormKey("Markers.esm", 0x810), env.Info(only).FormKey);
        var marker = env.PlacedReference(only).MapMarker!;
        Assert.Equal("Sanctuary", marker.NameText);
        Assert.Equal((byte)3, marker.Flags);
        Assert.Equal((byte)12, marker.Type);
        Assert.Empty(env.WorldspaceMapMarkers(new FormKey("Markers.esm", 0x999)));
    }

    // Regression: XRDS and XLIG must surface as stored values, and a short XLIG must not invent the later members.
    [Fact]
    public void ExposesStoredRadiusAndLightDataOnlyWhenTheSubrecordsArePresent()
    {
        using var directory = new TempDirectory();
        var path = directory.Write("Light.esp", Build(0, Array.Empty<string>(),
            Top("REFR",
                new Rec("REFR", 0x800, new[] { ("XRDS", F32(365.5f)), ("XLIG", F32(10, 2.5f, 30, 4.5f, 5.5f, 6.5f)) }),
                new Rec("REFR", 0x803, Array.Empty<(string, byte[])>()),
                new Rec("REFR", 0x804, new[] { ("XLIG", F32(90, 1, 2048, 0.5f)) }),
                new Rec("REFR", 0x805, new[] { ("XLIG", F32(90, 1, 2048, 0.5f, 10)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        PlacedReference Get(uint id) => env.PlacedReference(env.Winner(new FormKey("Light.esp", id))!.Value);

        var full = Get(0x800);
        Assert.Equal(365.5f, full.Radius);
        Assert.NotNull(full.LightData);
        Assert.Equal(10f, full.LightData!.Fov);
        Assert.Equal(2.5f, full.LightData.Fade);
        Assert.Equal(30f, full.LightData.EndDistanceCap);
        Assert.Equal(4.5f, full.LightData.ShadowDepthBias);
        Assert.Equal(5.5f, full.LightData.NearClip);
        Assert.Equal(6.5f, full.LightData.VolumetricIntensity);

        var absent = Get(0x803);
        Assert.Null(absent.Radius);
        Assert.Null(absent.LightData);

        var sixteen = Get(0x804);
        Assert.Null(sixteen.Radius);
        Assert.NotNull(sixteen.LightData);
        Assert.Null(sixteen.LightData!.NearClip);
        Assert.Null(sixteen.LightData.VolumetricIntensity);

        var twenty = Get(0x805);
        Assert.Equal(10f, twenty.LightData!.NearClip);
        Assert.Null(twenty.LightData.VolumetricIntensity);
    }

    [Fact]
    public void ExposesMultiBoundPrimitiveMarkerOnlyWhenXmbpIsPresent()
    {
        using var directory = new TempDirectory();
        var path = directory.Write("Xmbp.esp", Build(0, Array.Empty<string>(),
            Top("REFR",
                new Rec("REFR", 0x800, new[] { ("NAME", U32(0x900)), ("XMBP", Array.Empty<byte>()) }),
                new Rec("REFR", 0x801, new[] { ("NAME", U32(0x900)) }),
                new Rec("REFR", 0x802, new[] { ("NAME", U32(0x900)), ("XMBP", new byte[] { 1 }) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        PlacedReference Get(uint id) => env.PlacedReference(env.Winner(new FormKey("Xmbp.esp", id))!.Value);

        Assert.True(Get(0x800).MultiBoundPrimitive);
        Assert.False(Get(0x801).MultiBoundPrimitive);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => Get(0x802)).Status);
    }

    // Regression: a missing ADDN MODL must stay a null string and a missing LNAM a null key, not an empty value.
    [Fact]
    public void AddOnNodeKeepsMissingModelAndMissingLightNull()
    {
        using var directory = new TempDirectory();
        var path = directory.Write("AddOn.esp", Build(0, Array.Empty<string>(),
            Top("ADDN",
                new Rec("ADDN", 0x800, new[] { ("DATA", U32(283)), ("LNAM", U32(0x801)), ("MODL", Z("Lights\\FireAddOn.nif")), ("DNAM", U32(0x0002011B)) }),
                new Rec("ADDN", 0x802, new[] { ("DATA", U32(282)), ("MODL", Z("Lights\\Klaxon.nif")), ("DNAM", U32(0x00030000)) }),
                new Rec("ADDN", 0x803, new[] { ("DATA", U32(281)), ("LNAM", U32(0x801)), ("DNAM", U32(0x00040001)) }),
                new Rec("ADDN", 0x804, new[] { ("DATA", U32(280)), ("LNAM", U32(0x801)), ("MODL", Z("Lights\\LunchBox.nif")) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        AddOnNodeRecord Get(uint id) => env.AddOnNode(env.Winner(new FormKey("AddOn.esp", id))!.Value);

        var full = Get(0x800);
        Assert.Equal(283u, full.NodeIndex);
        Assert.Equal(new FormKey("AddOn.esp", 0x801), full.Light);
        Assert.Equal("Lights\\FireAddOn.nif", full.Model);
        Assert.Equal((ushort)283, full.MasterParticleCap);
        Assert.Equal((ushort)2, full.Flags);

        var withoutLight = Get(0x802);
        Assert.Null(withoutLight.Light);
        Assert.Equal("Lights\\Klaxon.nif", withoutLight.Model);
        Assert.Equal((ushort)0, withoutLight.MasterParticleCap);
        Assert.Equal((ushort)3, withoutLight.Flags);

        var withoutModel = Get(0x803);
        Assert.Null(withoutModel.Model);
        Assert.Equal(new FormKey("AddOn.esp", 0x801), withoutModel.Light);

        var withoutDnam = Get(0x804);
        Assert.Null(withoutDnam.MasterParticleCap);
        Assert.Null(withoutDnam.Flags);
    }

    [Fact]
    public void PrevisPatchCallsReturnJsonRefuseBadInputAndHonourCancellation()
    {
        using var directory = new TempDirectory();
        using var plugins = new TempDirectory();
        var master = plugins.Write("Cells.esm", Build(0x1, Array.Empty<string>(),
            Top("STAT", new Rec("STAT", 0x810, new[] { ("EDID", Z("Rock")), ("MODL", Z("Rocks\\Rock01.nif")) })),
            Top("CELL", new Grp(0, 2, new Node[] { new Grp(0, 3, new Node[]
            {
                new Rec("CELL", 0x820, new[] { ("DATA", new byte[] { 1 }) }),
                new Grp(0x820, 6, new Node[] { new Grp(0x820, 9, new Node[]
                {
                    new Rec("REFR", 0x821, new[] { ("NAME", U32(0x810)), ("DATA", F32(1, 1, 1, 0, 0, 0)) }),
                }) }),
            }) }))));
        var patchPath = plugins.Write("CellsPatch.esp", Build(0, new[] { "Cells.esm" }));
        using var env = RadicleEnvironment.Load(new[] { master, patchPath });
        using var patch = PluginFile.Read(patchPath);
        var vault = new FormKey("Cells.esm", 0x820);
        var options = JsonSerializer.Serialize(new { dataDir = directory.Path });
        using var cancel = new CancellationTokenSource();
        var stages = new List<string>();

        var reply = PrevisOps.Generate(env, patch, vault, options, (stage, _, _) => { stages.Add(stage); cancel.Cancel(); }, cancel.Token);

        Assert.True(JsonDocument.Parse(reply).RootElement.GetProperty("cancelled").GetBoolean());
        Assert.Equal(new[] { "plan" }, stages);
        Assert.Empty(Directory.EnumerateFileSystemEntries(directory.Path));
        Assert.Throws<InvalidOperationException>(() =>
            PrevisOps.Generate(env, patch, vault, options, (_, _, _) => throw new InvalidOperationException("host")));
        directory.Write("Meshes/Rocks/Rock01.nif", NifFixtures.StaticMeshNif());
        directory.Write("Meshes/PreCombined/Cells.esm/00000820_0A82376A_OC.NIF", NifFixtures.OcShellNif());
        var completedStages = new List<string>();
        var uncancelled = PrevisOps.Generate(env, patch, vault, options, (stage, _, _) => completedStages.Add(stage));
        using var uncancelledDoc = JsonDocument.Parse(uncancelled);
        Assert.False(uncancelledDoc.RootElement.TryGetProperty("cancelled", out var cancelled) && cancelled.GetBoolean());
        Assert.Contains("plan", completedStages);
        Assert.Contains("bake", completedStages);
        Assert.Contains("Rocks", PrevisOps.PlanJson(env, vault, "{\"plugin\":\"Cells.esm\",\"minInstances\":1}"));
        Assert.Contains("templates", PrevisOps.ResolveOcTemplate(vault, options));
        Assert.Throws<RadicleException>(() => PrevisOps.Stamp(env, patch, vault, "{}"));
        Assert.Contains("Stamped previs", PrevisOps.Stamp(env, patch, vault, "{\"pcmb\":1,\"visi\":2}"));
        Assert.Throws<RadicleException>(() => PrevisOps.Disable(env, patch, vault));
        Assert.Throws<RadicleException>(() => PrevisOps.BakeOc("{}"));
        Assert.Throws<RadicleException>(() => PrevisOps.WriteContainer("{}"));
    }

    [Fact]
    public void NativeHandleRefusesAfterDispose()
    {
        var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        Assert.NotEqual(IntPtr.Zero, env.NativeHandle);
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => env.NativeHandle);

        using var retained = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        using var runtime = new PapyrusRuntime();
        runtime.SetFormData(retained, _ => null);
        try
        {
            Assert.NotEqual(IntPtr.Zero, retained.NativeHandle);
            retained.Dispose();
            Assert.Throws<ObjectDisposedException>(() => retained.NativeHandle);
        }
        finally
        {
            runtime.SetFormData(null);
        }
    }
}

public class FomodAndPolicyTests
{
    [Fact]
    public void OfficialPolicyClassifiesPluginsAndArchives()
    {
        Assert.True(OfficialPolicy.IsOfficialPluginName("Fallout4.esm"));
        Assert.True(OfficialPolicy.IsOfficialMasterPluginName("DLCRobot.esm"));
        Assert.False(OfficialPolicy.IsOfficialMasterPluginName("MyMod.esp"));
        Assert.True(OfficialPolicy.IsCreationClubPluginName("ccBGSFO4001-PipBoy(Black).esl"));
        Assert.False(OfficialPolicy.IsCreationClubPluginName("MyMod.esl"));
        Assert.True(OfficialPolicy.IsOfficialArchiveName("Fallout4 - Main.ba2"));
        Assert.True(OfficialPolicy.IsCreationClubArchiveName("ccBGSFO4001-PipBoy(Black) - Main.ba2"));
        Assert.False(OfficialPolicy.IsCreationClubArchiveName("MyMod - Main.ba2"));

        var masters = OfficialPolicy.OfficialMasterPlugins(includeAe: false);
        Assert.Contains("Fallout4.esm", masters);
        var aeMasters = OfficialPolicy.OfficialMasterPlugins(includeAe: true);
        Assert.True(aeMasters.Count >= masters.Count);

        var stems = OfficialPolicy.OfficialArchiveStems(includeAe: false);
        Assert.Contains("fallout4", stems);
        var aeStems = OfficialPolicy.OfficialArchiveStems(includeAe: true);
        Assert.True(aeStems.Count >= stems.Count);
    }

    [Fact]
    public void FomodWrappersRoundTripFolderJson()
    {
        var tempRoot = Path.Combine(Path.GetTempPath(), "radicle-fomod-test-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(tempRoot);
        try
        {
            Directory.CreateDirectory(Path.Combine(tempRoot, "fomod"));
            File.WriteAllText(Path.Combine(tempRoot, "readme.txt"), "hello");
            const string documentJson = """{"info":{"name":"Sample Mod","author":"Tester","version":"1.0"},"module":{"moduleName":"Sample Mod","steps":[]}}""";

            var dryWrite = Fomod.WriteFolderJson(tempRoot, documentJson, dryRun: true);
            using (var dryDoc = JsonDocument.Parse(dryWrite))
            {
                Assert.True(dryDoc.RootElement.GetProperty("dryRun").GetBoolean());
                Assert.Contains("Sample Mod", dryDoc.RootElement.GetProperty("moduleXml").GetString());
            }

            var realWrite = Fomod.WriteFolderJson(tempRoot, documentJson, dryRun: false);
            using (var writeDoc = JsonDocument.Parse(realWrite))
            {
                Assert.False(writeDoc.RootElement.GetProperty("dryRun").GetBoolean());
            }

            var readJson = Fomod.ReadFolderJson(tempRoot);
            using (var readDoc = JsonDocument.Parse(readJson))
            {
                Assert.True(readDoc.RootElement.GetProperty("infoExists").GetBoolean());
                Assert.True(readDoc.RootElement.GetProperty("moduleExists").GetBoolean());
            }

            var validatedJson = Fomod.ValidateJson(tempRoot);
            using (var valDoc = JsonDocument.Parse(validatedJson))
            {
                Assert.Equal(0, valDoc.RootElement.GetProperty("counts").GetProperty("errors").GetInt32());
            }

            var listedJson = Fomod.ListDirectoryJson(tempRoot);
            using (var listDoc = JsonDocument.Parse(listedJson))
            {
                Assert.True(listDoc.RootElement.GetProperty("entries").GetArrayLength() >= 2);
            }
        }
        finally
        {
            if (Directory.Exists(tempRoot)) Directory.Delete(tempRoot, recursive: true);
        }
    }
}

public class GameIniTests
{
    [Fact]
    public void LaterFilesWinAndMissingKeysAreNull()
    {
        var directory = Directory.CreateTempSubdirectory("radicle-ini");
        try
        {
            File.WriteAllText(Path.Combine(directory.FullName, "Fallout4.ini"), "[Display]\niSize W=1280\nfGamma=1.0\n");
            File.WriteAllText(Path.Combine(directory.FullName, "Fallout4Custom.ini"), "[display]\nisize w=2560\n");

            using var settings = GameIni.Load(directory.FullName);

            Assert.Equal("2560", settings.Get("Display", "iSize W"));
            Assert.Equal("1.0", settings.Get("Display", "fGamma"));
            Assert.Null(settings.Get("Display", "iSize H"));
            Assert.Null(settings.Get("Audio", "fGamma"));
        }
        finally { directory.Delete(recursive: true); }
    }

    [Fact]
    public void DisposedSettingsRefuseReads()
    {
        var directory = Directory.CreateTempSubdirectory("radicle-ini");
        try
        {
            var settings = GameIni.Load(directory.FullName);
            settings.Dispose();

            Assert.Throws<ObjectDisposedException>(() => settings.Get("Display", "fGamma"));
        }
        finally { directory.Delete(recursive: true); }
    }
}

public class SchemaNamesTests
{
    [Fact]
    public void FlagRowsKeepTheirNamesAndSingleBitMasks()
    {
        var values = RecordFieldSchemaEx.Values("NPC_", "NPC_\\TemplateFlags");
        Assert.NotNull(values);
        Assert.Equal(13, values!.Count);
        Assert.Contains(new FieldSchemaValue("Traits", 1), values);
        Assert.Contains(new FieldSchemaValue("Factions", 4), values);
        Assert.Contains(new FieldSchemaValue("Keywords", 4096), values);
        Assert.Equal(4096L, RecordFieldSchemaEx.ValueOf("NPC_", "NPC_\\TemplateFlags", "keywords"));
        Assert.Equal("Factions", RecordFieldSchemaEx.NameOf("NPC_", "NPC_\\TemplateFlags", 4));
        Assert.Null(RecordFieldSchemaEx.ValueOf("NPC_", "NPC_\\TemplateFlags", "NoSuchFlag"));
        Assert.Null(RecordFieldSchemaEx.NameOf("NPC_", "NPC_\\TemplateFlags", 3));
    }

    [Fact]
    public void UnknownFieldIsNullAndAFieldWithoutNamesIsEmpty()
    {
        Assert.Null(RecordFieldSchemaEx.Values("NPC_", "NPC_\\NoSuchField"));
        Assert.Null(RecordFieldSchemaEx.ValueOf("NPC_", "NPC_\\NoSuchField", "Traits"));
        var plain = RecordFieldSchemaEx.Values("NPC_", "NPC_\\SpellCount");
        Assert.NotNull(plain);
        Assert.Empty(plain!);
    }

    [Fact]
    public void EveryNamedValueOfEveryFieldRoundTripsThroughTheLookups()
    {
        var checkedRows = 0;
        foreach (var entry in RecordFieldSchemaEx.For("NPC_").Where(e => e.Names.Count > 0))
        {
            var values = RecordFieldSchemaEx.Values("NPC_", entry.Path)!;
            Assert.Equal(entry.Names, values.Select(v => v.Name).ToArray());
            foreach (var value in values)
            {
                Assert.NotNull(RecordFieldSchemaEx.ValueOf("NPC_", entry.Path, value.Name));
                Assert.NotNull(RecordFieldSchemaEx.NameOf("NPC_", entry.Path, value.Value));
                ++checkedRows;
            }
        }
        Assert.True(checkedRows >= 13);
    }

    [Fact]
    public void RunOnRowsMatchTheEnumAndParseWithOrWithoutSpaces()
    {
        var rows = ConditionFunctions.RunOns();
        Assert.Equal(Enum.GetValues<ConditionRunOn>().Length, rows.Count);
        foreach (var row in rows)
        {
            Assert.True(Enum.IsDefined((ConditionRunOn)row.Value));
            Assert.Equal(row.Name.Replace(" ", string.Empty), ((ConditionRunOn)row.Value).ToString());
        }
        Assert.Equal(ConditionRunOn.Subject, (ConditionRunOn)rows[0].Value);
        Assert.Equal(ConditionRunOn.CombatTarget, ConditionFunctions.RunOn("Combat Target"));
        Assert.Equal(ConditionRunOn.MyKiller, ConditionFunctions.RunOn("mykiller"));
        Assert.Null(ConditionFunctions.RunOn("Nobody"));
        Assert.Equal(0u, (uint)ConditionRunOn.Subject);
        Assert.Equal(1u, (uint)ConditionRunOn.Target);
        Assert.Equal(2u, (uint)ConditionRunOn.Reference);
    }

    [Fact]
    public void ProcedureEnumFollowsTheNativeNameTable()
    {
        var names = PackageProcedures.Names;
        Assert.Equal(Enum.GetValues<PackageProcedure>().Length, names.Count);
        foreach (var procedure in Enum.GetValues<PackageProcedure>())
        {
            Assert.Equal(procedure.ToString(), names[(int)procedure]);
            Assert.Equal(procedure.ToString(), PackageProcedures.Name(procedure));
            Assert.Equal(procedure, PackageProcedures.Parse(procedure.ToString().ToUpperInvariant()));
        }
        Assert.Equal(PackageProcedure.Sandbox, PackageProcedures.Parse("sandbox"));
        Assert.Null(PackageProcedures.Parse("NoSuchProcedure"));
        Assert.Equal(IntPtr.Zero, RadicleNative.PackageProcedureName((uint)names.Count));
    }

    [Fact]
    public void EditorSchemasExposeFlagEnumStringAndJsonTables()
    {
        var replyFlags = EditorSchemas.FlagTable("dialogueReplyFlags");
        Assert.NotNull(replyFlags);
        Assert.Contains(replyFlags!, row => row.Bit == 0x0002u && row.Label == "Random" && row.ShortLabel == "Random" && row.Help == "dialogue-flag-random" && !row.Locked);
        Assert.Null(EditorSchemas.FlagTable("noSuchFlagTable"));

        var cellFlags = EditorSchemas.FlagTable("cellFlags");
        Assert.NotNull(cellFlags);
        Assert.Contains(cellFlags!, row => row.Bit == 1u && row.Label == "Interior" && row.Locked);

        var actionTypes = EditorSchemas.EnumTable("sceneActionTypes");
        Assert.NotNull(actionTypes);
        Assert.Contains(actionTypes!, row => row.Value == 0u && row.Label == "Dialogue");
        Assert.Null(EditorSchemas.EnumTable("noSuchEnumTable"));

        var aliasKinds = EditorSchemas.StringEnumTable("questAliasKinds");
        Assert.NotNull(aliasKinds);
        Assert.Equal(new[] { "reference", "location", "collection" }, aliasKinds!);
        Assert.Null(EditorSchemas.StringEnumTable("noSuchStringEnumTable"));

        var json = EditorSchemas.TablesJson();
        Assert.StartsWith("{", json);
        Assert.Contains("\"dialogueReplyFlags\"", json);
        Assert.Contains("\"questAliasKinds\"", json);

        Assert.Throws<ArgumentNullException>(() => EditorSchemas.FlagTable(null!));
        Assert.Throws<ArgumentNullException>(() => EditorSchemas.EnumTable(null!));
        Assert.Throws<ArgumentNullException>(() => EditorSchemas.StringEnumTable(null!));
    }
}

public class RecordFlagTableTests
{
    [Fact]
    public void IsMarkerIsBitTwentyThreeOnTheTablesThatHaveIt()
    {
        foreach (var signature in new[] { "ACTI", "DOOR", "FURN", "STAT" })
        {
            Assert.Equal(23, RecordFlagTable.For(signature).Single(f => f.Name == "Is Marker").Bit);
        }
        Assert.Equal("Headtrack Marker", RecordFlagTable.For("STAT").Single(f => f.Bit == 10).Name);
    }

    [Fact]
    public void OtherSignaturesGetOnlyTheCommonRows()
    {
        Assert.Equal(new[] { 5, 12 }, RecordFlagTable.For("BOOK").Select(f => f.Bit));
        Assert.Equal("Deleted", RecordFlagTable.For("BOOK").Single(f => f.Bit == 5).Name);
    }

    [Fact]
    public void EnableParentBitZeroIsTheOppositeFlag()
    {
        var rows = EnableParentFlagTable.Rows();
        Assert.Equal(new[] { 0, 1 }, rows.Select(f => f.Bit));
        Assert.Equal("Set Enable State to Opposite of Parent", rows[0].Name);
        Assert.Equal("Pop In", rows[1].Name);
    }

    [Fact]
    public void BadArgumentsAreRefused()
    {
        Assert.Throws<ArgumentNullException>(() => RecordFlagTable.For(null!));
        Assert.Throws<ArgumentException>(() => RecordFlagTable.For("ST\0AT"));
    }

    [Fact]
    public void RecordClassNamesFollowTheEnginesIdentifiersAndLeaveOmodUnnamed()
    {
        Assert.Equal("PlacedObject", Vocabulary.ClassName("REFR"));
        Assert.Equal("Holotape", Vocabulary.ClassName("NOTE"));
        Assert.Equal("Npc", Vocabulary.ClassName("NPC_"));
        Assert.Null(Vocabulary.ClassName("OMOD"));
        Assert.Null(Vocabulary.ClassName("XXXX"));
        Assert.Equal(new SignatureTraits(true, false), Vocabulary.Traits("OMOD"));
        Assert.Equal(new SignatureTraits(false, true), Vocabulary.Traits("PGRE"));
        Assert.Equal(new SignatureTraits(false, false), Vocabulary.Traits("REFR"));
    }

    [Fact]
    public void MarkerTypesAreIdentifiersNotXeditLabels()
    {
        Assert.Equal("DiamondCity", Vocabulary.Name(Native.VocabTable.MarkerType, 2));
        Assert.Equal("FactoryOrIndustrialSite", Vocabulary.Name(Native.VocabTable.MarkerType, 4));
        Assert.StartsWith("MechanistLair", Vocabulary.Name(Native.VocabTable.MarkerType, 65));
        Assert.Null(Vocabulary.Name(Native.VocabTable.MarkerType, 66));
        Assert.Equal("ParentActivateOnly", Vocabulary.Name(Native.VocabTable.ActivateParentFlags, 1));
        Assert.Null(Vocabulary.Name(Native.VocabTable.ActivateParentFlags, 0));
        Assert.Equal("Weight", Vocabulary.Name(Native.VocabTable.OmodWeaponProperty, 30));
        Assert.Equal("Weight", Vocabulary.Name(Native.VocabTable.OmodArmorProperty, 4));
        Assert.Null(Vocabulary.Name(Native.VocabTable.OmodArmorProperty, 8));
        Assert.Equal("ForcedInventory", Vocabulary.Name(Native.VocabTable.OmodNpcProperty, 1));
        Assert.Equal("Add", Vocabulary.Name(Native.VocabTable.OmodFunctionType, 4u << 8 | 2u));
    }

    [Fact]
    public void SignaturesMustBeFourAsciiCharacters()
    {
        Assert.Equal(0x52464552u, Vocabulary.Pack("REFR"));
        Assert.Throws<ArgumentException>(() => Vocabulary.Pack("REF"));
        Assert.Throws<ArgumentException>(() => Vocabulary.Pack("RE\u00C9R"));
        Assert.Throws<ArgumentNullException>(() => Vocabulary.Traits(null!));
    }
}

public class PlacedRefFlagTableTests
{
    [Fact]
    public void BitNineMeansADifferentFlagPerBaseType()
    {
        Assert.Equal("Hidden From Local Map", PlacedRefFlagTable.For("REFR", "STAT").Single(f => f.Bit == 9).Name);
        Assert.Equal("Motion Blur", PlacedRefFlagTable.For("REFR", "MSTT").Single(f => f.Bit == 9).Name);
        Assert.Equal("Casts Shadows", PlacedRefFlagTable.For("REFR", "LIGH").Single(f => f.Bit == 9).Name);
        Assert.DoesNotContain(PlacedRefFlagTable.For("REFR", "ZZZZ"), f => f.Bit == 9);
    }

    [Fact]
    public void PlacedNpcRowsIgnoreTheBaseAndMissingBaseIsTheDefaultTable()
    {
        Assert.Equal(new[] { 9, 10, 11, 13, 25, 29 }, PlacedRefFlagTable.For("ACHR", "NPC_").Select(f => f.Bit));
        Assert.Equal("Starts Unconscious", PlacedRefFlagTable.For("ACHR", null).Single(f => f.Bit == 13).Name);
        Assert.Equal(PlacedRefFlagTable.For("REFR", "ZZZZ"), PlacedRefFlagTable.For("REFR", null));
        Assert.Equal("Don't Havok Settle", PlacedRefFlagTable.For("REFR", "STAT").Single(f => f.Bit == 29).Name);
    }

    [Fact]
    public void BadArgumentsAreRefused()
    {
        Assert.Throws<ArgumentNullException>(() => PlacedRefFlagTable.For(null!, "STAT"));
        Assert.Throws<ArgumentException>(() => PlacedRefFlagTable.For("REF\0R", "STAT"));
    }
}

public class CellReadWrapperTests
{
    [Fact]
    public void WrappersReadCellAndWorldDataBack()
    {
        var mnam = U32(2, 3).Concat(new short[] { -3, 4, 5, -6 }.SelectMany(BitConverter.GetBytes)).ToArray();
        var colors = Enumerable.Range(0, 33 * 33 * 3).Select(i => (byte)i).ToArray();
        Rec Placed(uint id, params (string, byte[])[] extra) =>
            new("REFR", id, new (string, byte[])[] { ("NAME", U32(0x840)), ("DATA", F32(1, 2, 3, 0, 0, 0)) }.Concat(extra).ToArray());
        var cellGroup = new Grp(0x802, 6, new Node[]
        {
            new Grp(0x802, 8, new Node[] { new Rec("NAVM", 0x831, Array.Empty<(string, byte[])>()) }),
            new Grp(0x802, 9, new Node[]
            {
                new Rec("LAND", 0x812, new[] { ("DATA", U32(7)), ("VHGT", F32(2).Concat(new byte[33 * 33 + 3]).ToArray()), ("VCLR", colors) }),
                new Rec("NAVM", 0x832, Array.Empty<(string, byte[])>()),
                Placed(0x820, ("XESP", U32(0x821, 0))),
                Placed(0x821),
            }),
        });
        using var temp = new TempDirectory();
        var path = temp.Write("Read.esm", Build(1, Array.Empty<string>(),
            Top("STAT", new Rec("STAT", 0x840, Array.Empty<(string, byte[])>())),
            Top("REGN", new Rec("REGN", 0x860, new[] { ("EDID", Z("ReadRegion")), ("WNAM", U32(0x800)) })),
            Top("WRLD",
                new Rec("WRLD", 0x800, new[] { ("EDID", Z("ReadWorld")), ("MNAM", mnam) }),
                new Grp(0x800, 1, new Node[]
                {
                    new Grp(0, 4, new Node[] { new Grp(0, 5, new Node[] { new Rec("CELL", 0x802, new[] { ("XCLC", U32(0, 0)) }), cellGroup }) }),
                }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        FormKey Key(uint local) => new("Read.esm", local);
        Record Winner(uint local) => env.Winner(Key(local))!.Value;

        var terrain = env.WorldTerrain(Key(0x800), 0, 0, 0);
        var cell = Assert.Single(terrain.Cells);
        Assert.Equal(Key(0x802), cell.Cell);
        Assert.Equal(33 * 33, cell.Heights.Length);
        Assert.Equal(colors, cell.Colors);
        var paint = env.LandscapePaint(Winner(0x812));
        Assert.Equal(7u, paint.Flags);
        Assert.Equal(colors, paint.Colors);
        var extra = env.WorldspaceExtra(Winner(0x800));
        Assert.Equal((2, 3), extra.MapUsable);
        Assert.Equal(((short)-3, (short)4), extra.MapNorthWest);
        Assert.Equal(((short)5, (short)-6), extra.MapSouthEast);
        Assert.Null(extra.Music);
        Assert.Contains("enableParent", env.ReferenceRelationsJson(Key(0x820)));
        Assert.Contains("ReadRegion", env.RegionDecodeJson(Winner(0x860)));
        Assert.Contains("ReadRegion", env.WorldRegionsJson(Key(0x800)));
        Assert.Contains("cellFormKey", env.CellSkyJson(Key(0x802)));
        Assert.True(env.NavmeshPersistent(Key(0x802), Key(0x831)));
        Assert.False(env.NavmeshPersistent(Key(0x802), Key(0x832)));
        Assert.Null(env.NavmeshPersistent(Key(0x802), Key(0x820)));
    }
}
