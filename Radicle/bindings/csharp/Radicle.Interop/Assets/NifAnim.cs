using System;
using System.Collections.Generic;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed class NifAnimControlled
{
    public required string NodeName { get; init; }
    public required string ControllerType { get; init; }
    public required string InterpolatorId { get; init; }
    public required int InterpolatorRef { get; init; }
    public required int ControllerRef { get; init; }
    public required byte Priority { get; init; }
    /// <summary>Invariant: the shader variable a shader property controller drives (effect shader: 0 emissive multiple, 5 alpha), -1 for any other controller.</summary>
    public int ControlledVariable { get; init; } = -1;
}

public sealed class NifAnimSequenceInfo
{
    public required int Block { get; init; }
    public required string Name { get; init; }
    public required float Weight { get; init; }
    public required int TextKeysRef { get; init; }
    public required uint Cycle { get; init; }
    public required float Frequency { get; init; }
    public required float StartTime { get; init; }
    public required float StopTime { get; init; }
    public required int ManagerRef { get; init; }
    public required string AccumRoot { get; init; }
    public required NifAnimControlled[] Controlled { get; init; }
}

public sealed class NifAnimTextKeyInfo
{
    public required float Time { get; init; }
    public required string Text { get; init; }
}

public sealed class NifAnimGraphInfo
{
    public required int Block { get; init; }
    public required string GraphFile { get; init; }
    public required bool ControlsBaseSkeleton { get; init; }
}

public sealed class NifAnimPoseInfo
{
    public required string NodeName { get; init; }
    public required System.Numerics.Vector3 Translation { get; init; }
    public required System.Numerics.Vector4 Rotation { get; init; }
    public required float Scale { get; init; }
}

public sealed class NifAnimManagerInfo
{
    public required int Block { get; init; }
    public required int Cumulative { get; init; }
    public required int[] SequenceBlocks { get; init; }
}

public sealed class NifAnimValueKeyFrame
{
    public required float Time { get; init; }
    public required System.Numerics.Vector3 Value { get; init; }
    public required System.Numerics.Vector3 Forward { get; init; }
    public required System.Numerics.Vector3 Backward { get; init; }
    public required System.Numerics.Vector3 Tbc { get; init; }
}

public sealed class NifAnimValueKeys
{
    public required int Components { get; init; }
    public required uint Interpolation { get; init; }
    public required int DataRef { get; init; }
    public required System.Numerics.Vector3 Pose { get; init; }
    public required NifAnimValueKeyFrame[] Keys { get; init; }
}

public sealed class NifAnimFile : IDisposable
{
    private readonly NifAnimHandle _handle;

    private NifAnimFile(IntPtr handle) => _handle = new NifAnimHandle(handle);

    private HandleUse Use() => new(_handle, nameof(NifAnimFile));

    public static unsafe NifAnimFile FromBytes(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(bytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.NifAnimRead(pointer, (nuint)bytes.Length, &handle));
        }
        return new NifAnimFile(handle);
    }

    public void Dispose() => _handle.Dispose();

    public unsafe IReadOnlyList<NifAnimSequenceInfo> Sequences
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimSequenceCount(use.Pointer, &count));
            var outList = new List<NifAnimSequenceInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i) outList.Add(ReadSequence(i));
            return outList;
        }
    }

    public unsafe IReadOnlyList<int> SequenceBlocks
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimSequenceCount(use.Pointer, &count));
            var outList = new int[checked((int)count)];
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimSequence seq;
                Call.Check(RadicleNative.NifAnimReadSequence(use.Pointer, i, &seq));
                outList[checked((int)i)] = checked((int)seq.Block);
            }
            return outList;
        }
    }

    public unsafe IReadOnlyList<NifAnimManagerInfo> Managers
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimManagerCount(use.Pointer, &count));
            var outList = new List<NifAnimManagerInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimManager manager;
                Call.Check(RadicleNative.NifAnimReadManager(use.Pointer, i, &manager));
                var sequences = new int[checked((int)manager.SequenceCount)];
                var native = (uint*)manager.Sequences;
                for (var s = 0; s < sequences.Length; ++s) sequences[s] = checked((int)native[s]);
                outList.Add(new NifAnimManagerInfo {
                    Block = checked((int)manager.Block),
                    Cumulative = manager.Cumulative,
                    SequenceBlocks = sequences,
                });
            }
            return outList;
        }
    }

    public unsafe NifAnimValueKeys ReadValueKeys(int interpolatorBlock)
    {
        using var use = Use();
        Native.NifAnimValueKeyInfo info;
        Call.Check(RadicleNative.NifAnimReadValueKeys(use.Pointer, (uint)interpolatorBlock, &info));
        var keys = new NifAnimValueKeyFrame[checked((int)info.KeyCount)];
        for (var i = 0; i < keys.Length; ++i)
        {
            Native.NifAnimValueKey key;
            Call.Check(RadicleNative.NifAnimReadValueKey(use.Pointer, (uint)interpolatorBlock, (nuint)i, &key));
            keys[i] = new NifAnimValueKeyFrame {
                Time = key.Time,
                Value = new System.Numerics.Vector3(key.Value[0], key.Value[1], key.Value[2]),
                Forward = new System.Numerics.Vector3(key.Forward[0], key.Forward[1], key.Forward[2]),
                Backward = new System.Numerics.Vector3(key.Backward[0], key.Backward[1], key.Backward[2]),
                Tbc = new System.Numerics.Vector3(key.Tbc[0], key.Tbc[1], key.Tbc[2]),
            };
        }
        return new NifAnimValueKeys {
            Components = checked((int)info.Components),
            Interpolation = info.Interpolation,
            DataRef = info.DataRef,
            Pose = new System.Numerics.Vector3(info.Pose[0], info.Pose[1], info.Pose[2]),
            Keys = keys,
        };
    }

    private unsafe NifAnimSequenceInfo ReadSequence(nuint index)
    {
        using var use = Use();
        NifAnimSequence seq;
        Call.Check(RadicleNative.NifAnimReadSequence(use.Pointer, index, &seq));
        byte* name = null; nuint nameSize = 0;
        Call.Check(RadicleNative.NifAnimSequenceName(use.Pointer, index, &name, &nameSize));
        byte* accum = null; nuint accumSize = 0;
        Call.Check(RadicleNative.NifAnimSequenceAccumRoot(use.Pointer, index, &accum, &accumSize));
        nuint controlledCount = 0;
        Call.Check(RadicleNative.NifAnimControlledCount(use.Pointer, index, &controlledCount));
        var controlled = new NifAnimControlled[checked((int)controlledCount)];
        for (nuint s = 0; s < controlledCount; ++s) controlled[checked((int)s)] = ReadControlled(index, s);
        return new NifAnimSequenceInfo {
            Block = checked((int)seq.Block),
            Name = Call.TakeLatin1(name, nameSize),
            Weight = seq.Weight,
            TextKeysRef = seq.TextKeysRef,
            Cycle = seq.Cycle,
            Frequency = seq.Frequency,
            StartTime = seq.StartTime,
            StopTime = seq.StopTime,
            ManagerRef = seq.ManagerRef,
            AccumRoot = Call.TakeLatin1(accum, accumSize),
            Controlled = controlled,
        };
    }

    private unsafe NifAnimControlled ReadControlled(nuint index, nuint slot)
    {
        using var use = Use();
        Native.NifAnimControlled entry;
        Call.Check(RadicleNative.NifAnimReadControlled(use.Pointer, index, slot, &entry));
        byte* node = null; nuint nodeSize = 0;
        Call.Check(RadicleNative.NifAnimControlledNode(use.Pointer, index, slot, &node, &nodeSize));
        byte* ctype = null; nuint ctypeSize = 0;
        Call.Check(RadicleNative.NifAnimControlledControllerType(use.Pointer, index, slot, &ctype, &ctypeSize));
        byte* iid = null; nuint iidSize = 0;
        Call.Check(RadicleNative.NifAnimControlledInterpolatorId(use.Pointer, index, slot, &iid, &iidSize));
        int variable = -1;
        Call.Check(RadicleNative.NifAnimControlledVariable(use.Pointer, index, slot, &variable));
        return new NifAnimControlled {
            NodeName = Call.TakeLatin1(node, nodeSize),
            ControllerType = Call.TakeLatin1(ctype, ctypeSize),
            InterpolatorId = Call.TakeLatin1(iid, iidSize),
            InterpolatorRef = entry.InterpolatorRef,
            ControllerRef = entry.ControllerRef,
            Priority = entry.Priority,
            ControlledVariable = variable,
        };
    }

    public unsafe IReadOnlyList<NifAnimTextKeyInfo> ReadTextKeys(int block)
    {
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.NifAnimTextKeyCount(use.Pointer, (uint)block, &count));
        var outList = new List<NifAnimTextKeyInfo>(checked((int)count));
        for (nuint i = 0; i < count; ++i)
        {
            NifAnimTextKey key;
            Call.Check(RadicleNative.NifAnimReadTextKey(use.Pointer, (uint)block, i, &key));
            byte* text = null; nuint textSize = 0;
            Call.Check(RadicleNative.NifAnimTextKeyText(use.Pointer, (uint)block, i, &text, &textSize));
            outList.Add(new NifAnimTextKeyInfo { Time = key.Time, Text = Call.TakeLatin1(text, textSize) });
        }
        return outList;
    }

    public unsafe IReadOnlyList<NifAnimGraphInfo> Graphs
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimGraphCount(use.Pointer, &count));
            var outList = new List<NifAnimGraphInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimGraph graph;
                Call.Check(RadicleNative.NifAnimReadGraph(use.Pointer, i, &graph));
                byte* file = null; nuint fileSize = 0;
                Call.Check(RadicleNative.NifAnimGraphFile(use.Pointer, i, &file, &fileSize));
                outList.Add(new NifAnimGraphInfo {
                    Block = checked((int)graph.Block),
                    GraphFile = Call.TakeLatin1(file, fileSize),
                    ControlsBaseSkeleton = graph.ControlsBaseSkeleton != 0,
                });
            }
            return outList;
        }
    }

    public unsafe IReadOnlyList<NifAnimPoseInfo> Evaluate(int sequenceBlock, float time)
    {
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.NifAnimEvaluateCount(use.Pointer, (uint)sequenceBlock, time, &count));
        var outList = new List<NifAnimPoseInfo>(checked((int)count));
        for (nuint i = 0; i < count; ++i)
        {
            byte* node = null; nuint nodeSize = 0;
            Call.Check(RadicleNative.NifAnimEvaluateNode(use.Pointer, (uint)sequenceBlock, time, i, &node, &nodeSize));
            NifAnimPose pose;
            Call.Check(RadicleNative.NifAnimEvaluatePose(use.Pointer, (uint)sequenceBlock, time, i, &pose));
            outList.Add(new NifAnimPoseInfo {
                NodeName = Call.TakeLatin1(node, nodeSize),
                Translation = new System.Numerics.Vector3(pose.Translation[0], pose.Translation[1], pose.Translation[2]),
                Rotation = new System.Numerics.Vector4(pose.Rotation[0], pose.Rotation[1], pose.Rotation[2], pose.Rotation[3]),
                Scale = pose.Scale,
            });
        }
        return outList;
    }
}
