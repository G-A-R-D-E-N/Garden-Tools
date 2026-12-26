using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

using Numerics = System.Numerics;

public enum HkbFootIkDriverKind
{
    DriverInfo = 0,
    Modifier = 1,
}

public enum HkbHandIkDriverKind
{
    DriverInfo = 0,
    Modifier = 1,
}

public enum HkbBsLookAtBoneRole
{
    Root = 0,
    Bone = 1,
    EyeBone = 2,
}

public sealed record HkbFootIkGains(float OnOffGain, float GroundAscendingGain, float GroundDescendingGain,
    float FootPlantedGain, float FootRaisedGain, float FootLockingGain, float WorldFromModelFeedbackGain,
    float ErrorUpDownBias, float AlignWorldFromModelGain, float HipOrientationGain, float MaxKneeAngleDifference,
    float AnkleOrientationGain);

public sealed record HkbFootIkDriver(int Object, HkbFootIkDriverKind Kind, string Name, bool Enable, HkbFootIkGains? Gains,
    float RaycastDistanceUp, float RaycastDistanceDown, float OriginalGroundHeightMs, float VerticalOffset,
    uint CollisionFilterInfo, float ForwardAlignFraction, float SidewaysAlignFraction, float SidewaysSampleWidth,
    bool LockFeetWhenPlanted, bool UseCharacterUpVector, bool IsQuadrupedNarrow, bool KeepSourceFootEndAboveGround,
    int AlignMode, int FirstLeg, int LegCount);

public sealed record HkbFootIkLeg(int Driver, Numerics.Vector4 KneeAxisLs, Numerics.Vector4 FootEndLs,
    float FootPlantedAnkleHeightMs, float FootRaisedAnkleHeightMs, float MaxAnkleHeightMs, float MinAnkleHeightMs,
    float MaxKneeAngleDegrees, float MinKneeAngleDegrees, float MaxAnkleAngleDegrees, int HipIndex, int HipSiblingIndex,
    int KneeIndex, int KneeSiblingIndex, int AnkleIndex);

public sealed record HkbFootIkControls(int Object, string Name, bool Enable, HkbFootIkGains Gains,
    Numerics.Vector4 ErrorOutTranslation, Numerics.Vector4 AlignWithGroundRotation, int FirstLeg, int LegCount);

public sealed record HkbFootIkControlLeg(int Controls, Numerics.Vector4 GroundPosition, float VerticalError,
    bool HitSomething, bool IsPlantedMs, bool Enabled);

public sealed record HkbLookAt(int Object, string Name, bool Enable, Numerics.Vector4 TargetWs,
    Numerics.Vector4 HeadForwardLs, Numerics.Vector4 NeckForwardLs, Numerics.Vector4 NeckRightLs,
    Numerics.Vector4 EyePositionHs, float NewTargetGain, float OnGain, float OffGain, float LimitAngleDegrees,
    float LimitAngleLeft, float LimitAngleRight, float LimitAngleUp, float LimitAngleDown, int HeadIndex, int NeckIndex,
    bool IsOn, bool IndividualLimitsOn, bool IsTargetInsideLimitCone);

public sealed record HkbBsLookAt(int Object, string Name, bool Enable, bool Additive, bool ClampAdditive,
    int TargetMode, int CharacterType, bool UseIndividualLimitAngles, float LimitAngleThresholdDegrees,
    bool ContinueLookOutsideOfLimit, float OnGain, float OffGain, float OnLeadIn, float OffLeadIn, bool UseBoneGains,
    float RefPoseBlendGain, Numerics.Vector4 TargetLocation, int FirstBone, int BoneCount);

public sealed record HkbBsLookAtBone(int Modifier, HkbBsLookAtBoneRole Role, int BoneIndex, Numerics.Vector4 FwdAxisLs,
    Numerics.Vector4 UpAxisLs, float LimitAngleDegrees, float LimitAngleLeft, float LimitAngleRight, float LimitAngleUp,
    float LimitAngleDown, float OnGain, float OffGain, float OnLeadIn, float OffLeadIn, bool Enabled);

public sealed record HkbHandIkDriver(int Object, HkbHandIkDriverKind Kind, string Name, bool Enable, int FadeInOutCurve,
    int FirstHand, int HandCount);

public sealed record HkbHandIkHand(int Driver, Numerics.Vector4 ElbowAxisLs, Numerics.Vector4 BackHandNormalLs,
    Numerics.Vector4 HandOffsetLs, Numerics.Vector4 HandOrientationOffsetLs, float MaxElbowAngleDegrees,
    float MinElbowAngleDegrees, int ShoulderIndex, int ShoulderSiblingIndex, int ElbowIndex, int ElbowSiblingIndex,
    int WristIndex, bool EnforceEndPosition, bool EnforceEndRotation, string LocalFrameName);

public sealed record HkbHandIkControls(int Object, string Name, bool Enable, int FirstHand, int HandCount);

public sealed record HkbHandIkControlHand(int Controls, Numerics.Vector4 TargetPosition, Numerics.Vector4 TargetRotation,
    Numerics.Vector4 TargetNormal, float TransformOnFraction, float NormalOnFraction, float FadeInDuration,
    float FadeOutDuration, float ExtrapolationTimeStep, float HandleChangeSpeed, int HandleChangeMode, bool FixUp,
    int HandIndex, bool Enable);

public sealed class HkbIkModel
{
    public required HkbFootIkDriver[] FootIkDrivers { get; init; }

    public required HkbFootIkLeg[] FootIkLegs { get; init; }

    public required HkbFootIkControls[] FootIkControls { get; init; }

    public required HkbFootIkControlLeg[] FootIkControlLegs { get; init; }

    public required HkbLookAt[] LookAtModifiers { get; init; }

    public required HkbBsLookAt[] BsLookAtModifiers { get; init; }

    public required HkbBsLookAtBone[] BsLookAtBones { get; init; }

    public required HkbHandIkDriver[] HandIkDrivers { get; init; }

    public required HkbHandIkHand[] HandIkHands { get; init; }

    public required HkbHandIkControls[] HandIkControls { get; init; }

    public required HkbHandIkControlHand[] HandIkControlHands { get; init; }

    public IEnumerable<HkbFootIkLeg> LegsOf(HkbFootIkDriver driver) =>
        FootIkLegs.Skip(driver.FirstLeg).Take(driver.LegCount);

    public IEnumerable<HkbFootIkControlLeg> LegsOf(HkbFootIkControls controls) =>
        FootIkControlLegs.Skip(controls.FirstLeg).Take(controls.LegCount);

    public IEnumerable<HkbBsLookAtBone> BonesOf(HkbBsLookAt modifier) =>
        BsLookAtBones.Skip(modifier.FirstBone).Take(modifier.BoneCount);

    public IEnumerable<HkbHandIkHand> HandsOf(HkbHandIkDriver driver) =>
        HandIkHands.Skip(driver.FirstHand).Take(driver.HandCount);

    public IEnumerable<HkbHandIkControlHand> HandsOf(HkbHandIkControls controls) =>
        HandIkControlHands.Skip(controls.FirstHand).Take(controls.HandCount);

    public static unsafe HkbIkModel? FromBytes(ReadOnlySpan<byte> packfile)
    {
        if (packfile.IsEmpty) throw new ArgumentException("an HKX packfile needs at least a header", nameof(packfile));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = packfile)
        {
            Call.Check(RadicleNative.HkxRead(pointer, (nuint)packfile.Length, &handle));
        }
        try
        {
            return HkbIkReader.Read(handle);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }
}

public sealed record HkxClipPose(HkxPlainPose[] Bones, float Duration, int FrameCount);

public enum HkxSkeletonMatch
{
    Unverified = 0,
    Match = 1,
    Mismatch = 2,
}

public sealed record HkxBoneMotionSample(float Time, Numerics.Vector3 Translation, Numerics.Vector3 Delta);

public sealed record HkxBoneMotion(
    int Bone, int Track, int FrameCount, float Duration, float FrameDuration, Numerics.Vector3 Total, float Distance,
    float YawDegrees, Numerics.Vector3 Velocity, bool Loops, float LoopGap, HkxBoneMotionSample[] Samples);

// Invariant: Origin and At are x y z and yaw radians; every pose and summary value is zero when Previewable is false.
public sealed record HkxMotionSummary(
    HkxMotionKind Kind, bool Previewable, float Duration, Numerics.Vector3 Up, Numerics.Vector3 Forward, int SampleCount,
    Numerics.Vector4 Origin, Numerics.Vector4 At, Numerics.Vector3 NetTranslation, float NetTurnRadians,
    float MeanPlanarSpeed, float MeanTurnRate);

public static partial class HkxPlain
{
    public static unsafe HkxClipPose PoseAt(ReadOnlySpan<byte> skeletonFile, ReadOnlySpan<byte> clipFile, float time,
        bool modelSpace = false)
    {
        var skeleton = Open(skeletonFile);
        try
        {
            var clip = Open(clipFile);
            try
            {
                float* values = null;
                nuint count = 0;
                HkxClipPoseInfo info;
                Call.Check(RadicleNative.HkxClipPoseAt(skeleton, clip, time, modelSpace ? 1 : 0, &values, &count, &info));
                return new HkxClipPose(Poses(Call.TakeFloats(values, count)), info.Duration, checked((int)info.FrameCount));
            }
            finally
            {
                RadicleNative.HkxDestroy(clip);
            }
        }
        finally
        {
            RadicleNative.HkxDestroy(skeleton);
        }
    }

    public static unsafe HkxSkeletonMatch SkeletonMatch(ReadOnlySpan<byte> skeletonFile, ReadOnlySpan<byte> clipFile)
    {
        var skeleton = Open(skeletonFile);
        try
        {
            var clip = Open(clipFile);
            try
            {
                int match = 0;
                Call.Check(RadicleNative.HkxClipSkeletonMatch(skeleton, clip, &match));
                return (HkxSkeletonMatch)match;
            }
            finally
            {
                RadicleNative.HkxDestroy(clip);
            }
        }
        finally
        {
            RadicleNative.HkxDestroy(skeleton);
        }
    }

    public static unsafe HkxBoneMotion? BoneMotion(ReadOnlySpan<byte> skeletonFile, ReadOnlySpan<byte> clipFile, int bone,
        int sampleLimit)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(sampleLimit);
        var skeleton = Open(skeletonFile);
        try
        {
            var clip = Open(clipFile);
            try
            {
                HkxBoneMotionInfo info;
                float* values = null;
                nuint count = 0;
                if (!Call.Found(RadicleNative.HkxBoneMotionRead(skeleton, clip, bone, (nuint)sampleLimit, &info, &values, &count)))
                {
                    return null;
                }
                var floats = Call.TakeFloats(values, count);
                var samples = new HkxBoneMotionSample[floats.Length / 7];
                for (var index = 0; index < samples.Length; ++index)
                {
                    var at = index * 7;
                    samples[index] = new HkxBoneMotionSample(floats[at],
                        new Numerics.Vector3(floats[at + 1], floats[at + 2], floats[at + 3]),
                        new Numerics.Vector3(floats[at + 4], floats[at + 5], floats[at + 6]));
                }
                return new HkxBoneMotion(info.Bone, checked((int)info.Track), checked((int)info.FrameCount), info.Duration,
                    info.FrameDuration, new Numerics.Vector3(info.Total[0], info.Total[1], info.Total[2]), info.Distance,
                    info.YawDegrees, new Numerics.Vector3(info.Velocity[0], info.Velocity[1], info.Velocity[2]),
                    info.Loops != 0, info.LoopGap, samples);
            }
            finally
            {
                RadicleNative.HkxDestroy(clip);
            }
        }
        finally
        {
            RadicleNative.HkxDestroy(skeleton);
        }
    }

    public static unsafe HkxMotionSummary MotionAt(ReadOnlySpan<byte> file, float time, bool loop = false)
    {
        var handle = Open(file);
        try
        {
            HkxMotionQueryInfo info;
            Call.Check(RadicleNative.HkxMotionQuery(handle, time, loop ? 1 : 0, &info));
            return new HkxMotionSummary((HkxMotionKind)info.Kind, info.Previewable != 0, info.Duration,
                new Numerics.Vector3(info.Up[0], info.Up[1], info.Up[2]),
                new Numerics.Vector3(info.Forward[0], info.Forward[1], info.Forward[2]),
                checked((int)info.SampleCount),
                new Numerics.Vector4(info.Origin[0], info.Origin[1], info.Origin[2], info.Origin[3]),
                new Numerics.Vector4(info.At[0], info.At[1], info.At[2], info.At[3]),
                new Numerics.Vector3(info.NetTranslation[0], info.NetTranslation[1], info.NetTranslation[2]),
                info.NetTurnRadians, info.MeanPlanarSpeed, info.MeanTurnRate);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }

    public static unsafe Numerics.Vector4[] MotionPath(ReadOnlySpan<byte> file, int maxPoints)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(maxPoints);
        var handle = Open(file);
        try
        {
            float* values = null;
            nuint count = 0;
            Call.Check(RadicleNative.HkxMotionPathPoints(handle, (nuint)maxPoints, &values, &count));
            return Call.Reinterpret<Numerics.Vector4>(Call.TakeFloats(values, count));
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }

    public static unsafe Numerics.Vector4[] MotionSecondMarks(ReadOnlySpan<byte> file)
    {
        var handle = Open(file);
        try
        {
            float* values = null;
            nuint count = 0;
            Call.Check(RadicleNative.HkxMotionSecondMarks(handle, &values, &count));
            return Call.Reinterpret<Numerics.Vector4>(Call.TakeFloats(values, count));
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }
}

internal static unsafe class HkbIkReader
{
    private delegate Status TextReader(IntPtr hkx, nuint index, byte** bytes, nuint* size);

    private static string Text(IntPtr handle, int index, TextReader read)
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(read(handle, (nuint)index, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    private static T[] Table<T>(nuint count, Func<int, T> read)
    {
        var rows = new T[checked((int)count)];
        for (var index = 0; index < rows.Length; ++index) rows[index] = read(index);
        return rows;
    }

    private static Numerics.Vector4 Vec(float* values) => new(values[0], values[1], values[2], values[3]);

    private static HkbFootIkGains Gains(HkxFootIkGains g) =>
        new(g.OnOffGain, g.GroundAscendingGain, g.GroundDescendingGain, g.FootPlantedGain, g.FootRaisedGain,
            g.FootLockingGain, g.WorldFromModelFeedbackGain, g.ErrorUpDownBias, g.AlignWorldFromModelGain,
            g.HipOrientationGain, g.MaxKneeAngleDifference, g.AnkleOrientationGain);

    public static HkbIkModel? Read(IntPtr handle)
    {
        HkxIkSummary summary;
        if (!Call.Found(RadicleNative.HkxIkReadSummary(handle, &summary))) return null;
        return new HkbIkModel {
            FootIkDrivers = Table(summary.FootIkDriverCount, index => ReadFootDriver(handle, index)),
            FootIkLegs = Table(summary.FootIkLegCount, index => ReadFootLeg(handle, index)),
            FootIkControls = Table(summary.FootIkControlsCount, index => ReadFootControls(handle, index)),
            FootIkControlLegs = Table(summary.FootIkControlLegCount, index => ReadFootControlLeg(handle, index)),
            LookAtModifiers = Table(summary.LookAtCount, index => ReadLookAt(handle, index)),
            BsLookAtModifiers = Table(summary.BsLookAtCount, index => ReadBsLookAt(handle, index)),
            BsLookAtBones = Table(summary.BsLookAtBoneCount, index => ReadBsLookAtBone(handle, index)),
            HandIkDrivers = Table(summary.HandIkDriverCount, index => ReadHandDriver(handle, index)),
            HandIkHands = Table(summary.HandIkHandCount, index => ReadHandIkHand(handle, index)),
            HandIkControls = Table(summary.HandIkControlsCount, index => ReadHandControls(handle, index)),
            HandIkControlHands = Table(summary.HandIkControlHandCount, index => ReadHandControlHand(handle, index)),
        };
    }

    private static HkbFootIkDriver ReadFootDriver(IntPtr handle, int index)
    {
        HkxFootIkDriverInfo info;
        Call.Check(RadicleNative.HkxFootIkDriverRead(handle, (nuint)index, &info));
        return new HkbFootIkDriver(checked((int)info.Object), (HkbFootIkDriverKind)info.Kind,
            Text(handle, index, RadicleNative.HkxFootIkDriverName), info.Enable != 0,
            info.HasGains != 0 ? Gains(info.Gains) : null, info.RaycastDistanceUp, info.RaycastDistanceDown,
            info.OriginalGroundHeightMs, info.VerticalOffset, info.CollisionFilterInfo, info.ForwardAlignFraction,
            info.SidewaysAlignFraction, info.SidewaysSampleWidth, info.LockFeetWhenPlanted != 0,
            info.UseCharacterUpVector != 0, info.IsQuadrupedNarrow != 0, info.KeepSourceFootEndAboveGround != 0,
            info.AlignMode, checked((int)info.FirstLeg), checked((int)info.LegCount));
    }

    private static HkbFootIkLeg ReadFootLeg(IntPtr handle, int index)
    {
        HkxFootIkLegInfo info;
        Call.Check(RadicleNative.HkxFootIkLegRead(handle, (nuint)index, &info));
        return new HkbFootIkLeg(checked((int)info.Driver), Vec(info.KneeAxisLs), Vec(info.FootEndLs),
            info.FootPlantedAnkleHeightMs, info.FootRaisedAnkleHeightMs, info.MaxAnkleHeightMs, info.MinAnkleHeightMs,
            info.MaxKneeAngleDegrees, info.MinKneeAngleDegrees, info.MaxAnkleAngleDegrees, info.HipIndex,
            info.HipSiblingIndex, info.KneeIndex, info.KneeSiblingIndex, info.AnkleIndex);
    }

    private static HkbFootIkControls ReadFootControls(IntPtr handle, int index)
    {
        HkxFootIkControlsInfo info;
        Call.Check(RadicleNative.HkxFootIkControlsRead(handle, (nuint)index, &info));
        return new HkbFootIkControls(checked((int)info.Object), Text(handle, index, RadicleNative.HkxFootIkControlsName),
            info.Enable != 0, Gains(info.Gains), Vec(info.ErrorOutTranslation), Vec(info.AlignWithGroundRotation),
            checked((int)info.FirstLeg), checked((int)info.LegCount));
    }

    private static HkbFootIkControlLeg ReadFootControlLeg(IntPtr handle, int index)
    {
        HkxFootIkControlLegInfo info;
        Call.Check(RadicleNative.HkxFootIkControlLegRead(handle, (nuint)index, &info));
        return new HkbFootIkControlLeg(checked((int)info.Controls), Vec(info.GroundPosition), info.VerticalError,
            info.HitSomething != 0, info.IsPlantedMs != 0, info.Enabled != 0);
    }

    private static HkbLookAt ReadLookAt(IntPtr handle, int index)
    {
        HkxLookAtInfo info;
        Call.Check(RadicleNative.HkxLookAtRead(handle, (nuint)index, &info));
        return new HkbLookAt(checked((int)info.Object), Text(handle, index, RadicleNative.HkxLookAtName),
            info.Enable != 0, Vec(info.TargetWs), Vec(info.HeadForwardLs), Vec(info.NeckForwardLs),
            Vec(info.NeckRightLs), Vec(info.EyePositionHs), info.NewTargetGain, info.OnGain, info.OffGain,
            info.LimitAngleDegrees, info.LimitAngleLeft, info.LimitAngleRight, info.LimitAngleUp, info.LimitAngleDown,
            info.HeadIndex, info.NeckIndex, info.IsOn != 0, info.IndividualLimitsOn != 0,
            info.IsTargetInsideLimitCone != 0);
    }

    private static HkbBsLookAt ReadBsLookAt(IntPtr handle, int index)
    {
        HkxBsLookAtInfo info;
        Call.Check(RadicleNative.HkxBsLookAtRead(handle, (nuint)index, &info));
        return new HkbBsLookAt(checked((int)info.Object), Text(handle, index, RadicleNative.HkxBsLookAtName),
            info.Enable != 0, info.Additive != 0, info.ClampAdditive != 0, info.TargetMode, info.CharacterType,
            info.UseIndividualLimitAngles != 0, info.LimitAngleThresholdDegrees, info.ContinueLookOutsideOfLimit != 0,
            info.OnGain, info.OffGain, info.OnLeadIn, info.OffLeadIn, info.UseBoneGains != 0, info.RefPoseBlendGain,
            Vec(info.TargetLocation), checked((int)info.FirstBone), checked((int)info.BoneCount));
    }

    private static HkbBsLookAtBone ReadBsLookAtBone(IntPtr handle, int index)
    {
        HkxBsLookAtBoneInfo info;
        Call.Check(RadicleNative.HkxBsLookAtBoneRead(handle, (nuint)index, &info));
        return new HkbBsLookAtBone(checked((int)info.Modifier), (HkbBsLookAtBoneRole)info.Role, info.BoneIndex,
            Vec(info.FwdAxisLs), Vec(info.UpAxisLs), info.LimitAngleDegrees, info.LimitAngleLeft, info.LimitAngleRight,
            info.LimitAngleUp, info.LimitAngleDown, info.OnGain, info.OffGain, info.OnLeadIn, info.OffLeadIn,
            info.Enabled != 0);
    }

    private static HkbHandIkDriver ReadHandDriver(IntPtr handle, int index)
    {
        HkxHandIkDriverInfo info;
        Call.Check(RadicleNative.HkxHandIkDriverRead(handle, (nuint)index, &info));
        return new HkbHandIkDriver(checked((int)info.Object), (HkbHandIkDriverKind)info.Kind,
            Text(handle, index, RadicleNative.HkxHandIkDriverName), info.Enable != 0, info.FadeInOutCurve,
            checked((int)info.FirstHand), checked((int)info.HandCount));
    }

    private static HkbHandIkHand ReadHandIkHand(IntPtr handle, int index)
    {
        HkxHandIkHandInfo info;
        Call.Check(RadicleNative.HkxHandIkHandRead(handle, (nuint)index, &info));
        return new HkbHandIkHand(checked((int)info.Driver), Vec(info.ElbowAxisLs), Vec(info.BackHandNormalLs),
            Vec(info.HandOffsetLs), Vec(info.HandOrientationOffsetLs), info.MaxElbowAngleDegrees,
            info.MinElbowAngleDegrees, info.ShoulderIndex, info.ShoulderSiblingIndex, info.ElbowIndex,
            info.ElbowSiblingIndex, info.WristIndex, info.EnforceEndPosition != 0, info.EnforceEndRotation != 0,
            Text(handle, index, RadicleNative.HkxHandIkHandLocalFrameName));
    }

    private static HkbHandIkControls ReadHandControls(IntPtr handle, int index)
    {
        HkxHandIkControlsInfo info;
        Call.Check(RadicleNative.HkxHandIkControlsRead(handle, (nuint)index, &info));
        return new HkbHandIkControls(checked((int)info.Object), Text(handle, index, RadicleNative.HkxHandIkControlsName),
            info.Enable != 0, checked((int)info.FirstHand), checked((int)info.HandCount));
    }

    private static HkbHandIkControlHand ReadHandControlHand(IntPtr handle, int index)
    {
        HkxHandIkControlHandInfo info;
        Call.Check(RadicleNative.HkxHandIkControlHandRead(handle, (nuint)index, &info));
        return new HkbHandIkControlHand(checked((int)info.Controls), Vec(info.TargetPosition), Vec(info.TargetRotation),
            Vec(info.TargetNormal), info.TransformOnFraction, info.NormalOnFraction, info.FadeInDuration,
            info.FadeOutDuration, info.ExtrapolationTimeStep, info.HandleChangeSpeed, info.HandleChangeMode,
            info.FixUp != 0, info.HandIndex, info.Enable != 0);
    }
}
