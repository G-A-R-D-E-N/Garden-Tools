using System;
using System.IO;
using System.Linq;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class HkbIkModelTests
{
    private static byte[] Fixture(string underActors)
    {
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir != null; dir = dir.Parent)
        {
            var file = Path.Combine(dir.FullName, "Radicle", "tests", "fixtures", "hkx", "Meshes", "Actors", underActors);
            if (File.Exists(file)) return File.ReadAllBytes(file);
        }

        throw new FileNotFoundException("Missing committed HKX fixture " + underActors);
    }

    private static void AssertSlicesAndBackReferencesAgree(HkbIkModel model)
    {
        for (var index = 0; index < model.FootIkDrivers.Length; ++index)
        {
            var driver = model.FootIkDrivers[index];
            Assert.InRange(driver.FirstLeg + driver.LegCount, 0, model.FootIkLegs.Length);
            Assert.Equal(driver.LegCount, model.LegsOf(driver).Count());
            Assert.All(model.LegsOf(driver), leg => Assert.Equal(index, leg.Driver));
        }

        for (var index = 0; index < model.FootIkControls.Length; ++index)
        {
            var controls = model.FootIkControls[index];
            Assert.InRange(controls.FirstLeg + controls.LegCount, 0, model.FootIkControlLegs.Length);
            Assert.Equal(controls.LegCount, model.LegsOf(controls).Count());
            Assert.All(model.LegsOf(controls), leg => Assert.Equal(index, leg.Controls));
        }

        for (var index = 0; index < model.BsLookAtModifiers.Length; ++index)
        {
            var modifier = model.BsLookAtModifiers[index];
            Assert.InRange(modifier.FirstBone + modifier.BoneCount, 0, model.BsLookAtBones.Length);
            Assert.Equal(modifier.BoneCount, model.BonesOf(modifier).Count());
            Assert.All(model.BonesOf(modifier), bone => Assert.Equal(index, bone.Modifier));
        }

        Assert.All(model.BsLookAtBones, bone => Assert.True(Enum.IsDefined(bone.Role)));

        for (var index = 0; index < model.HandIkDrivers.Length; ++index)
        {
            var driver = model.HandIkDrivers[index];
            Assert.InRange(driver.FirstHand + driver.HandCount, 0, model.HandIkHands.Length);
            Assert.Equal(driver.HandCount, model.HandsOf(driver).Count());
            Assert.All(model.HandsOf(driver), hand => Assert.Equal(index, hand.Driver));
        }

        for (var index = 0; index < model.HandIkControls.Length; ++index)
        {
            var controls = model.HandIkControls[index];
            Assert.InRange(controls.FirstHand + controls.HandCount, 0, model.HandIkControlHands.Length);
            Assert.Equal(controls.HandCount, model.HandsOf(controls).Count());
            Assert.All(model.HandsOf(controls), hand => Assert.Equal(index, hand.Controls));
        }

        Assert.All(model.FootIkDrivers, driver => Assert.True(Enum.IsDefined(driver.Kind)));
        Assert.All(model.HandIkDrivers, driver => Assert.True(Enum.IsDefined(driver.Kind)));
    }

    [Fact]
    public void EmptyBytesAreRefusedBeforeCallingNative()
    {
        Assert.Throws<ArgumentException>(() => HkbIkModel.FromBytes(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void BytesThatAreNotAPackfileSurfaceAsAParseError()
    {
        var error = Assert.Throws<RadicleException>(() => HkbIkModel.FromBytes(new byte[64]));
        Assert.Equal(Status.ParseError, error.Status);
    }

    [Fact]
    public void AGraphWithoutIkClassesHasNoIkModel()
    {
        Assert.Null(HkbIkModel.FromBytes(Fixture("Character/Behaviors/Locomotion_8wayBlend.hkx")));
    }

    [Fact]
    public void ARootBehaviorExposesItsLookAtAndFootIkControlTables()
    {
        var model = HkbIkModel.FromBytes(Fixture("Character/Behaviors/RaiderRootBehavior.hkx"))!;
        Assert.NotNull(model);
        Assert.NotEmpty(model.BsLookAtModifiers);
        Assert.NotEmpty(model.FootIkControls);
        AssertSlicesAndBackReferencesAgree(model);
    }

    [Fact]
    public void AWeaponBehaviorExposesItsHandIkControlTables()
    {
        var model = HkbIkModel.FromBytes(Fixture("Character/Behaviors/WeaponBehavior.hkx"))!;
        Assert.NotNull(model);
        Assert.NotEmpty(model.HandIkControls);
        AssertSlicesAndBackReferencesAgree(model);
    }

    [Fact]
    public unsafe void EveryIkReaderRefusesANullHandle()
    {
        HkxIkSummary summary;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxIkReadSummary(IntPtr.Zero, &summary));
        HkxFootIkDriverInfo footDriver;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkDriverRead(IntPtr.Zero, 0, &footDriver));
        HkxFootIkLegInfo footLeg;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkLegRead(IntPtr.Zero, 0, &footLeg));
        HkxFootIkControlsInfo footControls;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlsRead(IntPtr.Zero, 0, &footControls));
        HkxFootIkControlLegInfo footControlLeg;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlLegRead(IntPtr.Zero, 0, &footControlLeg));
        HkxLookAtInfo lookAt;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtRead(IntPtr.Zero, 0, &lookAt));
        HkxBsLookAtInfo bsLookAt;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtRead(IntPtr.Zero, 0, &bsLookAt));
        HkxBsLookAtBoneInfo bsBone;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtBoneRead(IntPtr.Zero, 0, &bsBone));
        HkxHandIkDriverInfo handDriver;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkDriverRead(IntPtr.Zero, 0, &handDriver));
        HkxHandIkHandInfo hand;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkHandRead(IntPtr.Zero, 0, &hand));
        HkxHandIkControlsInfo handControls;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlsRead(IntPtr.Zero, 0, &handControls));
        HkxHandIkControlHandInfo controlHand;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlHandRead(IntPtr.Zero, 0, &controlHand));

        byte* bytes = null;
        nuint size = 0;
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkDriverName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkControlsName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkDriverName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkHandLocalFrameName(IntPtr.Zero, 0, &bytes, &size));
        Assert.Equal(Status.InvalidArgument, RadicleNative.HkxHandIkControlsName(IntPtr.Zero, 0, &bytes, &size));
        Assert.True(bytes == null);
    }

    [Fact]
    public unsafe void AnIndexPastTheEndOfATableIsAnInvalidArgumentNotACrash()
    {
        var packfile = Fixture("Character/Behaviors/RaiderRootBehavior.hkx");
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = packfile)
        {
            Assert.Equal(Status.Ok, RadicleNative.HkxRead(pointer, (nuint)packfile.Length, &handle));
        }

        try
        {
            HkxIkSummary summary;
            Assert.Equal(Status.Ok, RadicleNative.HkxIkReadSummary(handle, &summary));
            HkxFootIkLegInfo leg;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxFootIkLegRead(handle, summary.FootIkLegCount, &leg));
            HkxBsLookAtBoneInfo bone;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxBsLookAtBoneRead(handle, summary.BsLookAtBoneCount, &bone));
            byte* bytes = null;
            nuint size = 0;
            Assert.Equal(Status.InvalidArgument, RadicleNative.HkxLookAtName(handle, summary.LookAtCount, &bytes, &size));
            Assert.True(bytes == null);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }
}
