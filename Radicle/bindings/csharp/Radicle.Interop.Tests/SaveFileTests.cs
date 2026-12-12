using System;
using System.Collections.Generic;
using System.IO;
using Xunit;
using NativeStatus = Radicle.Interop.Native.Status;

namespace Radicle.Interop.Tests;

public class SaveFileTests
{
    private sealed class Buf
    {
        private readonly List<byte> _data = new();

        public int Length => _data.Count;

        public Buf U8(uint value) { _data.Add((byte)value); return this; }

        public Buf U16(uint value) { U8(value & 0xFF); return U8((value >> 8) & 0xFF); }

        public Buf U32(uint value) { U16(value & 0xFFFF); return U16(value >> 16); }

        public Buf U64(ulong value) { U32((uint)(value & 0xFFFFFFFF)); return U32((uint)(value >> 32)); }

        public Buf F32(float value) => U32(BitConverter.SingleToUInt32Bits(value));

        public Buf WString(string text)
        {
            U16((uint)text.Length);
            foreach (var ch in text) U8(ch);
            return this;
        }

        public Buf Ascii(string text)
        {
            foreach (var ch in text) U8(ch);
            return this;
        }

        public Buf Append(Buf other) { _data.AddRange(other._data); return this; }

        public void Patch(int offset, uint value)
        {
            for (var i = 0; i < 4; ++i) _data[offset + i] = (byte)(value >> (8 * i));
        }

        public byte[] ToArray() => _data.ToArray();
    }

    private const ulong Filetime = 0x01DD26F9A3BF2C30UL;

    private static byte PixelByte(int index) => (byte)(index * 7 + 1);

    private static byte[] HeaderSave(uint version = 15, uint width = 2, uint height = 3)
    {
        var header = new Buf().U32(version).U32(7).WString("Nora").U32(12).WString("Diamond City").WString("1d.2h.3m")
            .WString("HumanRace").U16(1).F32(12.5F).F32(300.0F).U64(Filetime).U32(width).U32(height);
        var list = new Buf().U8(2).WString("Fallout4.esm").WString("DLCRobot.esm").U16(1).WString("Mod.esl");
        var file = new Buf().Ascii("FO4_SAVEGAME").U32((uint)header.Length).Append(header);
        for (var i = 0; i < (int)(width * height * 4); ++i) file.U8(PixelByte(i));
        return file.U8(68).WString("1.10.984").U32((uint)list.Length).Append(list).ToArray();
    }

    private static Buf RichPapyrusSection()
    {
        var sec = new Buf();
        sec.U16(2U);
        var strings = new[] { "QuestScript", "Quest", "iStage", "Int", "MissingModScript", "<undefined>", "OnUpdate", "ActiveState" };
        sec.U32((uint)strings.Length);
        foreach (var s in strings) sec.WString(s);

        sec.U32(2U);
        sec.U32(0U);
        sec.U32(1U);
        sec.U32(1U);
        sec.U32(2U);
        sec.U32(3U);
        sec.U32(5U);
        sec.U32(1U);
        sec.U32(0U);

        sec.U32(3U);
        sec.U32(1001U);
        sec.U32(0U);
        sec.U16(1U);
        sec.U16(0U);
        sec.U8(0x40U);
        sec.U8(0x01U);
        sec.U8(0x23U);
        sec.U8(1U);

        sec.U32(1002U);
        sec.U32(0U);
        sec.U16(1U);
        sec.U16(0U);
        sec.U8(0x00U);
        sec.U8(0x00U);
        sec.U8(0x00U);
        sec.U8(0U);

        sec.U32(1003U);
        sec.U32(4U);
        sec.U16(1U);
        sec.U16(0U);
        sec.U8(0x40U);
        sec.U8(0x02U);
        sec.U8(0x00U);
        sec.U8(1U);

        sec.U32(2U);
        sec.U32(2001U);
        sec.U32(0U);
        sec.U16(0U);
        sec.U16(0U);
        sec.U8(0x40U);
        sec.U8(0x00U);
        sec.U8(0x10U);
        sec.U8(1U);

        sec.U32(2002U);
        sec.U32(4U);
        sec.U16(0U);
        sec.U16(0U);
        sec.U8(0x40U);
        sec.U8(0x00U);
        sec.U8(0x11U);
        sec.U8(1U);

        sec.U32(2U);
        sec.U32(3001U);
        sec.U8(3U);
        sec.U32(4U);

        sec.U32(3002U);
        sec.U8(1U);
        sec.U32(4U);
        sec.U32(2U);

        sec.U32(9000U);

        sec.U32(2U);
        sec.U32(77U);
        sec.U8(1U);
        sec.U8(0x01U);
        sec.U32(1U);
        sec.U32(2U);
        sec.U8(0U);
        sec.U8(0U);
        sec.U32(0U);
        sec.U32(6U);
        sec.U32(7U);
        sec.U32(12U);
        sec.U32(1001U);

        sec.U32(88U);
        sec.U8(1U);
        sec.U8(0x02U);
        sec.U32(1U);
        sec.U32(0U);
        sec.U8(0U);
        sec.U8(0U);
        sec.U32(4U);
        sec.U32(6U);
        sec.U32(7U);
        sec.U32(99U);
        sec.U32(1003U);

        sec.U32(0xAABBCCDDU);
        return sec;
    }

    private static byte[] DirtySave()
    {
        var header = new Buf().U32(15).U32(77).WString("Nora").U32(32).WString("Diamond City").WString("1d.2h.30m")
            .WString("HumanRace").U16(1).F32(1200.0F).F32(2500.0F).U64(Filetime).U32(1).U32(1);
        var plugins = new Buf().U8(2).WString("Fallout4.esm").WString("RemovedMod.esp").U16(1).WString("RemovedLight.esl");

        var file = new Buf().Ascii("FO4_SAVEGAME").U32((uint)header.Length).Append(header).U32(0x11223344U).U8(68)
            .WString("1.10.984").U32((uint)plugins.Length).Append(plugins);

        var locOffset = file.Length;
        for (var i = 0; i < 25; ++i) file.U32(0);

        var gd1Offset = (uint)file.Length;
        var globals = new Buf().U32(2).U8(0x40).U8(0x00).U8(0x3B).F32(12.0F).U8(0x00).U8(0x00).U8(0x01).F32(5.0F);
        file.U32(3).U32((uint)globals.Length).Append(globals);

        var gd2Offset = (uint)file.Length;
        file.U32(100).U32(2).U16(0xCAFE);

        var cfOffset = (uint)file.Length;
        void ChangeForm(uint b0, uint b1, uint b2, uint payload) =>
            file.U8(b0).U8(b1).U8(b2).U32(1).U8(15).U8(68).U8(2).U8(0).U8(payload).U8(payload);
        ChangeForm(0x40, 0x00, 0x14, 0xAA);
        ChangeForm(0x00, 0x00, 0x01, 0xBB);
        ChangeForm(0x00, 0x00, 0x02, 0xCC);

        var gd3Offset = (uint)file.Length;
        var papyrus = RichPapyrusSection();
        file.U32(1001).U32((uint)papyrus.Length).Append(papyrus);

        var formIdOffset = (uint)file.Length;
        file.U32(2).U32(0x01000800U).U32(0xFE000801U);

        var unk3Offset = (uint)file.Length;
        file.U32(0x55667788U);

        file.Patch(locOffset + 0, formIdOffset);
        file.Patch(locOffset + 4, unk3Offset);
        file.Patch(locOffset + 8, gd1Offset);
        file.Patch(locOffset + 12, gd2Offset);
        file.Patch(locOffset + 16, cfOffset);
        file.Patch(locOffset + 20, gd3Offset);
        file.Patch(locOffset + 24, 1);
        file.Patch(locOffset + 28, 1);
        file.Patch(locOffset + 32, 1);
        file.Patch(locOffset + 36, 3);
        return file.ToArray();
    }

    private static byte[] ValidCosave() =>
        new Buf().Ascii("F4SE").U32(1).U32(0x00070020U).U32(0x010A3D80U).U32(1).U32(0x54455354U).U32(1).U32(16)
            .U32(0x44415441U).U32(1).U32(4).U32(0x12345678U).ToArray();

    private static readonly string[] ActivePlugins = { "Fallout4.esm" };

    private static string TempDirectory() => Directory.CreateTempSubdirectory("radicle_save_file_").FullName;

    [Fact]
    public void ASaveHeaderReadsEveryFieldAndBothPluginLists()
    {
        var header = SaveHeader.Parse(HeaderSave());
        Assert.Equal(15u, header.Version);
        Assert.Equal(7u, header.SaveNumber);
        Assert.Equal("Nora", header.PlayerName);
        Assert.Equal(12u, header.Level);
        Assert.Equal("Diamond City", header.Location);
        Assert.Equal("1d.2h.3m", header.Playtime);
        Assert.Equal("HumanRace", header.Race);
        Assert.Equal((ushort)1, header.Sex);
        Assert.Equal(12.5F, header.CurrentXp);
        Assert.Equal(300.0F, header.RequiredXp);
        Assert.Equal(Filetime, header.Filetime);
        Assert.Equal(2u, header.ScreenshotWidth);
        Assert.Equal(3u, header.ScreenshotHeight);
        Assert.Equal((byte)68, header.FormVersion);
        Assert.Equal("1.10.984", header.GameVersion);
        Assert.Equal(new[] { "Fallout4.esm", "DLCRobot.esm" }, header.Plugins);
        Assert.Equal(new[] { "Mod.esl" }, header.LightPlugins);
        Assert.Equal(24, header.Screenshot.Length);
        for (var i = 0; i < header.Screenshot.Length; ++i) Assert.Equal(PixelByte(i), header.Screenshot[i]);
    }

    [Fact]
    public void ASaveHeaderThatIsNotASupportedSaveIsAParseError()
    {
        var garbage = Assert.Throws<RadicleException>(() => SaveHeader.Parse(new byte[64]));
        Assert.Equal(NativeStatus.ParseError, garbage.Status);
        Assert.Equal(NativeStatus.ParseError, Assert.Throws<RadicleException>(() => SaveHeader.Parse(ReadOnlySpan<byte>.Empty)).Status);
        var old = Assert.Throws<RadicleException>(() => SaveHeader.Parse(HeaderSave(version: 14)));
        Assert.Contains("unsupported save version 14", old.Message);
        var whole = HeaderSave();
        for (var length = 0; length < whole.Length; ++length)
            Assert.Equal(NativeStatus.ParseError, Assert.Throws<RadicleException>(() => SaveHeader.Parse(whole.AsSpan(0, length))).Status);
    }

    [Fact]
    public void AFileReportFindsTheCosaveAndCountsMissingPlugins()
    {
        var directory = TempDirectory();
        try
        {
            var save = Path.Combine(directory, "Save1.fos");
            Assert.Equal(NativeStatus.IoError, Assert.Throws<RadicleException>(() => SaveHealthReport.ReadFile(save)).Status);
            File.WriteAllBytes(save, DirtySave());

            var alone = SaveHealthReport.ReadFile(save, ActivePlugins);
            Assert.Equal(Radicle.Interop.Native.F4seCosaveStatus.Missing, alone.F4seStatus);
            Assert.Equal(77u, alone.SaveNumber);
            Assert.Equal(1u, alone.MissingPluginCount);
            Assert.Equal(1u, alone.MissingLightPluginCount);
            Assert.Equal(3u, alone.ChangeFormCount);
            Assert.Equal(2u, alone.GlobalVariableCount);

            File.WriteAllBytes(Path.Combine(directory, "Save1.f4se"), ValidCosave());
            var paired = SaveHealthReport.ReadFile(save, ActivePlugins);
            Assert.Equal(Radicle.Interop.Native.F4seCosaveStatus.Valid, paired.F4seStatus);
            Assert.Equal(1u, paired.F4sePluginCount);
            Assert.Equal(1u, paired.F4seChunkCount);
            Assert.Equal(0u, SaveHealthReport.ReadFile(save).MissingPluginCount);

            var cosave = Path.Combine(directory, "Save1.f4se");
            File.WriteAllBytes(cosave, new byte[] { 1, 2, 3 });
            Assert.Equal(Radicle.Interop.Native.F4seCosaveStatus.Corrupt, SaveHealthReport.ReadFile(save).F4seStatus);
        }
        finally { Directory.Delete(directory, recursive: true); }
    }
}
