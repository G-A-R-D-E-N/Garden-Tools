using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using Radicle.Interop.Native;
using NativeCall = Radicle.Interop.Call;
using NativeInput = Radicle.Interop.Native.RuntimeInput;

namespace Radicle.Interop;

public enum RuntimeEntryKind : byte
{
    DisplayObject = 0,
    Shape = 1,
    Bitmap = 2,
    Text = 3,
}

public enum RuntimeInputKind : byte
{
    MouseMove = 0,
    MouseDown = 1,
    MouseUp = 2,
    KeyDown = 3,
    KeyUp = 4,
    Char = 5,
    Wheel = 6,
}

public readonly record struct RuntimeTextGlyph(ushort FontId, ushort GlyphId, double X, double Advance);

public sealed record RuntimeTextRun(ushort FontId, double FontSize, double X, double Y, uint Color,
                                    IReadOnlyList<RuntimeTextGlyph> Glyphs);

public sealed record RuntimeSnapshotEntry(
    RuntimeEntryKind Kind,
    uint CharacterId,
    int ClipDepth,
    byte BlendMode,
    bool Visible,
    double Alpha,
    string Path,
    string Name,
    double[] Matrix,
    double[] Colour,
    IReadOnlyList<RuntimeTextRun> Runs,
    int FilterCount,
    ushort Ratio,
    bool CacheAsBitmap)
{
    public RuntimeEntryExtra Extra { get; init; } = new(0, 0, Array.Empty<RuntimeFilter>());
}

public sealed record RuntimeFilter(byte Kind, uint Color, uint HighlightColor, double BlurX, double BlurY,
                                   double Angle, double Distance, double Strength, bool Inner, bool Knockout,
                                   bool CompositeSource, bool OnTop, byte Passes, byte MatrixColumns,
                                   byte MatrixRows, float Divisor, float Bias, uint DefaultColor, bool Clamp,
                                   bool PreserveAlpha, uint[] GradientColors, byte[] GradientRatios,
                                   float[] Matrix);

public sealed record RuntimeEntryExtra(ulong DrawnKey, ulong DrawnRevision,
                                       IReadOnlyList<RuntimeFilter> PlacedFilters);

public sealed record RuntimeRootState(uint Frame, uint Total, bool Playing, string Label);

public sealed record RuntimeArtStop(byte Ratio, uint Color);

public sealed record RuntimeArtContour(double[] Points, bool Closed);

public sealed record RuntimeArtFill(byte Kind, uint Color, ushort BitmapId, byte Spread, byte Interpolation,
                                    double FocalPoint, double[] Matrix, IReadOnlyList<RuntimeArtStop> Stops,
                                    IReadOnlyList<RuntimeArtContour> Contours, bool BitmapMissing = false);

public sealed record RuntimeArtLine(double Width, uint Color, byte Caps, byte Joins, double MiterLimit,
                                    IReadOnlyList<RuntimeArtContour> Contours);

public sealed record RuntimeArtShape(ushort CharacterId, IReadOnlyList<RuntimeArtFill> Fills,
                                     IReadOnlyList<RuntimeArtLine> Lines);

public sealed record RuntimeArtBitmap(ushort CharacterId, ushort Width, ushort Height, byte[] Png);

public sealed record RuntimeArtFont(ushort FontId, IReadOnlyList<RuntimeArtShape> Glyphs);

public sealed record RuntimeArt(IReadOnlyList<RuntimeArtShape> Shapes, IReadOnlyList<RuntimeArtBitmap> Bitmaps,
                                IReadOnlyList<RuntimeArtFont> Fonts);

public readonly record struct RuntimeSoundEvent(byte Kind, ushort SoundId, double Volume, uint Loops);

public sealed record RuntimeFrameSnapshot(IReadOnlyList<RuntimeSnapshotEntry> Entries,
                                          IReadOnlyList<RuntimeSoundEvent> Sounds, ulong Hash);

public readonly record struct RuntimeInput(double TimeMs, RuntimeInputKind Kind, double X, double Y,
                                           int Button, uint KeyCode, int Delta)
{
    internal NativeInput Native => new()
    {
        TimeMs = TimeMs,
        Kind = (byte)Kind,
        X = X,
        Y = Y,
        Button = Button,
        KeyCode = KeyCode,
        Delta = Delta,
    };
}

public readonly record struct RuntimeJsonArg(string Json);

public sealed record RuntimeValueHostCallResult(string? ResultJson, string? MutatedArgsJson = null);

public sealed class RuntimeCallbacks
{
    public Func<string, byte[]?>? ResolveAsset { get; init; }
    public Func<string, byte[]?>? ReadStorage { get; init; }
    public Func<string, byte[], bool>? WriteStorage { get; init; }
    public Func<string, IReadOnlyList<string>, string?>? HostCall { get; init; }
    public Func<string, string, RuntimeValueHostCallResult?>? HostCallJson { get; init; }
}

public sealed unsafe class RuntimeMovie : IDisposable
{
    private readonly MovieHandle _movie;
    private IntPtr _snapshot;
    private readonly Runtime _owner;

    internal RuntimeMovie(IntPtr handle, Runtime owner, RuntimeHandle ownerHandle)
    {
        _movie = new MovieHandle(handle, ownerHandle);
        _owner = owner;
    }

    private HandleUse Use() => new(_movie, nameof(RuntimeMovie));

    public void Advance(double dtSeconds)
    {
        using var use = Use();
        _owner.CheckAfterCallbacks(RadicleNative.MovieAdvance(use.Pointer, dtSeconds));
    }

    public void Input(RuntimeInput input)
    {
        using var use = Use();
        var native = input.Native;
        _owner.CheckAfterCallbacks(RadicleNative.MovieInput(use.Pointer, &native));
    }

    public RuntimeFrameSnapshot Snapshot()
    {
        using var use = Use();
        IntPtr snapshot = IntPtr.Zero;
        NativeCall.Check(RadicleNative.MovieSnapshot(use.Pointer, &snapshot));
        ReleaseSnapshot();
        _snapshot = snapshot;
        var entryCount = (int)RadicleNative.RuntimeSnapshotEntryCount(snapshot);
        var entries = new List<RuntimeSnapshotEntry>(entryCount);
        for (var index = 0; index < entryCount; ++index)
        {
            RuntimeEntry native = default;
            NativeCall.Check(RadicleNative.RuntimeSnapshotEntryAt(snapshot, (nuint)index, &native));
            var runs = new List<RuntimeTextRun>((int)native.RunCount);
            var runsPtr = (RuntimeRun*)native.Runs;
            for (nuint runIndex = 0; runIndex < native.RunCount; ++runIndex)
            {
                var run = runsPtr[runIndex];
                var glyphs = new List<RuntimeTextGlyph>((int)run.GlyphCount);
                var glyphPtr = (RuntimeGlyph*)run.Glyphs;
                for (nuint glyphIndex = 0; glyphIndex < run.GlyphCount; ++glyphIndex)
                {
                    var glyph = glyphPtr[glyphIndex];
                    glyphs.Add(new RuntimeTextGlyph(glyph.FontId, glyph.GlyphId, glyph.X,
                                                   glyph.Advance));
                }
                runs.Add(new RuntimeTextRun(run.FontId, run.FontSize, run.X, run.Y, run.Color,
                                            glyphs));
            }
            var matrix = new[]
            {
                native.Matrix.A, native.Matrix.B, native.Matrix.C, native.Matrix.D,
                native.Matrix.TranslateX, native.Matrix.TranslateY,
            };
            var colour = new[]
            {
                native.Colour[0], native.Colour[1], native.Colour[2], native.Colour[3],
                native.Colour[4], native.Colour[5], native.Colour[6], native.Colour[7],
            };
            SnapshotEntryExtra extra = default;
            NativeCall.Check(RadicleNative.RuntimeSnapshotEntryExtraAt(snapshot, (nuint)index, &extra));
            entries.Add(new RuntimeSnapshotEntry(
                (RuntimeEntryKind)native.Kind, native.CharacterId, native.ClipDepth,
                native.BlendMode, native.Visible != 0, native.Alpha,
                Marshal.PtrToStringUTF8(native.Path) ?? string.Empty,
                Marshal.PtrToStringUTF8(native.Name) ?? string.Empty, matrix, colour, runs,
                (int)native.FilterCount, native.Ratio, native.CacheAsBitmap != 0)
            {
                Extra = new RuntimeEntryExtra(extra.DrawnKey, extra.DrawnRevision,
                                              CopyFilters(extra.PlacedFilters, (int)extra.PlacedFilterCount)),
            });
        }
        var soundCount = (int)RadicleNative.RuntimeSnapshotSoundCount(snapshot);
        var sounds = new List<RuntimeSoundEvent>(soundCount);
        for (var index = 0; index < soundCount; ++index)
        {
            RuntimeSound sound = default;
            NativeCall.Check(RadicleNative.RuntimeSnapshotSoundAt(snapshot, (nuint)index, &sound));
            sounds.Add(new RuntimeSoundEvent(sound.Kind, sound.SoundId, sound.Volume, sound.Loops));
        }
        return new RuntimeFrameSnapshot(entries, sounds, RadicleNative.RuntimeSnapshotHash(snapshot));
    }

    public RuntimeArtShape? DrawnShape(int entryIndex)
    {
        using var use = Use();
        if (_snapshot == IntPtr.Zero) throw new InvalidOperationException("take a snapshot before reading its drawn shapes");
        ArtShape native = default;
        if (!NativeCall.Found(RadicleNative.RuntimeSnapshotDrawnAt(_snapshot, (nuint)entryIndex, &native))) return null;
        return ToArtShape(native);
    }

    public RuntimeArt OpenArt()
    {
        using var use = Use();
        IntPtr art = IntPtr.Zero;
        NativeCall.Check(RadicleNative.MovieArtOpen(use.Pointer, &art));
        try
        {
            var shapes = new RuntimeArtShape[(int)RadicleNative.ArtShapeCount(art)];
            for (var index = 0; index < shapes.Length; ++index)
            {
                ArtShape native = default;
                NativeCall.Check(RadicleNative.ArtShapeAt(art, (nuint)index, &native));
                shapes[index] = ToArtShape(native);
            }
            var bitmaps = new RuntimeArtBitmap[(int)RadicleNative.ArtBitmapCount(art)];
            for (var index = 0; index < bitmaps.Length; ++index)
            {
                ArtBitmap native = default;
                NativeCall.Check(RadicleNative.ArtBitmapAt(art, (nuint)index, &native));
                bitmaps[index] = new RuntimeArtBitmap(native.CharacterId, native.Width, native.Height,
                                                      CopyArray<byte>(native.Png, (int)native.PngSize));
            }
            var fonts = new RuntimeArtFont[(int)RadicleNative.ArtFontCount(art)];
            for (var index = 0; index < fonts.Length; ++index)
            {
                ArtFont native = default;
                NativeCall.Check(RadicleNative.ArtFontAt(art, (nuint)index, &native));
                var glyphs = new RuntimeArtShape[(int)native.GlyphCount];
                var nativeGlyphs = (ArtShape*)native.Glyphs;
                for (var glyph = 0; glyph < glyphs.Length; ++glyph)
                {
                    glyphs[glyph] = ToArtShape(nativeGlyphs[glyph]);
                }
                fonts[index] = new RuntimeArtFont(native.FontId, glyphs);
            }
            return new RuntimeArt(shapes, bitmaps, fonts);
        }
        finally
        {
            RadicleNative.ArtDestroy(art);
        }
    }

    private void ReleaseSnapshot()
    {
        if (_snapshot == IntPtr.Zero) return;
        RadicleNative.RuntimeSnapshotDestroy(_snapshot);
        _snapshot = IntPtr.Zero;
    }

    private static RuntimeArtShape ToArtShape(ArtShape shape)
    {
        var fills = new RuntimeArtFill[(int)shape.FillCount];
        var nativeFills = (ArtFill*)shape.Fills;
        for (var index = 0; index < fills.Length; ++index)
        {
            var fill = nativeFills[index];
            var nativeStops = (ArtGradientStop*)fill.Stops;
            var stops = new RuntimeArtStop[(int)fill.StopCount];
            for (var stop = 0; stop < stops.Length; ++stop)
            {
                stops[stop] = new RuntimeArtStop(nativeStops[stop].Ratio, nativeStops[stop].Color);
            }
            fills[index] = new RuntimeArtFill(
                fill.Kind, fill.Color, fill.BitmapId, fill.Spread, fill.Interpolation, fill.FocalPoint,
                new[] { fill.Matrix[0], fill.Matrix[1], fill.Matrix[2], fill.Matrix[3], fill.Matrix[4], fill.Matrix[5] },
                stops, ToContours(fill.ContourCount, fill.Contours), fill.BitmapMissing != 0);
        }
        var lines = new RuntimeArtLine[(int)shape.LineCount];
        var nativeLines = (ArtLine*)shape.Lines;
        for (var index = 0; index < lines.Length; ++index)
        {
            var line = nativeLines[index];
            lines[index] = new RuntimeArtLine(line.Width, line.Color, line.Caps, line.Joins, line.MiterLimit,
                                              ToContours(line.ContourCount, line.Contours));
        }
        return new RuntimeArtShape(shape.CharacterId, fills, lines);
    }

    private static IReadOnlyList<RuntimeArtContour> ToContours(nuint count, IntPtr source)
    {
        var contours = new RuntimeArtContour[(int)count];
        var nativeContours = (ArtContour*)source;
        for (var index = 0; index < contours.Length; ++index)
        {
            var contour = nativeContours[index];
            contours[index] = new RuntimeArtContour(CopyArray<double>(contour.Points, (int)contour.PointCount * 2),
                                                    contour.Closed != 0);
        }
        return contours;
    }

    private static IReadOnlyList<RuntimeFilter> CopyFilters(IntPtr source, int count)
    {
        if (count == 0 || source == IntPtr.Zero) return Array.Empty<RuntimeFilter>();
        var nativeFilters = (SnapshotFilter*)source;
        var filters = new RuntimeFilter[count];
        for (var index = 0; index < count; ++index)
        {
            var filter = nativeFilters[index];
            filters[index] = new RuntimeFilter(
                filter.Kind, filter.Color, filter.HighlightColor, filter.BlurX, filter.BlurY, filter.Angle,
                filter.Distance, filter.Strength, filter.Inner != 0, filter.Knockout != 0,
                filter.CompositeSource != 0, filter.OnTop != 0, filter.Passes, filter.MatrixColumns,
                filter.MatrixRows, filter.Divisor, filter.Bias, filter.DefaultColor, filter.Clamp != 0,
                filter.PreserveAlpha != 0,
                CopyArray<uint>(filter.GradientColors, (int)filter.GradientCount),
                CopyArray<byte>(filter.GradientRatios, (int)filter.GradientCount),
                CopyArray<float>(filter.Matrix, (int)filter.MatrixCount));
        }
        return filters;
    }

    private static T[] CopyArray<T>(IntPtr source, int count) where T : unmanaged
    {
        if (count == 0 || source == IntPtr.Zero) return Array.Empty<T>();
        return new ReadOnlySpan<T>((void*)source, count).ToArray();
    }

    public IReadOnlyList<ulong> Replay(IReadOnlyList<RuntimeInput> inputs, double frameDtSeconds,
                                       int frameCount)
    {
        using var use = Use();
        var nativeInputs = new NativeInput[inputs.Count];
        for (var index = 0; index < inputs.Count; ++index) nativeInputs[index] = inputs[index].Native;
        var hashes = new ulong[frameCount];
        nuint written = 0;
        fixed (NativeInput* inputPointer = nativeInputs)
        fixed (ulong* hashPointer = hashes)
        {
            _owner.CheckAfterCallbacks(RadicleNative.MovieReplay(
                use.Pointer, inputPointer, (nuint)nativeInputs.Length, frameDtSeconds,
                (nuint)frameCount, hashPointer, (nuint)hashes.Length, &written));
        }
        if ((int)written != frameCount) Array.Resize(ref hashes, (int)written);
        return hashes;
    }

    // Requires: pass a single null argument as (object?)null; a bare null literal means no arguments.
    public string? Call(string member, params object?[]? arguments)
    {
        using var use = Use();
        var values = arguments ?? Array.Empty<object?>();
        using var strings = new NativeStrings();
        var native = new CallArg[values.Length];
        for (var index = 0; index < values.Length; ++index) native[index] = CallArgument(values[index], strings);
        byte* text = null;
        nuint size = 0;
        Status status;
        fixed (CallArg* nativeArguments = native)
        {
            status = RadicleNative.MovieCall(use.Pointer, member, nativeArguments,
                                             (nuint)native.Length, &text, &size);
        }
        var result = text == null ? null : NativeCall.TakeText(text, size);
        _owner.CheckAfterCallbacks(status);
        return result;
    }

    public string? CallJson(string memberPath, params object?[]? arguments)
    {
        using var use = Use();
        var values = arguments ?? Array.Empty<object?>();
        using var strings = new NativeStrings();
        var native = new CallArg[values.Length];
        for (var index = 0; index < values.Length; ++index) native[index] = CallArgument(values[index], strings);
        byte* text = null;
        nuint size = 0;
        Status status;
        fixed (CallArg* nativeArguments = native)
        {
            status = RadicleNative.MovieCallJson(use.Pointer, memberPath, nativeArguments,
                                                 (nuint)native.Length, &text, &size);
        }
        var result = text == null ? null : NativeCall.TakeText(text, size);
        _owner.CheckAfterCallbacks(status);
        return result;
    }

    public string? GetPropertyJson(string propertyPath)
    {
        using var use = Use();
        byte* text = null;
        nuint size = 0;
        var status = RadicleNative.MovieGetPropertyJson(use.Pointer, propertyPath, &text, &size);
        var result = text == null ? null : NativeCall.TakeText(text, size);
        _owner.CheckAfterCallbacks(status);
        return result;
    }

    public void SetProperty(string propertyPath, object? value)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        var native = CallArgument(value, strings);
        _owner.CheckAfterCallbacks(RadicleNative.MovieSetProperty(use.Pointer, propertyPath, &native));
    }

    public void SetPropertyJson(string propertyPath, string json) =>
        SetProperty(propertyPath, new RuntimeJsonArg(json));

    public void InstallBgsCodeObject(string? targetPath = null)
    {
        using var use = Use();
        _owner.CheckAfterCallbacks(RadicleNative.MovieInstallBgsCodeObject(use.Pointer, targetPath));
    }

    // Invariant: returns false and moves nothing when the root timeline has no such label; a failing frame script throws after the playhead has moved; Frame is 1-based.
    public bool GoToLabel(string label, bool play)
    {
        using var use = Use();
        var status = RadicleNative.MovieGoto(use.Pointer, label, play ? 1 : 0);
        _owner.RethrowFault();
        return NativeCall.Found(status);
    }

    public RuntimeRootState RootState
    {
        get
        {
            using var use = Use();
            uint frame = 0;
            uint total = 0;
            var playing = 0;
            IntPtr label = IntPtr.Zero;
            NativeCall.Check(RadicleNative.MovieRootState(use.Pointer, &frame, &total, &playing, &label));
            return new RuntimeRootState(frame, total, playing != 0, Utf8.Read(label) ?? string.Empty);
        }
    }

    public string? FrameError
    {
        get
        {
            using var use = Use();
            byte* text = null;
            nuint size = 0;
            NativeCall.Check(RadicleNative.MovieFrameError(use.Pointer, &text, &size));
            return text == null ? null : NativeCall.TakeText(text, size);
        }
    }

    private static CallArg CallArgument(object? value, NativeStrings strings) => value switch
    {
        null => new CallArg { Kind = (byte)CallArgKind.Null },
        bool flag => new CallArg { Kind = (byte)CallArgKind.Boolean, Flag = flag ? 1 : 0 },
        string text => new CallArg { Kind = (byte)CallArgKind.String, Text = strings.Add(text) },
        RuntimeJsonArg json => new CallArg { Kind = (byte)CallArgKind.Json, Text = strings.Add(json.Json) },
        float or double or int or uint or long or ulong or short or ushort or byte or sbyte => new CallArg
        {
            Kind = (byte)CallArgKind.Number,
            Number = Convert.ToDouble(value, CultureInfo.InvariantCulture),
        },
        _ => throw new ArgumentException("a call argument must be null, a bool, a number or a string", nameof(value)),
    };

    public void Dispose()
    {
        if (_movie.IsClosed) return;
        ReleaseSnapshot();
        _movie.Dispose();
        _owner.Remove(this);
    }
}

// Invariant: each runtime keeps its own callback delegates in fields for its whole life, so a second runtime can never replace or free the first one's.
public sealed unsafe class Runtime : IDisposable
{
    private readonly List<RuntimeMovie> _movies = new();
    private readonly RuntimeResolveAssetCallback? _resolve;
    private readonly RuntimeReadStorageCallback? _read;
    private readonly RuntimeWriteStorageCallback? _write;
    private readonly RuntimeHostCallCallback? _hostCall;
    private readonly RuntimeValueHostCallCallback? _valueHostCall;
    private GCHandle _callbackHandle;
    private RuntimeHandle? _runtime;
    // Requires: one thread drives a Runtime and its movies at a time; _fault is not synchronized.
    private Exception? _fault;
    // Invariant: set only around the native open call, where a throwing ResolveAsset is a miss, as native already treats an absent import.
    private bool _opening;
    private Exception? _openFault;

    private Runtime(RuntimeCallbacks? callbacks)
    {
        if (callbacks == null) return;
        _resolve = (user, path, outBytes, outSize) =>
            Guard(() => Resolve(callbacks.ResolveAsset, path, outBytes, outSize), opening: _opening);
        _read = (user, name, outBytes, outSize) =>
            Guard(() => Resolve(callbacks.ReadStorage, name, outBytes, outSize));
        _write = (user, name, bytes, size) =>
            Guard(() => Write(callbacks.WriteStorage, name, bytes, size));
        _hostCall = (user, method, arguments, argumentCount, outText, outSize) =>
            Guard(() => HostCall(callbacks.HostCall, method, arguments, argumentCount, outText, outSize));
        if (callbacks.HostCallJson != null)
        {
            _valueHostCall = (user, method, argsJson, argsJsonSize, outResultJson, outResultJsonSize,
                              outMutatedArgsJson, outMutatedArgsJsonSize) =>
                Guard(() => ValueHostCall(callbacks.HostCallJson, method, argsJson, argsJsonSize,
                                          outResultJson, outResultJsonSize, outMutatedArgsJson,
                                          outMutatedArgsJsonSize));
        }
    }

    internal RuntimeHandle Handle => _runtime is { IsClosed: false } ? _runtime : throw new ObjectDisposedException(nameof(Runtime));

    public Exception? Fault => _fault ?? _openFault;

    public static Runtime Open(RuntimeCallbacks? callbacks = null)
    {
        var runtime = new Runtime(callbacks);
        RuntimeHost host = default;
        if (callbacks != null)
        {
            runtime._callbackHandle = GCHandle.Alloc(callbacks);
            host.User = GCHandle.ToIntPtr(runtime._callbackHandle);
            host.ResolveAsset = Marshal.GetFunctionPointerForDelegate(runtime._resolve!);
            host.ReadStorage = Marshal.GetFunctionPointerForDelegate(runtime._read!);
            host.WriteStorage = Marshal.GetFunctionPointerForDelegate(runtime._write!);
            host.HostCall = Marshal.GetFunctionPointerForDelegate(runtime._hostCall!);
        }
        IntPtr runtimeHandle = IntPtr.Zero;
        var openStatus = RadicleNative.RuntimeOpen(&host, &runtimeHandle);
        if (openStatus != Status.Ok && runtime._callbackHandle.IsAllocated) runtime._callbackHandle.Free();
        Call.Check(openStatus);
        runtime._runtime = new RuntimeHandle(runtimeHandle);
        if (runtime._valueHostCall != null)
        {
            RuntimeValueHost valueHost = new()
            {
                User = GCHandle.ToIntPtr(runtime._callbackHandle),
                HostCallJson = Marshal.GetFunctionPointerForDelegate(runtime._valueHostCall),
            };
            var setStatus = RadicleNative.RuntimeSetValueHost(runtimeHandle, &valueHost);
            if (setStatus != Status.Ok)
            {
                runtime.Dispose();
                Call.Check(setStatus);
            }
        }
        return runtime;
    }

    // Invariant: no managed exception may cross the native boundary, so a failing handler answers NOT_FOUND, the documented "absent" status, and its first exception is kept in _fault for the calling thread's next CheckAfterCallbacks.
    private int Guard(Func<int> body, bool opening = false)
    {
        try { return body(); }
        catch (Exception fault)
        {
            if (opening) _openFault ??= fault;
            else _fault ??= fault;
            return (int)Status.NotFound;
        }
    }

    internal void RethrowFault()
    {
        if (_fault is not { } fault) return;
        _fault = null;
        ExceptionDispatchInfo.Throw(fault);
    }

    internal void CheckAfterCallbacks(Status status)
    {
        RethrowFault();
        Call.Check(status);
    }

    private static int Write(Func<string, byte[], bool>? sink, byte* name, byte* bytes, nuint size)
    {
        if (sink == null) return (int)Status.NotFound;
        var key = Marshal.PtrToStringUTF8((IntPtr)name) ?? string.Empty;
        var data = new byte[(int)size];
        Marshal.Copy((IntPtr)bytes, data, 0, data.Length);
        return sink(key, data) ? (int)Status.Ok : (int)Status.NotFound;
    }

    private static int HostCall(Func<string, IReadOnlyList<string>, string?>? host, byte* method,
                                byte** arguments, nuint argumentCount, byte** outText,
                                nuint* outSize)
    {
        if (host == null) return (int)Status.NotFound;
        var name = Marshal.PtrToStringUTF8((IntPtr)method) ?? string.Empty;
        var parts = new string[(int)argumentCount];
        for (var index = 0; index < parts.Length; ++index)
            parts[index] = Marshal.PtrToStringUTF8((IntPtr)arguments[index]) ?? string.Empty;
        var answer = host(name, parts);
        if (answer == null) return (int)Status.NotFound;
        WriteBuffer(System.Text.Encoding.UTF8.GetBytes(answer), outText, outSize);
        return (int)Status.Ok;
    }

    private static int ValueHostCall(Func<string, string, RuntimeValueHostCallResult?>? host,
                                     byte* method, byte* argsJson, nuint argsJsonSize,
                                     byte** outResultJson, nuint* outResultJsonSize,
                                     byte** outMutatedArgsJson, nuint* outMutatedArgsJsonSize)
    {
        if (host == null) return (int)Status.NotFound;
        var name = Marshal.PtrToStringUTF8((IntPtr)method) ?? string.Empty;
        var args = argsJson == null
            ? "[]"
            : System.Text.Encoding.UTF8.GetString(argsJson, (int)argsJsonSize);
        var answer = host(name, args);
        if (answer == null) return (int)Status.NotFound;
        if (answer.ResultJson != null)
            WriteBuffer(System.Text.Encoding.UTF8.GetBytes(answer.ResultJson), outResultJson, outResultJsonSize);
        if (answer.MutatedArgsJson != null)
            WriteBuffer(System.Text.Encoding.UTF8.GetBytes(answer.MutatedArgsJson), outMutatedArgsJson, outMutatedArgsJsonSize);
        return (int)Status.Ok;
    }

    private static int Resolve(Func<string, byte[]?>? source, byte* key, byte** outBytes,
                               nuint* outSize)
    {
        if (source == null) return (int)Status.NotFound;
        var name = Marshal.PtrToStringUTF8((IntPtr)key) ?? string.Empty;
        var bytes = source(name);
        if (bytes == null) return (int)Status.NotFound;
        WriteBuffer(bytes, outBytes, outSize);
        return (int)Status.Ok;
    }

    private static void WriteBuffer(byte[] bytes, byte** outBytes, nuint* outSize)
    {
        var buffer = (byte*)RadicleNative.AllocBytes((nuint)(bytes.Length + 1));
        if (buffer == null) throw new OutOfMemoryException();
        for (var index = 0; index < bytes.Length; ++index) buffer[index] = bytes[index];
        buffer[bytes.Length] = 0;
        *outBytes = buffer;
        *outSize = (nuint)bytes.Length;
    }

    public RuntimeMovie OpenMovie(ReadOnlySpan<byte> bytes) => OpenMovie(bytes, bgsHost: false);

    public RuntimeMovie OpenMovie(ReadOnlySpan<byte> bytes, bool bgsHost)
    {
        var ownerHandle = Handle;
        using var runtime = new HandleUse(ownerHandle, nameof(Runtime));
        IntPtr movie = IntPtr.Zero;
        Status status;
        fixed (byte* pointer = bytes)
        {
            var outer = EnterOpen();
            try
            {
                status = RadicleNative.RuntimeOpenMovieWithBgs(runtime.Pointer, pointer, (nuint)bytes.Length,
                                                               bgsHost ? 1 : 0, &movie);
            }
            finally { _opening = outer; }
        }
        return Wrap(status, movie, ownerHandle);
    }

    public RuntimeMovie OpenMovie(Ba2Archive archive, string path) => OpenMovie(archive, path, bgsHost: false);

    public RuntimeMovie OpenMovie(Ba2Archive archive, string path, bool bgsHost)
    {
        var ownerHandle = Handle;
        using var runtime = new HandleUse(ownerHandle, nameof(Runtime));
        IntPtr movie = IntPtr.Zero;
        using var owner = archive.OwnerUse();
        using var use = archive.Use();
        Status status;
        var outer = EnterOpen();
        try
        {
            status = RadicleNative.RuntimeOpenMovieFromBa2WithBgs(runtime.Pointer, use.Pointer, path,
                                                                  bgsHost ? 1 : 0, &movie);
        }
        finally { _opening = outer; }
        return Wrap(status, movie, ownerHandle);
    }

    private bool EnterOpen()
    {
        var outer = _opening;
        if (!outer) _openFault = null;
        _opening = true;
        return outer;
    }

    private RuntimeMovie Wrap(Status status, IntPtr movie, RuntimeHandle ownerHandle)
    {
        if (status != Status.Ok) CheckAfterCallbacks(status);
        var wrapper = new RuntimeMovie(movie, this, ownerHandle);
        _movies.Add(wrapper);
        try { RethrowFault(); }
        catch
        {
            wrapper.Dispose();
            throw;
        }
        return wrapper;
    }

    internal void Remove(RuntimeMovie movie) => _movies.Remove(movie);

    public void Dispose()
    {
        if (_runtime is not { IsClosed: false }) return;
        foreach (var movie in _movies.ToArray()) movie.Dispose();
        _runtime.Dispose();
        if (_callbackHandle.IsAllocated) _callbackHandle.Free();
        GC.KeepAlive(_resolve);
        GC.KeepAlive(_read);
        GC.KeepAlive(_write);
        GC.KeepAlive(_hostCall);
        GC.KeepAlive(_valueHostCall);
    }
}
