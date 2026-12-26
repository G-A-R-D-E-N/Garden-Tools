using System;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class LodOptionsTests
{
    [Fact]
    public void DefaultsReturnsExpectedLodOptions()
    {
        var defaults = LodOptionsInterop.Defaults();
        Assert.Equal(4096, defaults.AtlasWidth);
        Assert.Equal(4096, defaults.AtlasHeight);
        Assert.Equal(512, defaults.MaxTextureSize);
        Assert.Equal(128, defaults.DefaultAlphaThreshold);
        Assert.True(defaults.UvRange > 0f);
    }

    [Fact]
    public void SetOptionsRejectsZeroHandle()
    {
        var defaults = LodOptionsInterop.Defaults();
        Assert.Throws<ArgumentException>(() => LodOptionsInterop.SetOptions(IntPtr.Zero, defaults));
    }
}
