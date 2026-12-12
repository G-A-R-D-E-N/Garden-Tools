using System;
using Xunit;

namespace Radicle.Interop.Tests;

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
