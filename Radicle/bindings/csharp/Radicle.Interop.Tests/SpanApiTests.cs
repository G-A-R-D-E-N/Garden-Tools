using System;
using System.Linq;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public sealed class SpanApiTests : IClassFixture<WorldFixture>
{
    private readonly WorldFixture _world;

    public SpanApiTests(WorldFixture world) => _world = world;

    [Fact]
    public void WinnersAndResolveWinnersMatchSingleWinnerLookups()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        var idArray = new uint[] { 0x803u, 0x810u, 0x9999u, 0x805u };
        ReadOnlySpan<uint> ids = idArray;

        var batch = env.Winners("Master.esm", ids);
        Assert.Equal(4, batch.Length);
        Assert.NotNull(batch[0]);
        Assert.Equal(1, env.Info(batch[0]!.Value).PluginIndex);
        Assert.NotNull(batch[1]);
        Assert.Equal("STAT", env.Info(batch[1]!.Value).Signature);
        Assert.Null(batch[2]);
        Assert.NotNull(batch[3]);
        Assert.Equal("LAND", env.Info(batch[3]!.Value).Signature);

        var dest = new Record?[4];
        var found = env.ResolveWinners("Master.esm", ids, dest);
        Assert.Equal(3, found);
        Assert.Equal(batch, dest);
        Assert.Equal(0, env.ResolveWinners("Master.esm", ReadOnlySpan<uint>.Empty, dest));
        Assert.Throws<ArgumentException>(() => env.ResolveWinners("Master.esm", idArray, new Record?[2]));
        Assert.Throws<ArgumentNullException>(() => env.Winners(null!, idArray));
    }

    [Fact]
    public void LandMutationsAcceptReadOnlySpanBuffers()
    {
        using var temp = new TempDirectory();
        var landRecord = new Rec("LAND", 0x805, new[]
        {
            ("DATA", U32(1)),
            ("VNML", new byte[1089 * 3]),
            ("VHGT", F32(0).Concat(new byte[1089 + 3]).ToArray()),
            ("VCLR", new byte[1089 * 3]),
            ("BTXT", U32(0x810).Concat(new byte[] { 0, 0, 0xFF, 0xFF }).ToArray()),
        });
        var ltex = new Rec("LTEX", 0x810, new[] { ("EDID", Z("SpanTexture")) });
        var path = temp.Write("Land.esp", Build(0, Array.Empty<string>(), Top("LTEX", ltex), Top("LAND", landRecord)));
        using var plugin = PluginFile.Read(path);
        var land = new Radicle.Interop.FormKey("Land.esp", 0x805);
        var texture = new Radicle.Interop.FormKey("Land.esp", 0x810);

        var heights = new float[1089];
        heights[5] = 16.0f;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandHeights(land, heights.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandHeights(land, heights.AsSpan()));
        Assert.Equal(LandMutationStatus.SizeMismatch, plugin.SetLandHeights(land, heights.AsSpan(0, 1088)));

        var normals = new byte[1089 * 3];
        normals[2] = 127;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandNormals(land, normals.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandNormals(land, normals.AsSpan()));

        var colors = new byte[1089 * 3];
        colors[0] = 200;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandVertexColors(land, colors.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandVertexColors(land, colors.AsSpan()));

        var alpha = new float[289];
        alpha[17 * 2 + 5] = 1.0f;
        var layer = plugin.AddLandAlphaLayer(land, 1, texture, 3, alpha.AsSpan());
        Assert.Equal(LandMutationStatus.Updated, layer.Status);
    }

    [Fact]
    public void SetWeatherFogAcceptsReadOnlySpan()
    {
        using var temp = new TempDirectory();
        var wthr = new Rec("WTHR", 0x801, new[]
        {
            ("EDID", Z("SpanWeather")),
            ("NAM0", new byte[608]),
            ("FNAM", new byte[72]),
            ("DATA", new byte[20]),
        });
        var path = temp.Write("Weather.esp", Build(0, Array.Empty<string>(), Top("WTHR", wthr)));
        using var plugin = PluginFile.Read(path);

        Span<float> fog = stackalloc float[18];
        for (var i = 0; i < fog.Length; ++i) fog[i] = (i + 1) * 0.5f;
        var key = new Radicle.Interop.FormKey("Weather.esp", 0x801);
        Assert.True(plugin.SetWeatherFog(key, (ReadOnlySpan<float>)fog));
        Assert.True(plugin.SetWeatherFog(key, fog.ToArray()));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal(fog.ToArray(), env.Weather(env.Winner(key)!.Value).FogDistances);
    }

    [Fact]
    public void NativeArrayByteCountRejectsOverflowBeforeAllocation()
    {
        Assert.Equal(16, NativeStrings.ArrayByteCount<int>(4));
        Assert.Throws<OverflowException>(() => NativeStrings.ArrayByteCount<int>(int.MaxValue));
    }

    [Fact]
    public void LibraryImportCustomMarshallerRejectsEmbeddedNul()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });
        Assert.Throws<ArgumentException>(() => env.FindPlugin("Master\0.esm"));
    }
}
