using System;
using System.Collections.Generic;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record Bink2AudioTrack(uint TrackId, uint MaxDecodedSize, ushort SampleRate, ushort Flags,
                                     ushort Channels, bool UsesDct);

public sealed record Bink2FrameEntry(uint Offset, uint Size, bool IsKeyframe);

public sealed record Bink2Info(string Signature, uint FileSize, uint FrameCount, uint MaxFrameSize,
                               uint Width, uint Height, uint FpsNum, uint FpsDen, uint Flags,
                               uint DataOffset, uint AudioTrackCount, bool HasAlpha)
{
    public double Fps => FpsDen == 0 ? 0.0 : (double)FpsNum / FpsDen;

    public double DurationSeconds => FpsNum == 0 || FpsDen == 0 ? 0.0 : (double)FrameCount * FpsDen / FpsNum;
}

public sealed record Bink2DecoderInfo(uint Width, uint Height, uint FrameCount, uint CurrentFrame,
                                      uint FpsNum, uint FpsDen, bool HasAlpha, uint AudioTrackCount,
                                      int ActiveAudioTrack, uint AudioSampleRate, ushort AudioChannels,
                                      ushort AudioBitsPerSample, uint AudioMaxPacketSize)
{
    public double Fps => FpsDen == 0 ? 0.0 : (double)FpsNum / FpsDen;

    public double DurationSeconds => FpsNum == 0 || FpsDen == 0 ? 0.0 : (double)FrameCount * FpsDen / FpsNum;

    public int RgbaByteSize => checked((int)(Width * Height * 4u));
}

public sealed unsafe class Bink2Container : IDisposable
{
    private readonly Bk2ContainerHandle _handle;

    static Bink2Container() => RadicleLibrary.Register();

    private Bink2Container(IntPtr handle) => _handle = new Bk2ContainerHandle(handle);

    private HandleUse Use() => new(_handle, nameof(Bink2Container));

    public static Bink2Info ReadInfo(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a Bink 2 header is required", nameof(bytes));
        Bk2Info info;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.Bk2ReadInfo(pointer, (nuint)bytes.Length, &info));
        }
        return ToManagedInfo(info);
    }

    public static Bink2Info ReadFileInfo(string path)
    {
        if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("path is required", nameof(path));
        Bk2Info info;
        Call.Check(RadicleNative.Bk2ReadFileInfo(path, &info));
        return ToManagedInfo(info);
    }

    public static Bink2Container Open(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a Bink 2 container is required", nameof(bytes));
        IntPtr handle;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.Bk2ContainerOpen(pointer, (nuint)bytes.Length, &handle));
        }
        return new Bink2Container(handle);
    }

    public static Bink2Container OpenFile(string path)
    {
        if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("path is required", nameof(path));
        IntPtr handle;
        Call.Check(RadicleNative.Bk2ContainerOpenFile(path, &handle));
        return new Bink2Container(handle);
    }

    public Bink2Info Info
    {
        get
        {
            using var use = Use();
            Bk2Info info;
            Call.Check(RadicleNative.Bk2ContainerGetInfo(use.Pointer, &info));
            return ToManagedInfo(info);
        }
    }

    public IReadOnlyList<Bink2AudioTrack> AudioTracks
    {
        get
        {
            using var use = Use();
            Bk2AudioTrack* tracks = null;
            nuint count = 0;
            Call.Check(RadicleNative.Bk2ContainerAudioTracks(use.Pointer, &tracks, &count));
            try
            {
                var result = new Bink2AudioTrack[checked((int)count)];
                for (var i = 0; i < result.Length; ++i)
                {
                    var t = tracks[i];
                    result[i] = new Bink2AudioTrack(t.TrackId, t.MaxDecodedSize, t.SampleRate, t.Flags,
                        t.Channels, t.UsesDct != 0);
                }
                return result;
            }
            finally
            {
                if (tracks != null) RadicleNative.FreeBk2AudioTracks(tracks);
            }
        }
    }

    public IReadOnlyList<Bink2FrameEntry> Frames
    {
        get
        {
            using var use = Use();
            Bk2FrameEntry* frames = null;
            nuint count = 0;
            Call.Check(RadicleNative.Bk2ContainerFrames(use.Pointer, &frames, &count));
            try
            {
                var result = new Bink2FrameEntry[checked((int)count)];
                for (var i = 0; i < result.Length; ++i)
                {
                    var f = frames[i];
                    result[i] = new Bink2FrameEntry(f.Offset, f.Size, f.IsKeyframe != 0);
                }
                return result;
            }
            finally
            {
                if (frames != null) RadicleNative.FreeBk2Frames(frames);
            }
        }
    }

    public void Dispose() => _handle.Dispose();

    private static Bink2Info ToManagedInfo(Bk2Info info)
    {
        Span<byte> sig = stackalloc byte[4];
        for (var i = 0; i < 4; ++i) sig[i] = info.Signature[i];
        return new Bink2Info(
            Encoding.ASCII.GetString(sig),
            info.FileSize,
            info.FrameCount,
            info.MaxFrameSize,
            info.Width,
            info.Height,
            info.FpsNum,
            info.FpsDen,
            info.Flags,
            info.DataOffset,
            info.AudioTrackCount,
            info.HasAlpha != 0);
    }
}

public sealed unsafe class Bink2Decoder : IDisposable
{
    private readonly Bk2DecoderHandle _handle;

    static Bink2Decoder() => RadicleLibrary.Register();

    private Bink2Decoder(IntPtr handle) => _handle = new Bk2DecoderHandle(handle);

    private HandleUse Use() => new(_handle, nameof(Bink2Decoder));

    public static bool IsRuntimeAvailable(string? libraryPath = null)
    {
        int available = 0;
        Call.Check(RadicleNative.Bk2RuntimeAvailable(libraryPath, &available));
        return available != 0;
    }

    public static Bink2Decoder OpenFile(string path, string? libraryPath = null, int audioTrackIndex = 0)
    {
        if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("path is required", nameof(path));
        IntPtr handle;
        Call.Check(RadicleNative.Bk2DecoderOpenFile(path, libraryPath, audioTrackIndex, &handle));
        return new Bink2Decoder(handle);
    }

    public static Bink2Decoder OpenMemory(ReadOnlySpan<byte> bytes, string? libraryPath = null, int audioTrackIndex = 0)
    {
        if (bytes.IsEmpty) throw new ArgumentException("bytes must not be empty", nameof(bytes));
        IntPtr handle;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.Bk2DecoderOpenMemory(pointer, (nuint)bytes.Length, libraryPath, audioTrackIndex, &handle));
        }
        return new Bink2Decoder(handle);
    }

    public static Bink2Decoder OpenFileNative(string path, int audioTrackIndex = 0)
    {
        if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("path is required", nameof(path));
        IntPtr handle;
        Call.Check(RadicleNative.Bk2DecoderOpenFileNative(path, audioTrackIndex, &handle));
        return new Bink2Decoder(handle);
    }

    public static Bink2Decoder OpenMemoryNative(ReadOnlySpan<byte> bytes, int audioTrackIndex = 0)
    {
        if (bytes.IsEmpty) throw new ArgumentException("bytes must not be empty", nameof(bytes));
        IntPtr handle;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.Bk2DecoderOpenMemoryNative(pointer, (nuint)bytes.Length, audioTrackIndex, &handle));
        }
        return new Bink2Decoder(handle);
    }

    public Bink2DecoderInfo GetInfo()
    {
        using var use = Use();
        Bk2DecoderInfo info;
        Call.Check(RadicleNative.Bk2DecoderGetInfo(use.Pointer, &info));
        return new Bink2DecoderInfo(
            info.Width,
            info.Height,
            info.FrameCount,
            info.CurrentFrame,
            info.FpsNum,
            info.FpsDen,
            info.HasAlpha != 0,
            info.AudioTrackCount,
            info.ActiveAudioTrack,
            info.AudioSampleRate,
            info.AudioChannels,
            info.AudioBitsPerSample,
            info.AudioMaxPacketSize);
    }

    public bool DecodeNextFrame(Span<byte> rgbaBuffer, Span<byte> pcmBuffer, out int pcmBytesWritten)
    {
        using var use = Use();
        nuint pcmBytes = 0;
        int eof = 0;
        fixed (byte* rgbaPtr = rgbaBuffer)
        fixed (byte* pcmPtr = pcmBuffer)
        {
            Call.Check(RadicleNative.Bk2DecoderDecodeNextFrame(
                use.Pointer,
                rgbaPtr,
                (nuint)rgbaBuffer.Length,
                pcmBuffer.IsEmpty ? null : pcmPtr,
                (nuint)pcmBuffer.Length,
                &pcmBytes,
                &eof));
        }
        pcmBytesWritten = checked((int)pcmBytes);
        return eof == 0;
    }

    public bool DecodeNextFrame(Span<byte> rgbaBuffer) =>
        DecodeNextFrame(rgbaBuffer, Span<byte>.Empty, out _);

    public void SeekFrame(uint frameIndex)
    {
        using var use = Use();
        Call.Check(RadicleNative.Bk2DecoderSeek(use.Pointer, frameIndex));
    }

    public void Dispose() => _handle.Dispose();
}
