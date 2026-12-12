using System;
using System.Linq;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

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
