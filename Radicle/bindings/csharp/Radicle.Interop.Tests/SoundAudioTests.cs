using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using Radicle.Interop;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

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

    [Fact]
    public void VanillaSoundsDecodeThroughTheResolverAsWavAndXwma()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR");
        if (string.IsNullOrEmpty(dataDir)) return;
        var archivePath = Path.Combine(dataDir, "Fallout4 - Sounds.ba2");
        if (!File.Exists(archivePath)) return;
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

public class SoundRecordTests
{
    [Fact]
    public void MissingKindUsesValuesLayoutAndStrayFilenameFailsClosed()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Sound.esm", Build(1, Array.Empty<string>(), Top("SNDR",
            new Rec("SNDR", 0x800, new[] { ("LNAM", U32(0)), ("LNAM", U32(0x44332211)),
                ("BNAM", new byte[] { 0xF6, 5, 200, 3, 0x10, 0x27 }) }),
            new Rec("SNDR", 0x801, new[] { ("CNAM", U32(0x1EEF540A)), ("FNAM", U32(0x06000010)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var descriptor = env.SoundDescriptor(env.Winner(new FormKey("Sound.esm", 0x800))!.Value);
        Assert.Null(descriptor.Kind);
        Assert.Equal(new byte[] { 0x11, 0x22, 0x33, 0x44 }, descriptor.Controls);
        Assert.Equal(new SoundPlayback(-10, 5, 200, 3, 10000), descriptor.Playback);
        Assert.Throws<RadicleException>(() => env.SoundDescriptor(env.Winner(new FormKey("Sound.esm", 0x801))!.Value));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void MarkerAndStandardDescriptorExposeStoredValues(bool stackable)
    {
        using var temp = new TempDirectory();
        var repeat = F32(2.5f, 8f);
        if (stackable) repeat = repeat.Concat(new byte[] { 0x80 }).ToArray();
        var path = temp.Write("Sound.esm", Build(1, Array.Empty<string>(),
            Top("SNDR", new Rec("SNDR", 0x800, new[]
            {
                ("CNAM", U32(0x1EEF540A)), ("BNAM", new byte[] { 0xFE, 0xFD, 7, 9, 0x34, 0x12 }),
                ("LNAM", new byte[] { 0x11, 0x22, 0x33, 0x44 }), ("GNAM", U32(0x810)),
                ("SNAM", U32(0x811)), ("ONAM", U32(0x812)), ("ANAM", Z(@"sound\one.xwm")),
                ("ANAM", Z(@"sound\two.wav")),
            })), Top("SOUN", new Rec("SOUN", 0x801, new[] { ("SDSC", U32(0x800)), ("REPT", repeat) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        Record R(uint id) => env.Winner(new FormKey("Sound.esm", id))!.Value;
        var marker = env.SoundMarker(R(0x801));
        Assert.Equal(new FormKey("Sound.esm", 0x800), marker.Descriptor);
        Assert.Equal(2.5f, marker.Repeat!.MinTime);
        Assert.Equal(8f, marker.Repeat.MaxTime);
        Assert.Equal(stackable ? (byte?)0x80 : null, marker.Repeat.Stackable);
        var d = env.SoundDescriptor(env.Winner(marker.Descriptor!.Value)!.Value);
        Assert.Equal((uint?)0x1EEF540Au, d.Kind);
        Assert.Equal(new FormKey("Sound.esm", 0x810), d.Category);
        Assert.Equal(new FormKey("Sound.esm", 0x811), d.Alternate);
        Assert.Equal(new FormKey("Sound.esm", 0x812), d.OutputModel);
        Assert.Equal(new[] { @"sound\one.xwm", @"sound\two.wav" }, d.Files);
        Assert.Equal(new byte[] { 0x11, 0x22, 0x33, 0x44 }, d.Controls);
        Assert.Equal(new SoundPlayback(-2, -3, 7, 9, 0x1234), d.Playback);
        Assert.Null(d.BaseDescriptor);
        Assert.Empty(d.Descriptors);
        Assert.Empty(d.RateFiles);
    }

    [Fact]
    public void CompoundAndAutoWeaponExposeChildLinksAndRateFiles()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Sound.esm", Build(1, Array.Empty<string>(), Top("SNDR",
            new Rec("SNDR", 0x800, new[] { ("CNAM", U32(0x54651A43)), ("DNAM", U32(0x810)), ("DNAM", U32(0x811)) }),
            new Rec("SNDR", 0x801, new[]
            {
                ("CNAM", U32(0xED157AE3)), ("BNAM", U32(0x812)), ("ITMC", U32(1)),
                ("ITMS", Array.Empty<byte>()), ("INTV", U32(750)), ("FNAM", Z(@"sound\auto.xwm")),
                ("ITME", Array.Empty<byte>()),
            }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var compound = env.SoundDescriptor(env.Winner(new FormKey("Sound.esm", 0x800))!.Value);
        Assert.Equal(new FormKey?[] { new("Sound.esm", 0x810), new("Sound.esm", 0x811) }, compound.Descriptors);
        Assert.Null(compound.Playback);
        Assert.Null(compound.Controls);
        var weapon = env.SoundDescriptor(env.Winner(new FormKey("Sound.esm", 0x801))!.Value);
        Assert.Equal(new FormKey("Sound.esm", 0x812), weapon.BaseDescriptor);
        Assert.Equal(new SoundRateFile(750, @"sound\auto.xwm"), Assert.Single(weapon.RateFiles));
        Assert.Null(weapon.Playback);
    }

    [Fact]
    public void MusicAndFootstepsPreserveRawFlagsLinksAndCategoryOrder()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Sound.esm", Build(1, Array.Empty<string>(),
            Top("MUSC", new Rec("MUSC", 0x800, new[]
            {
                ("FNAM", U32(0x80000041)), ("PNAM", U32(0xABCD1234)), ("WNAM", F32(3.25f)), ("TNAM", U32(0x810, 0)),
            })), Top("FSTP", new Rec("FSTP", 0x801, new[] { ("DATA", U32(0x820)), ("ANAM", Z("FootLeft")) })),
            Top("FSTS", new Rec("FSTS", 0x802, new[]
            {
                ("XCNT", U32(1, 2, 0, 1, 1)), ("DATA", U32(0x815, 0x814, 0x812, 0x813, 0x811)),
            }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        Record R(uint id) => env.Winner(new FormKey("Sound.esm", id))!.Value;
        var music = env.MusicType(R(0x800));
        Assert.Equal(0x80000041u, music.Flags);
        Assert.Equal((ushort)0x1234, music.Priority);
        Assert.Equal((ushort)0xABCD, music.DuckingHundredths);
        Assert.Equal(3.25f, music.FadeDuration);
        Assert.Equal(new FormKey?[] { new("Sound.esm", 0x810), null }, music.Tracks);
        Assert.Equal(new Footstep(new("Sound.esm", 0x820), "FootLeft"), env.Footstep(R(0x801)));
        var set = env.FootstepSet(R(0x802));
        Assert.Equal(new FormKey("Sound.esm", 0x811), Assert.Single(set.Walking));
        Assert.Equal(new FormKey?[] { new("Sound.esm", 0x812), new("Sound.esm", 0x813) }, set.Running);
        Assert.Empty(set.Sprinting);
        Assert.Equal(new FormKey("Sound.esm", 0x814), Assert.Single(set.Sneaking));
        Assert.Equal(new FormKey("Sound.esm", 0x815), Assert.Single(set.Swimming));
    }

    [Fact]
    public void RadioWrappersCopyReceiverStrengthAndStationPlaylist()
    {
        static byte[] U16(params ushort[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();
        static byte[] Response(uint sound) => U32(0).Concat(new byte[] { 1 }).Concat(U32(sound))
            .Concat(new byte[] { 0 }).Concat(U16(0)).Concat(U32(uint.MaxValue, uint.MaxValue)).ToArray();
        using var temp = new TempDirectory();
        var path = temp.Write("Radio.esm", Build(1, Array.Empty<string>(),
            Top("ACTI",
                new Rec("ACTI", 0x810, new[]
                {
                    ("EDID", Z("Transmitter")), ("FULL", Z("Diamond City Radio")), ("MODL", Z(@"SetDressing\Radio01.nif")),
                    ("FNAM", U16(0x10)), ("RADR", U32(0x815)), ("SNAM", U32(0x816)), ("VNAM", U32(0x817)),
                    ("KNAM", U32(0x818)),
                }),
                new Rec("ACTI", 0x812, new[] { ("EDID", Z("Plain")) })),
            Top("REFR", new Rec("REFR", 0x811, new[]
            {
                ("NAME", U32(0x810)), ("XRDO", F32(98f, 500f, 1500f).Concat(U32(0)).ToArray()),
            })),
            Top("QUST", new Rec("QUST", 0x820, new[]
            {
                ("EDID", Z("Playlist")), ("FULL", Z("Diamond City Radio")),
                ("DNAM", U16(0x11).Concat(new byte[] { 50, 0 }).Concat(U32(0, 0)).ToArray()),
            })),
            Top("SCEN", new Rec("SCEN", 0x821, new[]
            {
                ("EDID", Z("RadioScene")), ("ANAM", U16(6)), ("ANAM", Array.Empty<byte>()), ("PNAM", U32(0x820)),
            })),
            Top("DIAL", new Rec("DIAL", 0x830, new[] { ("EDID", Z("Playlist")), ("QNAM", U32(0x820)) }),
                new Grp(0x830, 7, new Node[]
                {
                    new Rec("INFO", 0x831, new[]
                    {
                        ("ENAM", U16(2, 0)), ("ANAM", U32(0x840)), ("TRDA", Response(0x841)),
                        ("NAM1", Z("Hey everyone, this is Travis.")),
                    }),
                    new Rec("INFO", 0x832, new[] { ("ENAM", U16(2, 0)), ("TRDA", Response(0x842)), ("NAM1", Z("")) }),
                }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        FormKey K(uint id) => new("Radio.esm", id);
        Record R(uint id) => env.Winner(K(id))!.Value;

        var receiver = env.RadioReceiver(R(0x811));
        Assert.Equal(K(0x811), receiver.FormKey);
        Assert.Equal(K(0x810), receiver.BaseActivator);
        Assert.Equal("Diamond City Radio", receiver.Name.Text);
        Assert.Equal(NameKind.Inline, receiver.Name.Kind);
        Assert.Equal(@"SetDressing\Radio01.nif", receiver.Model);
        Assert.Equal(98f, receiver.Frequency);
        Assert.Equal(500f, receiver.MinWeakDistance);
        Assert.Equal(1500f, receiver.MaxWeakDistance);
        Assert.Equal(0u, receiver.RadioFlags);
        Assert.False(receiver.IgnoresDistanceChecks);
        Assert.True(receiver.IsRadioActivator);
        Assert.Equal(K(0x815), receiver.ReceiverSound);
        Assert.Equal(K(0x816), receiver.LoopingSound);
        Assert.Equal(K(0x817), receiver.ActivateSound);
        Assert.Equal(K(0x818), receiver.InteractionKeyword);
        Assert.Equal(1f, env.RadioSignalStrength(R(0x811), 250f));
        Assert.Equal(0.5f, env.RadioSignalStrength(R(0x811), 1000f));
        Assert.Equal(0f, env.RadioSignalStrength(R(0x811), 2000f));

        var plain = env.RadioReceiver(R(0x812));
        Assert.Null(plain.Frequency);
        Assert.Null(plain.ReceiverSound);
        Assert.False(plain.IsRadioActivator);
        Assert.Equal(0f, env.RadioSignalStrength(R(0x812), 0f));
        Assert.Throws<RadicleException>(() => env.RadioReceiver(R(0x820)));

        var station = env.RadioStation(R(0x820));
        Assert.Equal(K(0x820), station.Quest);
        Assert.Equal("Diamond City Radio", station.Name.Text);
        Assert.Equal((ushort)0x11, station.QuestFlags);
        Assert.Equal((byte)50, station.QuestPriority);
        Assert.Equal(1, station.TopicCount);
        Assert.Equal(1, station.RadioSceneCount);
        Assert.Equal(2, station.Lines.Count);
        var dj = station.Lines[0];
        Assert.Equal(K(0x830), dj.Topic);
        Assert.Equal(K(0x831), dj.Info);
        Assert.Equal(K(0x840), dj.Speaker);
        Assert.Equal(K(0x841), dj.Sound);
        Assert.Null(dj.SharedInfo);
        Assert.Null(dj.StartScene);
        Assert.Equal((ushort)2, dj.InfoFlags);
        Assert.Equal(0.0, dj.ResetHours!.Value);
        Assert.Equal(1, dj.ResponseCount);
        Assert.Equal(0, dj.ConditionCount);
        Assert.True(dj.IsDjCommentary);
        Assert.False(dj.IsMusicTrack);
        Assert.Equal("Hey everyone, this is Travis.", dj.FirstResponseText);
        var music = station.Lines[1];
        Assert.Equal(K(0x842), music.Sound);
        Assert.Null(music.Speaker);
        Assert.False(music.IsDjCommentary);
        Assert.True(music.IsMusicTrack);
        Assert.Null(music.FirstResponseText);
        Assert.Throws<RadicleException>(() => env.RadioStation(R(0x810)));
    }

    [Fact]
    public void MarkerResolvesThroughCompoundToEachStandardDescriptorsFiles()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Sound.esm", Build(1, Array.Empty<string>(),
            Top("SNDR",
                new Rec("SNDR", 0x800, new[] { ("CNAM", U32(0x54651A43)), ("DNAM", U32(0x810)), ("DNAM", U32(0x811)) }),
                new Rec("SNDR", 0x810, new[] { ("CNAM", U32(0x1EEF540A)), ("ANAM", Z(@"sound\one.xwm")) }),
                new Rec("SNDR", 0x811, new[] { ("CNAM", U32(0x1EEF540A)), ("ANAM", Z(@"sound\two.wav")) })),
            Top("SOUN", new Rec("SOUN", 0x801, new[] { ("SDSC", U32(0x800)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var marker = env.Winner(new FormKey("Sound.esm", 0x801))!.Value;
        Assert.Equal(new[] { @"sound\one.xwm", @"sound\two.wav" }, env.SoundFiles(marker));
    }

    [Fact]
    public void RateAndStandardChoosersFollowTheDeterministicRules()
    {
        var rates = new[] { new SoundRateFile(0, "zero.wav"), new SoundRateFile(420, "a.wav"), new SoundRateFile(540, "b.wav") };
        Assert.Equal((int?)1, RadicleEnvironment.SelectRateFileIndex(rates, 479));
        Assert.Equal((int?)2, RadicleEnvironment.SelectRateFileIndex(rates, 480));
        Assert.Equal((int?)2, RadicleEnvironment.SelectRateFileIndex(rates, 1000));
        Assert.Null(RadicleEnvironment.SelectRateFileIndex(new[] { new SoundRateFile(0, "zero.wav") }, 500));
        Assert.Equal(0, RadicleEnvironment.SelectStandardFileIndex(1, 0, null));
        Assert.Equal(0, RadicleEnvironment.SelectStandardFileIndex(1, 0, 0));
        Assert.Equal(1, RadicleEnvironment.SelectStandardFileIndex(3, 0, 0));
        Assert.Equal(0, RadicleEnvironment.SelectStandardFileIndex(3, 2, 2));
        Assert.Throws<RadicleException>(() => RadicleEnvironment.SelectStandardFileIndex(1, 1, null));
    }

    [Fact]
    public void DerivedControlsUseTheirBoundaryValues()
    {
        Assert.Equal(2.0, RadicleEnvironment.SoundFrequencyFactor(127));
        Assert.Equal(0.1, RadicleEnvironment.SoundFrequencyFactor(-100));
        Assert.True(RadicleEnvironment.SoundIsLooping(0x20));
        Assert.False(RadicleEnvironment.SoundIsLooping(0x40));
        Assert.Equal(1.0, RadicleEnvironment.SoundSidechainSend(255));
        Assert.Equal(1.0, RadicleEnvironment.SoundSmallRumbleSend(0x0F));
        Assert.Equal(1.0, RadicleEnvironment.SoundBigRumbleSend(0xF0));
    }
}

public class SoundAuthoringTests
{
    private const string Plugin = "Snd.esm";

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey Std = K(0x800), Comp = K(0x801), Auto = K(0x802), NoKind = K(0x803), Bare = K(0x804),
        Marker = K(0x805), Music = K(0x807), Step = K(0x808), Set = K(0x809), Must = K(0x812), Misc = K(0x814), Step2 = K(0x815);

    private static byte[] Source()
    {
        var edid = ("EDID", Z("Other"));
        return Build(1, Array.Empty<string>(),
            Top("SNDR",
                new Rec("SNDR", 0x800, new[] { ("EDID", Z("Std")), ("CNAM", U32(0x1EEF540A)), ("GNAM", U32(0x810)), ("ANAM", Z("a.wav")),
                    ("ANAM", Z("b.wav")), ("ONAM", U32(0x811)), ("LNAM", new byte[] { 1, 8, 2, 3 }), ("BNAM", new byte[] { 0xFE, 3, 50, 4, 0x10, 0x27 }) }),
                new Rec("SNDR", 0x801, new[] { ("EDID", Z("Comp")), ("CNAM", U32(0x54651A43)), ("DNAM", U32(0x800)), ("DNAM", U32(0x803)) }),
                new Rec("SNDR", 0x802, new[] { ("EDID", Z("Auto")), ("CNAM", U32(0xED157AE3)), ("BNAM", U32(0x800)), ("ITMC", U32(1)),
                    ("ITMS", Array.Empty<byte>()), ("INTV", U32(600)), ("FNAM", Z("r1.wav")), ("ITME", Array.Empty<byte>()) }),
                new Rec("SNDR", 0x803, new[] { ("EDID", Z("NoKind")), ("BNAM", new byte[6]) }),
                new Rec("SNDR", 0x804, new[] { ("EDID", Z("Bare")) })),
            Top("SOUN", new Rec("SOUN", 0x805, new[] { ("EDID", Z("Marker")), ("OBND", new byte[12]), ("SDSC", U32(0x800)),
                ("REPT", F32(1f, 2f).Concat(new byte[] { 1 }).ToArray()) })),
            Top("MUSC", new Rec("MUSC", 0x807, new[] { ("EDID", Z("Music")), ("FNAM", U32(0x41)), ("PNAM", new byte[] { 50, 0, 0, 0 }),
                ("WNAM", F32(3f)), ("TNAM", U32(0x812, 0)) })),
            Top("FSTP", new Rec("FSTP", 0x808, new[] { ("EDID", Z("Step")), ("DATA", U32(0x813)), ("ANAM", Z("Left")) }),
                new Rec("FSTP", 0x815, new[] { ("EDID", Z("Step2")), ("DATA", U32(0)), ("ANAM", Z("Right")) })),
            Top("FSTS", new Rec("FSTS", 0x809, new[] { ("EDID", Z("Set")), ("XCNT", U32(1, 2, 0, 1, 1)), ("DATA", U32(0x808, 0x808, 0x808, 0x815, 0x808)) })),
            Top("SNCT", new Rec("SNCT", 0x810, new[] { edid })),
            Top("SOPM", new Rec("SOPM", 0x811, new[] { edid })),
            Top("MUST", new Rec("MUST", 0x812, new[] { edid })),
            Top("IPDS", new Rec("IPDS", 0x813, new[] { edid })),
            Top("MISC", new Rec("MISC", 0x814, new[] { edid })));
    }

    private static Status Refusal(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Fact]
    public void StructureEditsAddRemoveFilesSetTheBaseLinkAndCreateRecords()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write(Plugin, Source()));
        var added = plugin.AddSoundFile(Std, "c.wav");
        plugin.SetSoundFile(Std, added, "d.wav");
        plugin.AddSoundFile(Bare, "e.wav");
        plugin.RemoveSoundFile(Bare, 0);
        Assert.Throws<RadicleException>(() => plugin.AddSoundBaseLink(Auto, Comp));
        plugin.RemoveSoundBaseLink(Auto);
        plugin.AddSoundBaseLink(Auto, Comp);
        var marker = plugin.CreateSoundRecord("SOUN", "NewMarker");
        var steps = plugin.CreateSoundRecord("FSTS", "NewSteps");
        Assert.Throws<RadicleException>(() => plugin.CreateSoundRecord("MISC", "Nope"));
        Assert.Throws<RadicleException>(() => plugin.AddSoundBaseLink(Std, Auto));
        Assert.Throws<RadicleException>(() => plugin.RemoveSoundBaseLink(Std));
        Assert.Throws<RadicleException>(() => plugin.RemoveSoundFile(Std, 99));
        Assert.Throws<ArgumentException>(() => plugin.AddSoundFile(Std, "a\0b"));
        var path = Path.Combine(temp.Path, "Saved.esp");
        plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        var descriptor = env.SoundDescriptor(env.Winner(new Radicle.Interop.FormKey("Saved.esp", 0x800))!.Value);
        Assert.Contains("d.wav", descriptor.Files);
        var autoDescriptor = env.SoundDescriptor(env.Winner(new Radicle.Interop.FormKey("Saved.esp", 0x802))!.Value);
        Assert.Equal(new Radicle.Interop.FormKey("Saved.esp", 0x801), autoDescriptor.BaseDescriptor);
        Assert.NotEqual(0u, marker.LocalId);
        Assert.NotEqual(0u, steps.LocalId);
    }

    [Fact]
    public void DescriptorFieldsFollowTheKindAndSurviveReload()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.SetScalar(Std, "SNDR\\FrequencyShift", "-10"));
        Assert.True(plugin.SetScalar(Std, "SNDR\\StaticAttenuation", "250"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetScalar(Std, "SNDR\\FrequencyShift", "128")));
        Assert.False(plugin.SetScalar(Auto, "SNDR\\Priority", "1"));
        Assert.True(plugin.SetScalar(NoKind, "SNDR\\Priority", "77"));
        Assert.True(plugin.SetFormLink(Auto, "SNDR\\BaseDescriptor", Comp));
        Assert.False(plugin.SetFormLink(Std, "SNDR\\BaseDescriptor", Comp));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Auto, "SNDR\\BaseDescriptor", null)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Std, "SNDR\\Category", Misc)));
        Assert.Equal(2, plugin.FieldCount(Comp, "SNDR\\Descriptors"));
        Assert.True(plugin.FormLinkListSet(Comp, "SNDR\\Descriptors", 1, Auto));
        Assert.Equal(2, plugin.FieldCount(Std, "SNDR\\Sounds"));
        Assert.True(plugin.SetString(Std, "SNDR\\Sounds", "sound\\c.xwm", 1));
        Assert.True(plugin.SetScalar(Auto, "SNDR\\RateOfFireRpm", "1200"));
        Assert.True(plugin.SetString(Auto, "SNDR\\RateOfFireFile", "sound\\fast.xwm"));
        Assert.True(plugin.AddSubrecord(Bare, "NNAM"));
        Assert.True(plugin.AddSubrecord(Bare, "LNAM"));
        Assert.True(plugin.SetString(Bare, "SNDR\\Notes", "note"));
        Assert.True(plugin.SetScalar(Bare, "SNDR\\Looping", "8"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Bare, "CNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Bare, "GNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Auto, "NNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Std, "BNAM")));
        Assert.True(plugin.RemoveSubrecord(Std, "ANAM", 0));
        var edited = plugin.ToBytes();
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var std = env.SoundDescriptor(env.Winner(Std)!.Value);
        Assert.Equal(new SoundPlayback(-10, 3, 50, 4, 250), std.Playback);
        Assert.Equal(new[] { "sound\\c.xwm" }, std.Files);
        var noKind = env.SoundDescriptor(env.Winner(NoKind)!.Value);
        Assert.Null(noKind.Kind);
        Assert.Equal((byte)77, noKind.Playback!.Priority);
        var auto = env.SoundDescriptor(env.Winner(Auto)!.Value);
        Assert.Equal(Comp, auto.BaseDescriptor);
        Assert.Equal(new SoundRateFile(1200, "sound\\fast.xwm"), Assert.Single(auto.RateFiles));
        Assert.Equal(Auto, env.SoundDescriptor(env.Winner(Comp)!.Value).Descriptors[1]);
        Assert.Equal(new byte[] { 0, 8, 0, 0 }, env.SoundDescriptor(env.Winner(Bare)!.Value).Controls);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
    }

    [Fact]
    public void MarkerMusicAndFootstepEditsRespectCountsAndRequiredEntries()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.SetScalar(Marker, "SOUN\\RepeatMaxTime", "9"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetScalar(Marker, "SOUN\\RepeatStackable", "2")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Marker, "SDSC")));
        Assert.True(plugin.SetScalar(Music, "MUSC\\Priority", "75"));
        Assert.Equal(2, plugin.FieldCount(Music, "MUSC\\Tracks"));
        Assert.True(plugin.SetFormLink(Music, "MUSC\\Tracks", null, 0));
        Assert.True(plugin.SetFormLink(Music, "MUSC\\Tracks", Must, 1));
        Assert.False(plugin.SetFormLink(Music, "MUSC\\Tracks", Must, 2));
        Assert.True(plugin.SetFormLink(Step, "FSTP\\ImpactDataSet", null));
        Assert.True(plugin.SetString(Step, "FSTP\\Tag", "FootRight"));
        Assert.Equal(5, plugin.FieldCount(Set, "FSTS\\Footsteps"));
        Assert.True(plugin.SetFormLink(Set, "FSTS\\Footsteps", Step2, 0));
        Assert.False(plugin.SetFormLink(Set, "FSTS\\Footsteps", Step2, 5));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Set, "FSTS\\Footsteps", null, 0)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Set, "DATA")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Set, "XCNT")));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var marker = env.SoundMarker(env.Winner(Marker)!.Value);
        Assert.Equal(new SoundRepeat(1f, 9f, 1), marker.Repeat);
        var music = env.MusicType(env.Winner(Music)!.Value);
        Assert.Equal((ushort)75, music.Priority);
        Assert.Equal(new Radicle.Interop.FormKey?[] { null, Must }, music.Tracks);
        Assert.Equal(new Footstep(null, "FootRight"), env.Footstep(env.Winner(Step)!.Value));
        var set = env.FootstepSet(env.Winner(Set)!.Value);
        Assert.Equal(Step2, Assert.Single(set.Swimming));
        Assert.Equal(Step2, set.Running[1]);
    }

    [Fact]
    public void CreateBuildsDescriptorsMusicFootstepsMarkersAndSets()
    {
        using var temp = new TempDirectory();
        var path = Path.Combine(temp.Path, "Created", Plugin);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        FormKey marker, set;
        using (var plugin = PluginFile.Create(Plugin))
        {
            var descriptor = plugin.CreateRecord("SNDR", "NewDescriptor");
            Assert.True(plugin.AddSubrecord(descriptor, "ANAM"));
            Assert.True(plugin.SetString(descriptor, "SNDR\\Sounds", "sound\\new.wav"));
            var music = plugin.CreateRecord("MUSC", "NewMusic");
            Assert.True(plugin.SetScalar(music, "MUSC\\FadeDuration", "2"));
            var step = plugin.CreateRecord("FSTP", "NewStep");
            Assert.True(plugin.SetString(step, "FSTP\\Tag", "Left"));
            marker = plugin.CreateRecord("SOUN", "NewMarker");
            set = plugin.CreateRecord("FSTS", "NewSet");
            Assert.NotEqual(0u, marker.LocalId);
            Assert.NotEqual(0u, set.LocalId);
            plugin.Write(path);
        }

        using var env = RadicleEnvironment.Load(new[] { path });
        var created = env.SoundDescriptor(env.Winner(K(0x800))!.Value);
        Assert.Null(created.Kind);
        Assert.Equal(new[] { "sound\\new.wav" }, created.Files);
        var createdMusic = env.MusicType(env.Winner(K(0x801))!.Value);
        Assert.Equal((0u, (ushort)50, (ushort)0, 2f),
            (createdMusic.Flags!.Value, createdMusic.Priority!.Value, createdMusic.DuckingHundredths!.Value, createdMusic.FadeDuration!.Value));
        Assert.Empty(createdMusic.Tracks);
        Assert.Equal(new Footstep(null, "Left"), env.Footstep(env.Winner(K(0x802))!.Value));
        Assert.NotNull(env.Winner(marker));
        Assert.NotNull(env.Winner(set));
    }
}

public class LipAnimationTests
{
    private const uint FlagsWithModifiers = 13;
    private const uint FlagsWithoutModifiers = 9;

    private static int ModifiersFor(uint flags) => (flags & 4) != 0 ? 17 : 0;

    private static float[] SampleGrid(int frames, int phonemes, int modifiers)
    {
        var slots = phonemes + modifiers;
        var grid = new float[frames * slots];
        grid[1 * slots + 2] = 0.5f;
        grid[2 * slots + 2] = 0.75f;
        grid[2 * slots + slots - 1] = -0.25f;
        grid[3 * slots + 0] = 1.0f;
        return grid;
    }

    private static byte[] EncodeLip(float[] grid, int frames, int preroll, uint flags, int phonemes)
    {
        var leading = 0;
        while (leading < grid.Length && grid[leading] == 0f) ++leading;

        var payload = new List<byte>();
        var zeros = 0;
        void Flush()
        {
            while (zeros != 0)
            {
                var run = Math.Min(zeros, 65535);
                payload.Add(0);
                payload.Add((byte)(run & 0xFF));
                payload.Add((byte)(run >> 8));
                zeros -= run;
            }
        }
        for (var cell = leading; cell < grid.Length; ++cell)
        {
            foreach (var value in BitConverter.GetBytes(grid[cell]))
            {
                if (value == 0)
                {
                    ++zeros;
                }
                else
                {
                    Flush();
                    payload.Add(value);
                }
            }
        }
        Flush();

        var header = new byte[24];
        BinaryPrimitives.WriteUInt32LittleEndian(header, 1);
        BinaryPrimitives.WriteUInt32LittleEndian(header.AsSpan(4), (uint)(grid.Length * 4 + 28));
        BinaryPrimitives.WriteUInt32LittleEndian(header.AsSpan(8), flags);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(12), (ushort)frames);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(14), 3);
        BinaryPrimitives.WriteInt32LittleEndian(header.AsSpan(16), preroll);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(20), (ushort)phonemes);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(22), (ushort)((leading << 2) | 3));
        var lip = new byte[header.Length + payload.Count];
        header.CopyTo(lip, 0);
        payload.CopyTo(lip, header.Length);
        return lip;
    }

    private static byte[] WrapFuz(byte[] lip)
    {
        var fuz = new byte[12 + lip.Length + 16];
        "FUZE"u8.CopyTo(fuz);
        BinaryPrimitives.WriteUInt32LittleEndian(fuz.AsSpan(4), 1);
        BinaryPrimitives.WriteUInt32LittleEndian(fuz.AsSpan(8), (uint)lip.Length);
        lip.CopyTo(fuz, 12);
        return fuz;
    }

    [Fact]
    public void DecodesABareLipBlockWithModifiers()
    {
        var grid = SampleGrid(5, 43, 17);
        var lip = LipAnimation.Decode(EncodeLip(grid, 5, -2, FlagsWithModifiers, 43));
        Assert.Equal(5, lip.FrameCount);
        Assert.Equal(-2, lip.PrerollFrames);
        Assert.Equal(43, lip.PhonemeCount);
        Assert.Equal(17, lip.ModifierCount);
        Assert.Equal(60, lip.SlotCount);
        Assert.Equal(grid, lip.Weights);
        Assert.Equal(0.75f, lip.Weight(2, 2));
        Assert.Equal(-0.25f, lip.Weight(2, 59));
        Assert.Equal(5.0 / 30.0, lip.DurationSeconds, 9);
    }

    [Fact]
    public void DecodesALipBlockWithoutModifiersWhenTheGestureFlagIsClear()
    {
        var grid = SampleGrid(5, 16, 0);
        var lip = LipAnimation.Decode(EncodeLip(grid, 5, -2, FlagsWithoutModifiers, 16));
        Assert.Equal(16, lip.PhonemeCount);
        Assert.Equal(0, lip.ModifierCount);
        Assert.Equal(16, lip.SlotCount);
        Assert.Equal(grid, lip.Weights);
        Assert.Equal(-0.25f, lip.Weight(2, 15));
    }

    [Theory]
    [InlineData(FlagsWithModifiers, 43)]
    [InlineData(FlagsWithoutModifiers, 16)]
    public void DecodesTheLipBlockOfAFuzContainer(uint flags, int phonemes)
    {
        var grid = SampleGrid(5, phonemes, ModifiersFor(flags));
        var lip = LipAnimation.Decode(WrapFuz(EncodeLip(grid, 5, -2, flags, phonemes)));
        Assert.Equal(ModifiersFor(flags), lip.ModifierCount);
        Assert.Equal(grid, lip.Weights);
    }

    [Fact]
    public void DecodeRefusesAFuzWhoseDeclaredLipSizeOverrunsTheContainer()
    {
        var lip = EncodeLip(SampleGrid(5, 16, 0), 5, 0, FlagsWithoutModifiers, 16);
        var lying = WrapFuz(lip);
        BinaryPrimitives.WriteUInt32LittleEndian(lying.AsSpan(8), (uint)lip.Length + 17u);
        Assert.Equal(Status.ParseError,
                     Assert.Throws<RadicleException>(() => LipAnimation.Decode(lying)).Status);
    }

    [Fact]
    public void WeightRejectsAnOutOfRangeCell()
    {
        var lip = LipAnimation.Decode(EncodeLip(SampleGrid(5, 3, 17), 5, 0, FlagsWithModifiers, 3));
        Assert.Throws<ArgumentOutOfRangeException>(() => lip.Weight(5, 0));
        Assert.Throws<ArgumentOutOfRangeException>(() => lip.Weight(0, 20));
        Assert.Throws<ArgumentOutOfRangeException>(() => lip.Weight(-1, 0));
    }

    [Fact]
    public void RejectsAnEmptyBuffer()
    {
        Assert.Throws<ArgumentException>(() => LipAnimation.Decode(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void RejectsBytesThatAreNotALip()
    {
        var error = Assert.Throws<RadicleException>(() => LipAnimation.Decode(new byte[32]));
        Assert.Equal(Status.ParseError, error.Status);
        Assert.Contains("lip version is not 1", error.Message);
    }

    [Fact]
    public void DecodesAnUncompressedSingleTrackLipBlock()
    {
        float[] track = [0f, 0.25f, 1f, 0.5f];
        var block = new byte[24 + track.Length * 4 + 1];
        BinaryPrimitives.WriteUInt32LittleEndian(block, 1);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(4), (uint)(block.Length - 12));
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(8), 8);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(12), (uint)track.Length);
        BinaryPrimitives.WriteInt32LittleEndian(block.AsSpan(16), -8);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(20), 1);
        for (var i = 0; i < track.Length; ++i) BinaryPrimitives.WriteSingleLittleEndian(block.AsSpan(24 + i * 4), track[i]);
        var lip = LipAnimation.Decode(WrapFuz(block));
        Assert.Equal(4, lip.FrameCount);
        Assert.Equal(-8, lip.PrerollFrames);
        Assert.Equal(1, lip.PhonemeCount);
        Assert.Equal(0, lip.ModifierCount);
        Assert.Equal(track, lip.Weights);
    }

    [Fact]
    public void RejectsMalformedTom3BlocksByName()
    {
        var block = EncodeLip(SampleGrid(5, 16, 0), 5, 0, FlagsWithoutModifiers, 16);
        "TOM3"u8.CopyTo(block);
        var error = Assert.Throws<RadicleException>(() => LipAnimation.Decode(block));
        Assert.Equal(Status.ParseError, error.Status);
        Assert.Contains("TOM3", error.Message);
    }

    private static byte[] EncodeTom3(int frames, int slots)
    {
        var block = new byte[24 + frames * slots * 4];
        "TOM3"u8.CopyTo(block);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(8), 12);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(12), (uint)frames);
        BinaryPrimitives.WriteUInt32LittleEndian(block.AsSpan(20), (uint)slots);
        for (var frame = 0; frame < frames; frame++)
            for (var slot = 0; slot < slots; slot++)
                BinaryPrimitives.WriteSingleLittleEndian(block.AsSpan(24 + (frame * slots + slot) * 4), slot < 49 ? (frame * 49 + slot) / 1000f : 30f);
        return block;
    }

    [Fact]
    public void DecodesTom3AsFaceMorphWeights()
    {
        var lip = LipAnimation.Decode(WrapFuz(EncodeTom3(2, 54)));
        Assert.Equal(2, lip.FrameCount);
        Assert.Equal(0, lip.PhonemeCount);
        Assert.Equal(0, lip.ModifierCount);
        Assert.Equal(LipFaceMorphs.Count, lip.FaceMorphCount);
        Assert.Equal(LipFaceMorphs.Count, lip.SlotCount);
        Assert.Equal(98, lip.Weights.Length);
        Assert.Equal(51 / 1000f, lip.Weight(1, 2));
        Assert.Throws<ArgumentOutOfRangeException>(() => lip.Weight(0, 49));
        Assert.Equal("BrowSqueeze", LipFaceMorphs.Name(0));
        Assert.Equal("JawOpen", LipFaceMorphs.Name(2));
        Assert.Equal("UprLipRollOut", LipFaceMorphs.Name(48));
        Assert.Throws<ArgumentOutOfRangeException>(() => LipFaceMorphs.Name(49));
    }

    [Fact]
    public void RejectsAPayloadThatMissesItsDeclaredGrid()
    {
        var block = EncodeLip(SampleGrid(5, 16, 0), 2, 0, FlagsWithoutModifiers, 16);
        var error = Assert.Throws<RadicleException>(() => LipAnimation.Decode(block));
        Assert.Equal(Status.ParseError, error.Status);
        Assert.Contains("longer than its declared frame grid", error.Message);
    }

    [Fact]
    public void FormatsVoicePathsWithDefaultsAndOverrides()
    {
        Assert.Equal("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\001649A2_1.fuz",
                     SoundPaths.FormatVoicePath("Fallout4.esm", "MaleEvenToned", 0x1649A2, 1));
        Assert.Equal("Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002DFDD_2.hkx",
                     SoundPaths.FormatVoicePath("DLCCoast.esm", "DLC03MaleDiMA", 0x2DFDD, 2, "English", "", "hkx"));
    }

    [Fact]
    public void FormatVoicePathRejectsBadArguments()
    {
        Assert.Throws<ArgumentNullException>(() => SoundPaths.FormatVoicePath(null!, "Voice", 1, 1));
        Assert.Equal(Status.InvalidArgument,
                     Assert.Throws<RadicleException>(() => SoundPaths.FormatVoicePath("Fallout4.esm", "A\\B", 1, 1)).Status);
        Assert.Equal(Status.InvalidArgument,
                     Assert.Throws<RadicleException>(() => SoundPaths.FormatVoicePath("Fallout4.esm", "Voice", 1, 0)).Status);
        Assert.Equal(Status.InvalidArgument,
                     Assert.Throws<RadicleException>(() => SoundPaths.FormatVoicePath("Fallout4.esm", "Voice", 1, 1, extension: "wav")).Status);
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

    [Fact]
    public void DecodesInstalledGameIntroWhenFo4DataDirAndRuntimeArePresent()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR");
        if (string.IsNullOrWhiteSpace(dataDir)) return;
        var intro = Path.Combine(dataDir, "Video", "GameIntro_V3_B.bk2");
        var dll = Path.Combine(Path.GetDirectoryName(dataDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)) ?? "", "bink2w64.dll");
        if (!File.Exists(intro) || !File.Exists(dll)) return;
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
