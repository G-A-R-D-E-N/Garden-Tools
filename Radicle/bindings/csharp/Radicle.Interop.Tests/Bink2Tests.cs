using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class Bink2Tests
{
    private static byte[] MakeBk2(
        byte revision,
        uint width,
        uint height,
        uint fpsNum,
        uint fpsDen,
        uint flags,
        (uint MaxDecoded, ushort SampleRate, ushort Flags, uint TrackId)[] tracks,
        byte[][] frames,
        bool[] keyframes)
    {
        var bytes = new List<byte>();
        bytes.Add((byte)'K');
        bytes.Add((byte)'B');
        bytes.Add((byte)'2');
        bytes.Add(revision);
        void AddU16(ushort v)
        {
            bytes.Add((byte)(v & 0xFF));
            bytes.Add((byte)((v >> 8) & 0xFF));
        }
        void AddU32(uint v)
        {
            bytes.Add((byte)(v & 0xFF));
            bytes.Add((byte)((v >> 8) & 0xFF));
            bytes.Add((byte)((v >> 16) & 0xFF));
            bytes.Add((byte)((v >> 24) & 0xFF));
        }

        AddU32(0);
        AddU32((uint)frames.Length);
        uint maxFrame = 0;
        foreach (var f in frames)
        {
            if (f.Length > maxFrame) maxFrame = (uint)f.Length;
        }
        AddU32(maxFrame);
        AddU32((uint)frames.Length);
        AddU32(width);
        AddU32(height);
        AddU32(fpsNum);
        AddU32(fpsDen);
        AddU32(flags);
        AddU32((uint)tracks.Length);
        if (revision is (byte)'i' or (byte)'j' or (byte)'k' or (byte)'n')
        {
            AddU32(0);
        }
        foreach (var t in tracks) AddU32(t.MaxDecoded);
        foreach (var t in tracks)
        {
            AddU16(t.SampleRate);
            AddU16(t.Flags);
        }
        foreach (var t in tracks) AddU32(t.TrackId);

        var tableOffset = bytes.Count;
        for (var i = 0; i <= frames.Length; ++i) AddU32(0);

        var output = bytes.ToArray();
        var stream = new List<byte>(output);
        for (var i = 0; i < frames.Length; ++i)
        {
            while ((stream.Count & 3) != 0) stream.Add(0);
            var pos = (uint)stream.Count;
            var entry = pos | (keyframes[i] ? 1u : 0u);
            WriteU32(stream, tableOffset + i * 4, entry);
            stream.AddRange(frames[i]);
        }
        while ((stream.Count & 3) != 0) stream.Add(0);
        WriteU32(stream, tableOffset + frames.Length * 4, (uint)stream.Count);
        WriteU32(stream, 4, (uint)(stream.Count - 8));
        return stream.ToArray();
    }

    private static void WriteU32(List<byte> bytes, int offset, uint value)
    {
        bytes[offset] = (byte)(value & 0xFF);
        bytes[offset + 1] = (byte)((value >> 8) & 0xFF);
        bytes[offset + 2] = (byte)((value >> 16) & 0xFF);
        bytes[offset + 3] = (byte)((value >> 24) & 0xFF);
    }

    [Fact]
    public void ReadsContainerHeaderTracksAndFramesAndGuardsDispose()
    {
        var bk2 = MakeBk2(
            (byte)'g',
            1920,
            1080,
            24000,
            1001,
            0x00100010u,
            new[] { (154624u, (ushort)48000, (ushort)0x7000, 0u) },
            new[] { new byte[] { 1, 2, 3, 4 }, new byte[] { 5, 6, 7, 8 } },
            new[] { true, false });

        var headerOnly = Bink2Container.ReadInfo(bk2);
        Assert.Equal("KB2g", headerOnly.Signature);
        Assert.Equal(1920u, headerOnly.Width);
        Assert.Equal(1080u, headerOnly.Height);
        Assert.Equal(2u, headerOnly.FrameCount);
        Assert.True(headerOnly.HasAlpha);
        Assert.Equal(1u, headerOnly.AudioTrackCount);

        using var container = Bink2Container.Open(bk2);
        Assert.Equal("KB2g", container.Info.Signature);
        Assert.Single(container.AudioTracks);
        Assert.Equal(48000, container.AudioTracks[0].SampleRate);
        Assert.Equal((ushort)2, container.AudioTracks[0].Channels);
        Assert.True(container.AudioTracks[0].UsesDct);
        Assert.Equal(2, container.Frames.Count);
        Assert.True(container.Frames[0].IsKeyframe);
        Assert.Equal(4u, container.Frames[0].Size);
        Assert.False(container.Frames[1].IsKeyframe);
        Assert.Equal(4u, container.Frames[1].Size);

        container.Dispose();
        Assert.Throws<ObjectDisposedException>(() => _ = container.Info);
    }

    [Fact]
    public void ReadsFileInfoFromDiskAndRejectsInvalidBytes()
    {
        var bk2 = MakeBk2(
            (byte)'g',
            640,
            360,
            30,
            1,
            0x10u,
            Array.Empty<(uint, ushort, ushort, uint)>(),
            new[] { new byte[] { 9, 8, 7, 6 } },
            new[] { true });

        var temp = Path.Combine(Path.GetTempPath(), $"radicle_bk2_{Guid.NewGuid():N}.bk2");
        File.WriteAllBytes(temp, bk2);
        try
        {
            var info = Bink2Container.ReadFileInfo(temp);
            Assert.Equal(640u, info.Width);
            Assert.Equal(360u, info.Height);
            Assert.Equal(0u, info.AudioTrackCount);

            using var container = Bink2Container.OpenFile(temp);
            Assert.Single(container.Frames);
            Assert.Equal(4u, container.Frames[0].Size);
        }
        finally
        {
            File.Delete(temp);
        }

        var parseEx = Assert.Throws<RadicleException>(() => Bink2Container.ReadInfo(new byte[64]));
        Assert.Equal(Status.ParseError, parseEx.Status);

        var ioEx = Assert.Throws<RadicleException>(() => Bink2Container.ReadFileInfo(temp));
        Assert.Equal(Status.IoError, ioEx.Status);
    }

    [Fact]
    public void ReportsMissingBink2RuntimeGracefully()
    {
        Assert.False(Bink2Decoder.IsRuntimeAvailable("nonexistent_bink2w64_missing.dll"));
        var bk2 = MakeBk2(
            (byte)'g',
            320,
            240,
            30,
            1,
            0u,
            Array.Empty<(uint, ushort, ushort, uint)>(),
            new[] { new byte[] { 1, 2 } },
            new[] { true });

        var ex = Assert.Throws<RadicleException>(() =>
            Bink2Decoder.OpenMemory(bk2, "nonexistent_bink2w64_missing.dll"));
        Assert.Equal(Status.NotFound, ex.Status);
    }

    [Fact]
    public void NativeDecoderDecodesSyntheticKb2gFromMemoryAndFileWithoutExternalDll()
    {
        var kfVideo = new byte[]
        {
            0x00, 0xC0, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00,
            0x53, 0x53, 0x00, 0x00, 0x53, 0x53, 0x00, 0x00,
        };
        var skipVideo = new byte[]
        {
            0x00, 0xC0, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        };
        var bk2 = MakeBk2(
            (byte)'g',
            32,
            128,
            30,
            1,
            0u,
            Array.Empty<(uint, ushort, ushort, uint)>(),
            new[] { kfVideo, skipVideo },
            new[] { true, false });

        using (var decoder = Bink2Decoder.OpenMemoryNative(bk2))
        {
            var info = decoder.GetInfo();
            Assert.Equal(32u, info.Width);
            Assert.Equal(128u, info.Height);
            Assert.Equal(2u, info.FrameCount);
            Assert.Equal(30u, info.FpsNum);
            Assert.Equal(1u, info.FpsDen);
            Assert.Equal(-1, info.ActiveAudioTrack);

            var rgba0 = new byte[info.RgbaByteSize];
            var rgba1 = new byte[info.RgbaByteSize];
            Assert.True(decoder.DecodeNextFrame(rgba0));
            Assert.Equal((byte)255, rgba0[3]);
            Assert.True(decoder.DecodeNextFrame(rgba1));
            Assert.Equal(rgba0, rgba1);
            Assert.False(decoder.DecodeNextFrame(rgba1));

            decoder.SeekFrame(0);
            Assert.True(decoder.DecodeNextFrame(rgba1));
            Assert.Equal(rgba0, rgba1);
        }

        var temp = Path.Combine(Path.GetTempPath(), $"radicle_bk2_native_{Guid.NewGuid():N}.bk2");
        File.WriteAllBytes(temp, bk2);
        try
        {
            using var fileDecoder = Bink2Decoder.OpenFileNative(temp);
            var rgba = new byte[fileDecoder.GetInfo().RgbaByteSize];
            Assert.True(fileDecoder.DecodeNextFrame(rgba));
            Assert.Equal((byte)255, rgba[3]);
        }
        finally
        {
            File.Delete(temp);
        }

        Assert.Throws<ArgumentException>(() => Bink2Decoder.OpenMemoryNative(ReadOnlySpan<byte>.Empty));
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => Bink2Decoder.OpenMemoryNative(new byte[64])).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => Bink2Decoder.OpenFileNative(temp)).Status);
    }

    [DataFileFact("Video/GameIntro_V3_B.bk2", "../bink2w64.dll")]
    public void DecodesInstalledGameIntroWhenFo4DataDirAndRuntimeArePresent()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR")!;
        var intro = Path.Combine(dataDir, "Video", "GameIntro_V3_B.bk2");
        var dll = Path.Combine(Path.GetDirectoryName(dataDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)) ?? "", "bink2w64.dll");
        Assert.True(Bink2Decoder.IsRuntimeAvailable(dll));

        using var decoder = Bink2Decoder.OpenFile(intro, dll, 0);
        var info = decoder.GetInfo();
        Assert.Equal(1920u, info.Width);
        Assert.Equal(1080u, info.Height);
        Assert.Equal(262u, info.FrameCount);
        Assert.Equal(48000u, info.AudioSampleRate);
        Assert.Equal((ushort)2, info.AudioChannels);

        var rgba = new byte[info.RgbaByteSize];
        var pcm = new byte[info.AudioMaxPacketSize];
        Assert.True(decoder.DecodeNextFrame(rgba, pcm, out var pcmBytes));
        Assert.True(pcmBytes > 0);
        Assert.Equal((byte)255, rgba[3]);
    }
}

public class LipMorphTests
{
    private static byte[] BuildTri(int vertices, float[] positions, (string Name, float Scale, short[] Raw)[] morphs)
    {
        using var stream = new MemoryStream();
        using var writer = new BinaryWriter(stream, Encoding.ASCII);
        writer.Write(Encoding.ASCII.GetBytes("FRTRI003"));
        writer.Write(vertices);
        writer.Write(1);
        writer.Write(0);
        writer.Write(0);
        writer.Write(0);
        writer.Write(vertices);
        writer.Write(1);
        writer.Write(morphs.Length);
        writer.Write(0);
        writer.Write(0);
        for (var i = 0; i < 4; i++) writer.Write(0);
        foreach (var value in positions) writer.Write(value);
        for (var i = 0; i < 3; i++) writer.Write(0);
        for (var i = 0; i < vertices * 2; i++) writer.Write(0.5f);
        for (var i = 0; i < 3; i++) writer.Write(0);
        foreach (var morph in morphs)
        {
            writer.Write(morph.Name.Length + 1);
            writer.Write(Encoding.ASCII.GetBytes(morph.Name));
            writer.Write((byte)0);
            writer.Write(morph.Scale);
            foreach (var raw in morph.Raw) writer.Write(raw);
        }
        return stream.ToArray();
    }

    private static byte[] SampleTri() => BuildTri(
        2,
        new float[] { 0, 0, 0, 1, 2, 3 },
        new[]
        {
            ("JawOpen", 0.001f, new short[] { 0, -1000, -2000, 0, 500, 1000 }),
            ("Pucker", 0.5f, new short[] { 1, 2, 3, 4, 5, 6 }),
        });

    [Fact]
    public void ReadsCountsAndMorphNames()
    {
        using var tri = TriMorphFile.Read(SampleTri());
        Assert.Equal(2, tri.VertexCount);
        Assert.Equal(1, tri.TriangleCount);
        Assert.Equal(new[] { "JawOpen", "Pucker" }, tri.MorphNames);
        Assert.Equal(1, tri.IndexOf("Pucker"));
        Assert.Equal(-1, tri.IndexOf("Nope"));
    }

    [Fact]
    public void ReturnsPositionsAndDeltasInTheEngineFrame()
    {
        using var tri = TriMorphFile.Read(SampleTri());
        Assert.Equal(new float[] { 0, 0, 0, 1, 3, -2 }, tri.Positions(1f));
        var deltas = tri.Deltas(0, 1f);
        Assert.Equal(6, deltas.Length);
        Assert.Equal(1f, deltas[2], 4);
        Assert.Equal(1f, deltas[4], 4);
        Assert.Equal(-0.5f, deltas[5], 4);
        Assert.Equal(1f / 69.99125f, tri.Positions()[3], 6);
    }

    [Fact]
    public void ReadsTriBytesThatCameOutOfAnArchiveRead()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Meshes.ba2", Ba2Writer.General((@"Meshes\Actors\Character\CharacterAssets\BaseMaleHead.tri", SampleTri())));
        using var assets = AssetResolver.Open(null, new[] { archive });
        var bytes = assets.Read(@"Meshes\Actors\Character\CharacterAssets\BaseMaleHead.tri");
        Assert.NotNull(bytes);
        using var tri = TriMorphFile.Read(bytes);
        Assert.Equal(new[] { "JawOpen", "Pucker" }, tri.MorphNames);
        Assert.Equal(new float[] { 0, 0, 0, 1, 3, -2 }, tri.Positions(1f));
    }

    [Fact]
    public void RejectsBadInputAndBadIndices()
    {
        Assert.Throws<ArgumentException>(() => TriMorphFile.Read(ReadOnlySpan<byte>.Empty));
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => TriMorphFile.Read(new byte[16])).Status);
        using var tri = TriMorphFile.Read(SampleTri());
        Assert.Throws<ArgumentOutOfRangeException>(() => tri.Deltas(2));
        Assert.Throws<ArgumentOutOfRangeException>(() => tri.Deltas(-1));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => tri.Positions(-1f)).Status);
    }

    [Fact]
    public void UseAfterDisposeThrows()
    {
        var tri = TriMorphFile.Read(SampleTri());
        tri.Dispose();
        Assert.Throws<ObjectDisposedException>(() => tri.Positions());
        tri.Dispose();
    }

    [Fact]
    public void PhonemeNamesCoverTheFortyThreeSlots()
    {
        Assert.Equal(43, LipPhonemes.Count);
        Assert.Equal("IY", LipPhonemes.Name(0));
        Assert.Equal("SIL", LipPhonemes.Name(40));
        var names = new HashSet<string>();
        for (var slot = 0; slot < LipPhonemes.Count; slot++) names.Add(LipPhonemes.Name(slot));
        Assert.Equal(43, names.Count);
        Assert.Throws<ArgumentOutOfRangeException>(() => LipPhonemes.Name(43));
        Assert.Throws<ArgumentOutOfRangeException>(() => LipPhonemes.Name(-1));
    }

    [Fact]
    public void SlotMorphsMatchTheNativeTable()
    {
        var bilabial = LipPhonemes.MorphsFor(24);
        Assert.Single(bilabial);
        Assert.Equal("StickyLips", bilabial[0].Morph);
        Assert.Equal(1f, bilabial[0].Weight, 5);
        Assert.Empty(LipPhonemes.MorphsFor(40));
        var driven = 0;
        for (var slot = 0; slot < LipPhonemes.Count; slot++)
        {
            var morphs = LipPhonemes.MorphsFor(slot);
            if (morphs.Length != 0) driven++;
            foreach (var morph in morphs) Assert.InRange(morph.Weight, 0f, 1f);
        }
        Assert.Equal(40, driven);
        Assert.Throws<ArgumentOutOfRangeException>(() => LipPhonemes.MorphsFor(43));
        Assert.Throws<ArgumentOutOfRangeException>(() => LipPhonemes.MorphsFor(-1));
    }
}

public class SoundAudioTests
{
    private static byte[] Wav(int channels, int rate, int bits, byte[] samples)
    {
        var wav = new byte[44 + samples.Length];
        "RIFF"u8.CopyTo(wav);
        BinaryPrimitives.WriteUInt32LittleEndian(wav.AsSpan(4), (uint)(36 + samples.Length));
        "WAVEfmt "u8.CopyTo(wav.AsSpan(8));
        BinaryPrimitives.WriteUInt32LittleEndian(wav.AsSpan(16), 16);
        BinaryPrimitives.WriteUInt16LittleEndian(wav.AsSpan(20), 1);
        BinaryPrimitives.WriteUInt16LittleEndian(wav.AsSpan(22), (ushort)channels);
        BinaryPrimitives.WriteUInt32LittleEndian(wav.AsSpan(24), (uint)rate);
        BinaryPrimitives.WriteUInt32LittleEndian(wav.AsSpan(28), (uint)(rate * channels * bits / 8));
        BinaryPrimitives.WriteUInt16LittleEndian(wav.AsSpan(32), (ushort)(channels * bits / 8));
        BinaryPrimitives.WriteUInt16LittleEndian(wav.AsSpan(34), (ushort)bits);
        "data"u8.CopyTo(wav.AsSpan(36));
        BinaryPrimitives.WriteUInt32LittleEndian(wav.AsSpan(40), (uint)samples.Length);
        samples.CopyTo(wav.AsSpan(44));
        return wav;
    }

    [Fact]
    public void DecodesA16BitStereoWavAndWritesItBackIdentically()
    {
        var source = Wav(2, 22050, 16, new byte[] { 1, 2, 3, 4, 5, 6, 7, 8 });
        var sound = SoundAudio.Decode(source);
        Assert.Equal(SoundContainer.Wav, sound.Container);
        Assert.Equal(22050, sound.SampleRate);
        Assert.Equal(2, sound.Channels);
        Assert.Equal(16, sound.BitsPerSample);
        Assert.Equal(0, sound.BadPackets);
        Assert.Equal(2, sound.FrameCount);
        Assert.Equal(new byte[] { 1, 2, 3, 4, 5, 6, 7, 8 }, sound.Pcm);
        Assert.Equal(source, sound.ToWav());
    }

    [Fact]
    public void KeepsEightBitSamplesAndReducesTwentyFourBitToSixteen()
    {
        var eight = SoundAudio.Decode(Wav(1, 11025, 8, new byte[] { 0, 128, 255 }));
        Assert.Equal(8, eight.BitsPerSample);
        Assert.Equal(new byte[] { 0, 128, 255 }, eight.Pcm);

        var wide = SoundAudio.Decode(Wav(1, 44100, 24, new byte[] { 1, 2, 3, 0x11, 0x12, 0x13 }));
        Assert.Equal(16, wide.BitsPerSample);
        Assert.Equal(new byte[] { 2, 3, 0x12, 0x13 }, wide.Pcm);
        Assert.Equal(2, wide.FrameCount);
    }

    [Fact]
    public void RejectsEmptyAndUnknownBytes()
    {
        Assert.Throws<ArgumentException>(() => SoundAudio.Decode(ReadOnlySpan<byte>.Empty));
        Assert.Throws<RadicleException>(() => SoundAudio.Decode(new byte[] { 1, 2, 3, 4, 5, 6, 7, 8 }));
    }

    [Fact]
    public void ReadResolvesALooseFileByStemFallbackAndAnswersNullWhenNothingMatches()
    {
        using var temp = new TempDirectory();
        temp.Write(Path.Combine("sound", "fx", "ui", "a.wav"), Wav(1, 8000, 16, new byte[] { 9, 8, 7, 6 }));
        using var assets = AssetResolver.Open(temp.Path, Array.Empty<string>());

        var found = SoundAudio.Read(assets, "ui\\a.xwm");
        Assert.NotNull(found);
        Assert.Equal("sound\\fx\\ui\\a.wav", found!.Path);
        Assert.Equal(8000, found.Sound.SampleRate);
        Assert.Equal(new byte[] { 9, 8, 7, 6 }, found.Sound.Pcm);

        Assert.Null(SoundAudio.Read(assets, "ui\\none.wav"));
    }

    [DataFileFact("Fallout4 - Sounds.ba2")]
    public void VanillaSoundsDecodeThroughTheResolverAsWavAndXwma()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR")!;
        var archivePath = Path.Combine(dataDir, "Fallout4 - Sounds.ba2");
        using var assets = AssetResolver.Open(dataDir, new[] { archivePath });
        string? wav = null, xwm = null;
        using (var archive = Ba2Archive.Open(archivePath))
        {
            foreach (var entry in archive.Entries)
            {
                if (wav is null && entry.Path.EndsWith(".wav", StringComparison.OrdinalIgnoreCase)) wav = entry.Path;
                if (xwm is null && entry.Path.EndsWith(".xwm", StringComparison.OrdinalIgnoreCase)) xwm = entry.Path;
                if (wav is not null && xwm is not null) break;
            }
        }
        Assert.NotNull(wav);
        Assert.NotNull(xwm);
        var plain = SoundAudio.Read(assets, "data\\" + wav);
        Assert.NotNull(plain);
        Assert.Equal(SoundContainer.Wav, plain!.Sound.Container);
        var compressed = SoundAudio.Read(assets, "data\\" + xwm![..^4] + ".wav");
        Assert.NotNull(compressed);
        Assert.Equal(SoundContainer.Xwma, compressed!.Sound.Container);
        foreach (var sound in new[] { plain.Sound, compressed.Sound })
        {
            Assert.InRange(sound.Channels, 1, 2);
            Assert.Contains(sound.BitsPerSample, new[] { 8, 16 });
            Assert.InRange(sound.SampleRate, 4000, 192000);
            Assert.NotEmpty(sound.Pcm);
        }
    }
}

public class XwmaAudioTests
{
    [Fact]
    public void RejectsBytesThatAreNotASoundContainer()
    {
        Assert.ThrowsAny<Exception>(() => XwmaAudio.Decode(new byte[] { 1, 2, 3, 4, 5, 6, 7, 8 }));
    }

    [Fact]
    public void RejectsAnEmptyBuffer()
    {
        Assert.Throws<ArgumentException>(() => XwmaAudio.Decode(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void WavHeaderDescribesThePcm()
    {
        var wav = new XwmaPcm(22050, 2, 0, new byte[16]).ToWav();
        Assert.Equal(60, wav.Length);
        Assert.Equal(22050u, BinaryPrimitives.ReadUInt32LittleEndian(wav.AsSpan(24)));
        Assert.Equal((ushort)2, BinaryPrimitives.ReadUInt16LittleEndian(wav.AsSpan(22)));
        Assert.Equal(16u, BinaryPrimitives.ReadUInt32LittleEndian(wav.AsSpan(40)));
        Assert.Equal(52u, BinaryPrimitives.ReadUInt32LittleEndian(wav.AsSpan(4)));
    }
}
