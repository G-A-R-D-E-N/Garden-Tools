using System;
using System.Collections.Generic;
using System.Linq;
using Microsoft.Win32.SafeHandles;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum SwfCharacterKind
{
    Shape = 0,
    Morph = 1,
    Bitmap = 2,
    Text = 3,
    EditText = 4,
    Font = 5,
    Sprite = 6,
    Button = 7,
    Sound = 8,
    Video = 9,
    Imported = 10,
}

public sealed record SwfCharacterRecord(
    ushort CharacterId,
    SwfCharacterKind Kind,
    int TagIndex,
    bool HasBounds,
    SwfRectRecord Bounds,
    bool HasBitmapSize,
    ushort BitmapWidth,
    ushort BitmapHeight,
    string? Name,
    string? ImportedFrom,
    string? ImportedName);

public sealed record SwfLiveCounts(int Tags, int Symbols, int Exports, int FrameLabels, int AbcBlocks);

public sealed record SwfFontGlyphRecord(byte FillBits, byte LineBits, IReadOnlyList<SwfShapeCommandRecord> Commands);

public sealed record SwfFontKerningRecord(ushort Code1, ushort Code2, short Adjustment);

public sealed record SwfFontMetricsRecord(
    uint UnitsPerEm,
    ushort Ascent,
    ushort Descent,
    short Leading,
    IReadOnlyList<double> Advances,
    IReadOnlyList<SwfFontKerningRecord> Kerning);

public sealed record SwfSoundRecord(
    ushort SoundId,
    byte Format,
    byte Rate,
    bool Sample16Bit,
    bool Stereo,
    uint SampleCount,
    long DataSize);

public sealed record SwfStartSoundRecord(
    ushort SoundId,
    bool SyncStop,
    bool SyncNoMultiple,
    uint? InPoint,
    uint? OutPoint,
    ushort? LoopCount,
    int EnvelopeCount);

public readonly record struct SwfTransformRecord(
    double ScaleX,
    double RotateSkew0,
    double RotateSkew1,
    double ScaleY,
    double TranslateX,
    double TranslateY);

public readonly record struct SwfBoundsRecord(double X, double Y, double Width, double Height);

public sealed record SwfFrameInstanceRecord(
    uint InstanceId,
    uint TimelineFrame,
    ushort Depth,
    ushort CharacterId,
    ushort TimelineId,
    ushort ClipDepth,
    bool IsSprite,
    bool HasBounds,
    bool HasClipDepth,
    SwfTransformRecord Transform,
    SwfTransformRecord WorldTransform,
    SwfBoundsRecord Bounds,
    string? Name,
    string? Path,
    uint CreateTagIndex,
    uint TransformTagIndex,
    ushort? Ratio = null);

public sealed record SwfFrameEffectsRecord(
    bool HasColorTransform,
    bool HasAlpha,
    bool HasBlendMode,
    byte BlendMode,
    bool WorldVisible,
    int FilterCount,
    IReadOnlyList<int> ColorMultiply,
    IReadOnlyList<int> ColorAdd);

public sealed record SwfFrameFilterRecord(
    byte Id,
    bool Inner,
    bool Knockout,
    byte Passes,
    uint Color,
    uint HighlightColor,
    double BlurX,
    double BlurY,
    double Angle,
    double Distance,
    double Strength);

public sealed record SwfPlanResultRecord(bool Changed, ulong Revision);

public sealed class SwfPlanSpec
{
    public List<(int TagIndex, byte[] Payload)> Replacements { get; } = new();

    public List<(int BeforeTagIndex, ushort Code, byte[] Payload)> Insertions { get; } = new();

    public List<int> Removals { get; } = new();

    public SwfPlanSpec Replace(int tagIndex, ReadOnlySpan<byte> payload)
    {
        Replacements.Add((tagIndex, payload.ToArray()));
        return this;
    }

    public SwfPlanSpec Insert(int beforeTagIndex, ushort code, ReadOnlySpan<byte> payload)
    {
        Insertions.Add((beforeTagIndex, code, payload.ToArray()));
        return this;
    }
    public SwfPlanSpec Remove(int tagIndex)
    {
        Removals.Add(tagIndex);
        return this;
    }
}

internal sealed class SwfFramesHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public SwfFramesHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.SwfFramesDestroy(handle);
        return true;
    }
}

internal sealed class SwfHistoryHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public SwfHistoryHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.SwfHistoryDestroy(handle);
        return true;
    }
}

public sealed class SwfFrameSet : IDisposable
{
    private readonly SwfFramesHandle _handle;

    private SwfFrameSet(IntPtr handle) => _handle = new SwfFramesHandle(handle);

    internal static unsafe SwfFrameSet Open(SwfFile file)
    {
        IntPtr handle;
        using var use = file.UseForEditor();
        Call.Check(RadicleNative.SwfFramesOpen(use.Pointer, &handle));
        return new SwfFrameSet(handle);
    }

    public int TimelineCount
    {
        get
        {
            using var use = new HandleUse(_handle, nameof(SwfFrameSet));
            return checked((int)RadicleNative.SwfFramesTimelineCount(use.Pointer));
        }
    }

    public unsafe (ushort CharacterId, int FrameCount) TimelineAt(int index)
    {
        using var use = new HandleUse(_handle, nameof(SwfFrameSet));
        ushort characterId = 0;
        nuint frameCount = 0;
        Call.Check(RadicleNative.SwfFramesTimelineAt(use.Pointer, (nuint)index, &characterId, &frameCount));
        return (characterId, checked((int)frameCount));
    }

    public unsafe IReadOnlyList<SwfFrameInstanceRecord> Instances(int timeline, int frame)
    {
        using var use = new HandleUse(_handle, nameof(SwfFrameSet));
        nuint count = 0;
        Call.Check(RadicleNative.SwfFramesInstanceCount(use.Pointer, (nuint)timeline, (nuint)frame, &count));
        var instances = new SwfFrameInstanceRecord[checked((int)count)];
        for (var index = 0; index < instances.Length; ++index)
        {
            SwfFramesInstance raw = default;
            Call.Check(RadicleNative.SwfFramesInstanceAt(use.Pointer, (nuint)timeline, (nuint)frame,
                                                         (nuint)index, &raw));
            instances[index] = new SwfFrameInstanceRecord(
                raw.InstanceId, raw.TimelineFrame, raw.Depth, raw.CharacterId, raw.TimelineId, raw.ClipDepth,
                raw.IsSprite != 0, raw.HasBounds != 0, raw.HasClipDepth != 0,
                Transform(raw.Transform), Transform(raw.WorldTransform),
                new SwfBoundsRecord(raw.Bounds.X, raw.Bounds.Y, raw.Bounds.Width, raw.Bounds.Height),
                Utf8.Read(raw.Name), Utf8.Read(raw.Path), raw.CreateTagIndex, raw.TransformTagIndex,
                raw.HasRatio != 0 ? raw.Ratio : null);
        }
        return instances;
    }

    public unsafe SwfFrameEffectsRecord InstanceEffects(int timeline, int frame, int index)
    {
        using var use = new HandleUse(_handle, nameof(SwfFrameSet));
        SwfFramesEffects raw = default;
        Call.Check(RadicleNative.SwfFramesInstanceEffects(use.Pointer, (nuint)timeline, (nuint)frame, (nuint)index, &raw));
        return new SwfFrameEffectsRecord(
            raw.HasColorTransform != 0, raw.HasAlpha != 0, raw.HasBlendMode != 0, raw.BlendMode, raw.WorldVisible != 0,
            checked((int)raw.FilterCount),
            new[] { raw.ColorMultiply[0], raw.ColorMultiply[1], raw.ColorMultiply[2], raw.ColorMultiply[3] },
            new[] { raw.ColorAdd[0], raw.ColorAdd[1], raw.ColorAdd[2], raw.ColorAdd[3] });
    }

    public unsafe SwfFrameFilterRecord InstanceFilter(int timeline, int frame, int index, int filter)
    {
        using var use = new HandleUse(_handle, nameof(SwfFrameSet));
        SwfFramesFilter raw = default;
        Call.Check(RadicleNative.SwfFramesInstanceFilterAt(use.Pointer, (nuint)timeline, (nuint)frame, (nuint)index, (nuint)filter, &raw));
        return new SwfFrameFilterRecord(
            raw.Id, raw.Inner != 0, raw.Knockout != 0, raw.Passes, raw.Color, raw.HighlightColor,
            raw.BlurX, raw.BlurY, raw.Angle, raw.Distance, raw.Strength);
    }

    private static SwfTransformRecord Transform(SwfTransform value) =>
        new(value.ScaleX, value.RotateSkew0, value.RotateSkew1, value.ScaleY, value.TranslateX, value.TranslateY);

    public void Dispose() => _handle.Dispose();
}

public sealed class SwfEditHistory : IDisposable
{
    private readonly SwfHistoryHandle _handle;

    private SwfEditHistory(IntPtr handle) => _handle = new SwfHistoryHandle(handle);

    internal static unsafe SwfEditHistory Create(SwfFile file)
    {
        IntPtr handle;
        using var use = file.UseForEditor();
        Call.Check(RadicleNative.SwfHistoryCreate(use.Pointer, &handle));
        return new SwfEditHistory(handle);
    }

    private HandleUse Use() => new(_handle, nameof(SwfEditHistory));

    internal HandleUse UseForVerbs() => Use();

    public ulong Revision
    {
        get
        {
            using var use = Use();
            return RadicleNative.SwfHistoryRevision(use.Pointer);
        }
    }

    public unsafe SwfPlanResultRecord Apply(SwfPlanSpec plan)
    {
        using var use = Use();
        using var native = SwfNativePlan.Create(plan);
        SwfTagPlan value = native.Value;
        SwfPlanResult result;
        Call.Check(RadicleNative.SwfHistoryApply(use.Pointer, &value, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public unsafe SwfPlanResultRecord Undo()
    {
        using var use = Use();
        SwfPlanResult result;
        Call.Check(RadicleNative.SwfHistoryUndo(use.Pointer, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public unsafe SwfPlanResultRecord Redo()
    {
        using var use = Use();
        SwfPlanResult result;
        Call.Check(RadicleNative.SwfHistoryRedo(use.Pointer, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public void Checkpoint()
    {
        using var use = Use();
        Call.Check(RadicleNative.SwfHistoryCheckpoint(use.Pointer));
    }

    public unsafe SwfPlanResultRecord Restore()
    {
        using var use = Use();
        SwfPlanResult result;
        Call.Check(RadicleNative.SwfHistoryRestore(use.Pointer, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public unsafe int UndoCount
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.SwfHistoryUndoCount(use.Pointer, &count));
            return checked((int)count);
        }
    }

    public unsafe int RedoCount
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.SwfHistoryRedoCount(use.Pointer, &count));
            return checked((int)count);
        }
    }

    public unsafe byte[] WriteBytes()
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.SwfHistoryWriteBytes(use.Pointer, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public void Dispose() => _handle.Dispose();
}

internal sealed unsafe class SwfNativePlan : IDisposable
{
    private readonly List<IntPtr> _payloads;
    private readonly IntPtr _replacements;
    private readonly IntPtr _insertions;
    private readonly IntPtr _removals;

    private SwfNativePlan(IntPtr replacements, IntPtr insertions, IntPtr removals, List<IntPtr> payloads)
    {
        _replacements = replacements;
        _insertions = insertions;
        _removals = removals;
        _payloads = payloads;
    }

    public SwfTagPlan Value;

    public static SwfNativePlan Create(SwfPlanSpec spec)
    {
        var payloads = new List<IntPtr>();
        var replacements = IntPtr.Zero;
        var insertions = IntPtr.Zero;
        var removals = IntPtr.Zero;
        try
        {
            foreach (var (_, payload) in spec.Replacements) payloads.Add(Copy(payload));
            foreach (var (_, _, payload) in spec.Insertions) payloads.Add(Copy(payload));
            replacements = spec.Replacements.Count == 0
                ? IntPtr.Zero
                : System.Runtime.InteropServices.Marshal.AllocHGlobal(
                    checked(spec.Replacements.Count * sizeof(SwfTagReplacement)));
            insertions = spec.Insertions.Count == 0
                ? IntPtr.Zero
                : System.Runtime.InteropServices.Marshal.AllocHGlobal(
                    checked(spec.Insertions.Count * sizeof(SwfTagInsertion)));
            removals = spec.Removals.Count == 0
                ? IntPtr.Zero
                : System.Runtime.InteropServices.Marshal.AllocHGlobal(
                    checked(spec.Removals.Count * sizeof(SwfTagRemoval)));
            var plan = new SwfNativePlan(replacements, insertions, removals, payloads);
            var replacementPtr = (SwfTagReplacement*)replacements;
            for (var index = 0; index < spec.Replacements.Count; ++index)
            {
                var (tagIndex, payload) = spec.Replacements[index];
                replacementPtr[index] = new SwfTagReplacement
                {
                    TagIndex = (nuint)tagIndex,
                    Payload = payloads[index],
                    Size = (nuint)payload.Length,
                };
            }
            var insertionPtr = (SwfTagInsertion*)insertions;
            for (var index = 0; index < spec.Insertions.Count; ++index)
            {
                var (beforeIndex, code, payload) = spec.Insertions[index];
                insertionPtr[index] = new SwfTagInsertion
                {
                    BeforeTagIndex = (nuint)beforeIndex,
                    Code = code,
                    Payload = payloads[spec.Replacements.Count + index],
                    Size = (nuint)payload.Length,
                };
            }
            var removalPtr = (SwfTagRemoval*)removals;
            for (var index = 0; index < spec.Removals.Count; ++index)
            {
                removalPtr[index] = new SwfTagRemoval { TagIndex = (nuint)spec.Removals[index] };
            }
            plan.Value = new SwfTagPlan
            {
                Replacements = replacements,
                ReplacementCount = (nuint)spec.Replacements.Count,
                Insertions = insertions,
                InsertionCount = (nuint)spec.Insertions.Count,
                Removals = removals,
                RemovalCount = (nuint)spec.Removals.Count,
            };
            return plan;
        }
        catch
        {
            Free(new[] { replacements, insertions, removals }.Concat(payloads));
            throw;
        }
    }

    private static IntPtr Copy(byte[] payload)
    {
        if (payload.Length == 0) return IntPtr.Zero;
        var memory = System.Runtime.InteropServices.Marshal.AllocHGlobal(payload.Length);
        System.Runtime.InteropServices.Marshal.Copy(payload, 0, memory, payload.Length);
        return memory;
    }

    public void Dispose() => Free(new[] { _replacements, _insertions, _removals }.Concat(_payloads));

    private static void Free(IEnumerable<IntPtr> pointers)
    {
        foreach (var pointer in pointers)
        {
            if (pointer != IntPtr.Zero) System.Runtime.InteropServices.Marshal.FreeHGlobal(pointer);
        }
    }
}

public sealed unsafe partial class SwfFile
{
    public IReadOnlyList<SwfCharacterRecord> Characters()
    {
        using var use = UseForEditor();
        nuint count = 0;
        Call.Check(RadicleNative.SwfCharacterCount(use.Pointer, &count));
        var characters = new SwfCharacterRecord[checked((int)count)];
        for (var index = 0; index < characters.Length; ++index)
        {
            SwfCharacter raw = default;
            Call.Check(RadicleNative.SwfCharacterAt(use.Pointer, (nuint)index, &raw));
            characters[index] = ToCharacterRecord(raw);
        }
        return characters;
    }

    public SwfCharacterRecord? CharacterById(ushort characterId)
    {
        using var use = UseForEditor();
        SwfCharacter raw = default;
        return Call.Found(RadicleNative.SwfCharacterById(use.Pointer, characterId, &raw)) ? ToCharacterRecord(raw) : null;
    }

    private static SwfCharacterRecord ToCharacterRecord(SwfCharacter raw) => new(
        raw.CharacterId, (SwfCharacterKind)raw.Kind, checked((int)raw.TagIndex),
        raw.HasBounds != 0,
        new SwfRectRecord(raw.Bounds.XMin, raw.Bounds.XMax, raw.Bounds.YMin, raw.Bounds.YMax),
        raw.HasBitmapSize != 0, raw.BitmapWidth, raw.BitmapHeight,
        Utf8.Read(raw.Name), Utf8.Read(raw.ImportedFrom), Utf8.Read(raw.ImportedName));

    public SwfLiveCounts LiveCounts()
    {
        using var use = UseForEditor();
        Radicle.Interop.Native.SwfInfo info = default;
        Call.Check(RadicleNative.SwfGetInfo(use.Pointer, &info));
        return new SwfLiveCounts(
            checked((int)info.TagCount),
            checked((int)info.SymbolCount),
            checked((int)info.ExportCount),
            checked((int)info.FrameLabelCount),
            checked((int)info.AbcCount));
    }

    public IReadOnlyList<SwfFontGlyphRecord> FontGlyphs(int tagIndex)
    {
        using var use = UseForEditor();
        nuint count = 0;
        Call.Check(RadicleNative.SwfFontGlyphCount(use.Pointer, (nuint)tagIndex, &count));
        var glyphs = new SwfFontGlyphRecord[checked((int)count)];
        for (var glyph = 0; glyph < glyphs.Length; ++glyph)
        {
            SwfGlyph raw = default;
            Call.Check(RadicleNative.SwfFontGlyphAt(use.Pointer, (nuint)tagIndex, (nuint)glyph, &raw));
            var index = glyph;
            glyphs[glyph] = new SwfFontGlyphRecord(raw.FillBits, raw.LineBits,
                SwfArtReader.ReadCommands(use.Pointer, tagIndex, checked((int)raw.RecordCount),
                    (IntPtr swf, nuint tag, nuint record, Native.SwfShapeRecord* output) =>
                        RadicleNative.SwfFontGlyphRecordAt(swf, tag, (nuint)index, record, output)));
        }
        return glyphs;
    }

    public SwfFontMetricsRecord FontMetrics(int tagIndex)
    {
        using var use = UseForEditor();
        Native.SwfFontMetrics raw = default;
        Call.Check(RadicleNative.SwfFontMetricsAt(use.Pointer, (nuint)tagIndex, &raw));
        var advances = new double[checked((int)raw.GlyphCount)];
        for (var glyph = 0; glyph < advances.Length; ++glyph)
        {
            double advance = 0;
            Call.Check(RadicleNative.SwfFontAdvanceAt(use.Pointer, (nuint)tagIndex, (nuint)glyph, &advance));
            advances[glyph] = advance;
        }
        var kerning = new SwfFontKerningRecord[checked((int)raw.KerningCount)];
        for (var pair = 0; pair < kerning.Length; ++pair)
        {
            Native.SwfFontKerning entry = default;
            Call.Check(RadicleNative.SwfFontKerningAt(use.Pointer, (nuint)tagIndex, (nuint)pair, &entry));
            kerning[pair] = new SwfFontKerningRecord(entry.Code1, entry.Code2, entry.Adjustment);
        }
        return new SwfFontMetricsRecord(raw.UnitsPerEm, raw.Ascent, raw.Descent, raw.Leading, advances, kerning);
    }

    public byte[] FontTtf(int tagIndex)
    {
        using var use = UseForEditor();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.SwfFontTtf(use.Pointer, (nuint)tagIndex, &bytes, &size));
        try
        {
            return Utf8.Raw((IntPtr)bytes, size);
        }
        finally
        {
            if (bytes != null) RadicleNative.FreeBytes(bytes);
        }
    }

    public SwfSoundRecord Sound(int tagIndex)
    {
        using var use = UseForEditor();
        SwfSound raw = default;
        Call.Check(RadicleNative.SwfSoundAt(use.Pointer, (nuint)tagIndex, &raw));
        return new SwfSoundRecord(raw.SoundId, raw.Format, raw.Rate, raw.Sample16bit != 0, raw.Stereo != 0,
            raw.SampleCount, (long)raw.DataSize);
    }

    public SwfStartSoundRecord StartSound(int tagIndex)
    {
        using var use = UseForEditor();
        SwfStartSound raw = default;
        Call.Check(RadicleNative.SwfStartSoundAt(use.Pointer, (nuint)tagIndex, &raw));
        return new SwfStartSoundRecord(
            raw.SoundId, raw.SyncStop != 0, raw.SyncNoMultiple != 0,
            raw.HasInPoint != 0 ? raw.InPoint : null,
            raw.HasOutPoint != 0 ? raw.OutPoint : null,
            raw.HasLoopCount != 0 ? raw.LoopCount : null,
            checked((int)raw.EnvelopeCount));
    }

    public SwfPlanResultRecord ReplaceSoundData(SwfSoundRecord header, ReadOnlySpan<byte> data)
    {
        using var use = UseForEditor();
        var native = new SwfSound
        {
            SoundId = header.SoundId,
            Format = header.Format,
            Rate = header.Rate,
            Sample16bit = (byte)(header.Sample16Bit ? 1 : 0),
            Stereo = (byte)(header.Stereo ? 1 : 0),
            SampleCount = header.SampleCount,
            DataSize = (nuint)data.Length,
        };
        SwfPlanResult result;
        fixed (byte* bytes = data)
        {
            Call.Check(RadicleNative.SwfReplaceSoundData(use.Pointer, &native, bytes, (nuint)data.Length, &result));
        }
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public SwfPlanResultRecord RetargetStartSound(int tagIndex, ushort newSoundId)
    {
        using var use = UseForEditor();
        SwfPlanResult result;
        Call.Check(RadicleNative.SwfRetargetStartSound(use.Pointer, (nuint)tagIndex, newSoundId, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    public SwfFrameSet OpenFrames() => SwfFrameSet.Open(this);

    public SwfEditHistory OpenHistory() => SwfEditHistory.Create(this);

    public ulong Revision
    {
        get
        {
            using var use = UseForEditor();
            return RadicleNative.SwfRevision(use.Pointer);
        }
    }

    private readonly object _borrowedStrings = new();

    public unsafe SwfPlanResultRecord ApplyPlan(SwfPlanSpec plan)
    {
        using var use = UseForEditor();
        using var native = SwfNativePlan.Create(plan);
        SwfTagPlan value = native.Value;
        SwfPlanResult result;
        lock (_borrowedStrings) Call.Check(RadicleNative.SwfApplyPlan(use.Pointer, &value, &result));
        return new SwfPlanResultRecord(result.Changed != 0, result.Revision);
    }

    internal HandleUse UseForEditor() => Use();
}

public sealed record SwfPlacementRecord(
    int TagIndex,
    int TagCode,
    ushort Depth,
    ushort? CharacterId,
    bool InsideSprite);

public static class SwfPlacementCodec
{
    private static bool IsPlacement(int code) => code is 4 or 26 or 70;

    private static int DepthOffset(int code) => code switch
    {
        26 => 1,
        _ => 2,
    };

    internal static int HeaderEnd(int code, byte[] payload, out ushort? characterId)
    {
        characterId = null;
        switch (code)
        {
            case 4:
                if (payload.Length < 4) throw new ArgumentException("the placement payload is too short");
                characterId = (ushort)(payload[0] | (payload[1] << 8));
                return 4;
            case 26:
            {
                if (payload.Length < 3) throw new ArgumentException("the placement payload is too short");
                var offset = 3;
                if ((payload[0] & 0x02) != 0)
                {
                    if (payload.Length < offset + 2) throw new ArgumentException("the placement payload is too short");
                    characterId = (ushort)(payload[offset] | (payload[offset + 1] << 8));
                    offset += 2;
                }
                return offset;
            }
            case 70:
            {
                if (payload.Length < 4) throw new ArgumentException("the placement payload is too short");
                var hasCharacter = (payload[0] & 0x02) != 0;
                var hasClassName = (payload[1] & 0x08) != 0 || ((payload[1] & 0x10) != 0 && !hasCharacter);
                var offset = 4;
                if (hasClassName)
                {
                    var terminator = Array.IndexOf(payload, (byte)0, offset);
                    if (terminator < 0) throw new ArgumentException("the placement payload is too short");
                    offset = terminator + 1;
                }
                if (hasCharacter)
                {
                    if (payload.Length < offset + 2) throw new ArgumentException("the placement payload is too short");
                    characterId = (ushort)(payload[offset] | (payload[offset + 1] << 8));
                    offset += 2;
                }
                return offset;
            }
            default:
                throw new ArgumentException("the tag is not a placement");
        }
    }

    public static SwfPlacementRecord Parse(SwfTagRecord tag, byte[] payload)
    {
        if (!IsPlacement(tag.Code)) throw new ArgumentException("the tag is not a placement", nameof(tag));
        var offset = DepthOffset(tag.Code);
        if (payload.Length < offset + 2) throw new ArgumentException("the placement payload is too short");
        var depth = (ushort)(payload[offset] | (payload[offset + 1] << 8));
        HeaderEnd(tag.Code, payload, out var characterId);
        return new SwfPlacementRecord(tag.Index, tag.Code, depth, characterId, tag.InsideSprite);
    }

    public static byte[] WithDepth(byte[] payload, int code, ushort depth)
    {
        if (!IsPlacement(code)) throw new ArgumentException("the tag is not a placement", nameof(code));
        var offset = DepthOffset(code);
        if (payload.Length < offset + 2) throw new ArgumentException("the placement payload is too short");
        var copy = (byte[])payload.Clone();
        copy[offset] = (byte)depth;
        copy[offset + 1] = (byte)(depth >> 8);
        return copy;
    }
}

public sealed partial class SwfFile
{
    private unsafe SwfTagRecord LiveTag(int tagIndex)
    {
        if (tagIndex < 0) throw new ArgumentOutOfRangeException(nameof(tagIndex));
        using var use = UseForEditor();
        SwfTag tag;
        Call.Check(RadicleNative.SwfTagAt(use.Pointer, (nuint)tagIndex, &tag));
        return new SwfTagRecord(tagIndex, tag.Code, Utf8.Read(tag.Name) ?? string.Empty, tag.Length, (long)tag.Offset,
                                tag.Parent == nuint.MaxValue ? -1 : (int)tag.Parent, tag.SpriteId,
                                tag.InsideSprite != 0, tag.LongHeader != 0, (long)tag.PayloadSize);
    }

    public IReadOnlyList<SwfPlacementRecord> Placements() =>
        ReadTags(_handle, LiveCounts().Tags)
            .Where(tag => tag.Code is 4 or 26 or 70)
            .Select(tag => SwfPlacementCodec.Parse(tag, Payload(tag.Index)))
            .ToArray();

    public SwfPlanResultRecord SetDepth(int tagIndex, ushort depth)
    {
        var tag = LiveTag(tagIndex);
        var payload = SwfPlacementCodec.WithDepth(Payload(tagIndex), tag.Code, depth);
        return ApplyPlan(new SwfPlanSpec().Replace(tagIndex, payload));
    }
}

public sealed record SwfPlacementMatrix(
    bool HasScale, int ScaleX, int ScaleY, bool HasRotate, int Rotate0, int Rotate1,
    int TranslateX, int TranslateY);

public sealed record SwfPlacementTransformEdit(
    int? TranslateX = null,
    int? TranslateY = null,
    int? ScaleX = null,
    int? ScaleY = null,
    int? Rotate0 = null,
    int? Rotate1 = null);

public static class SwfPlacementMatrixCodec
{
    private sealed class Bits
    {
        private readonly byte[] _data;
        private int _bit;

        public Bits(byte[] data, int bitOffset) => (_data, _bit) = (data, bitOffset);

        public int Bit => _bit;

        public uint Read(int count)
        {
            uint value = 0;
            for (var index = 0; index < count; ++index)
            {
                value = (value << 1) | (uint)((_data[_bit >> 3] >> (7 - (_bit & 7))) & 1);
                ++_bit;
            }
            return value;
        }

        public int Signed(int count)
        {
            var raw = Read(count);
            var sign = 1u << (count - 1);
            return (int)((raw ^ sign) - sign);
        }

        public void Align() => _bit = (_bit + 7) & ~7;
    }

    private static bool HasMatrix(int code, byte[] payload) => code switch
    {
        4 => true,
        26 or 70 => (payload[0] & 0x04) != 0,
        _ => false,
    };

    public static SwfPlacementMatrix Read(int code, byte[] payload, out int matrixStart, out int matrixEnd)
    {
        matrixStart = SwfPlacementCodec.HeaderEnd(code, payload, out _);
        if (!HasMatrix(code, payload))
        {
            matrixEnd = matrixStart;
            return new SwfPlacementMatrix(false, 0, 0, false, 0, 0, 0, 0);
        }
        var bits = new Bits(payload, matrixStart * 8);
        var hasScale = bits.Read(1) != 0;
        var scaleX = 0;
        var scaleY = 0;
        if (hasScale)
        {
            var nbits = (int)bits.Read(5);
            scaleX = bits.Signed(nbits);
            scaleY = bits.Signed(nbits);
        }
        var hasRotate = bits.Read(1) != 0;
        var rotate0 = 0;
        var rotate1 = 0;
        if (hasRotate)
        {
            var nbits = (int)bits.Read(5);
            rotate0 = bits.Signed(nbits);
            rotate1 = bits.Signed(nbits);
        }
        var nbitsTranslate = (int)bits.Read(5);
        var translateX = bits.Signed(nbitsTranslate);
        var translateY = bits.Signed(nbitsTranslate);
        bits.Align();
        matrixEnd = bits.Bit / 8;
        return new SwfPlacementMatrix(hasScale, scaleX, scaleY, hasRotate, rotate0, rotate1,
                                      translateX, translateY);
    }

    private static int Needed(int value)
    {
        for (var count = 1; count <= 31; ++count)
        {
            var limit = 1L << (count - 1);
            if (value >= -limit && value <= limit - 1) return count;
        }
        throw new ArgumentOutOfRangeException(nameof(value), "the matrix field does not fit 31 bits");
    }

    public static byte[] Write(SwfPlacementMatrix matrix, int code, byte[] payload, SwfPlacementTransformEdit edit)
    {
        Read(code, payload, out var matrixStart, out var matrixEnd);
        var scaleX = edit.ScaleX ?? matrix.ScaleX;
        var scaleY = edit.ScaleY ?? matrix.ScaleY;
        var rotate0 = edit.Rotate0 ?? matrix.Rotate0;
        var rotate1 = edit.Rotate1 ?? matrix.Rotate1;
        var translateX = edit.TranslateX ?? matrix.TranslateX;
        var translateY = edit.TranslateY ?? matrix.TranslateY;
        var hasScale = matrix.HasScale || edit.ScaleX is not null || edit.ScaleY is not null;
        var hasRotate = matrix.HasRotate || edit.Rotate0 is not null || edit.Rotate1 is not null;
        if (!hasScale) { scaleX = 0; scaleY = 0; }
        if (!hasRotate) { rotate0 = 0; rotate1 = 0; }

        var bytes = new List<byte>();
        var pending = 0u;
        var filled = 0;
        void Push(uint value, int count)
        {
            for (var index = 0; index < count; ++index)
            {
                pending = (pending << 1) | ((value >> (count - 1 - index)) & 1);
                if (++filled == 8) { bytes.Add((byte)pending); pending = 0; filled = 0; }
            }
        }
        Push(hasScale ? 1u : 0u, 1);
        if (hasScale)
        {
            var nbits = Math.Max(Needed(scaleX), Needed(scaleY));
            Push((uint)nbits, 5);
            var mask = (1u << nbits) - 1;
            Push((uint)scaleX & mask, nbits);
            Push((uint)scaleY & mask, nbits);
        }
        Push(hasRotate ? 1u : 0u, 1);
        if (hasRotate)
        {
            var nbits = Math.Max(Needed(rotate0), Needed(rotate1));
            Push((uint)nbits, 5);
            var mask = (1u << nbits) - 1;
            Push((uint)rotate0 & mask, nbits);
            Push((uint)rotate1 & mask, nbits);
        }
        var translateBits = Math.Max(Needed(translateX), Needed(translateY));
        Push((uint)translateBits, 5);
        var translateMask = (1u << translateBits) - 1;
        Push((uint)translateX & translateMask, translateBits);
        Push((uint)translateY & translateMask, translateBits);
        if (filled != 0) Push(0, 8 - filled);

        var result = new List<byte>(payload.Length - (matrixEnd - matrixStart) + bytes.Count);
        for (var index = 0; index < matrixStart; ++index) result.Add(payload[index]);
        result.AddRange(bytes);
        for (var index = matrixEnd; index < payload.Length; ++index) result.Add(payload[index]);
        if (code is 26 or 70) result[0] = (byte)(result[0] | 0x04);
        return result.ToArray();
    }
}

public sealed partial class SwfFile
{
    public SwfPlacementMatrix PlacementMatrix(int tagIndex)
    {
        var tag = LiveTag(tagIndex);
        return SwfPlacementMatrixCodec.Read(tag.Code, Payload(tagIndex), out _, out _);
    }

    public SwfPlanResultRecord SetPlacementTransform(int tagIndex, SwfPlacementTransformEdit edit)
    {
        var tag = LiveTag(tagIndex);
        var payload = Payload(tagIndex);
        var matrix = SwfPlacementMatrixCodec.Read(tag.Code, payload, out _, out _);
        var next = SwfPlacementMatrixCodec.Write(matrix, tag.Code, payload, edit);
        return ApplyPlan(new SwfPlanSpec().Replace(tagIndex, next));
    }
}
