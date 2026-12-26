using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;
using NativeStatus = Radicle.Interop.Native.Status;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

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

    [Fact]
    public void SaveAnalyzeAndCleanerDoorwaysOperateOnBytesAndFiles()
    {
        var raw = DirtySave();
        var health = SaveHealthReport.Analyze(raw, ActivePlugins, ValidCosave());
        Assert.Equal(Radicle.Interop.Native.F4seCosaveStatus.Valid, health.F4seStatus);
        Assert.Equal(77u, health.SaveNumber);
        Assert.Equal(1u, health.MissingPluginCount);

        var request = new SaveCleanRequest(
            PurgeUnattachedInstances: true,
            PurgeUndefinedElements: true,
            PurgeOrphanChangeForms: true,
            ActivePlugins: ActivePlugins);
        var preview = SaveCleaner.Preview(raw, request);
        Assert.True(preview.DryRun);
        Assert.Equal((nuint)raw.Length, preview.OriginalSize);

        var applied = SaveCleaner.Apply(raw, request);
        Assert.False(applied.Summary.DryRun);
        Assert.NotEmpty(applied.Bytes);

        var directory = TempDirectory();
        try
        {
            var src = Path.Combine(directory, "In.fos");
            var dst = Path.Combine(directory, "Out.fos");
            File.WriteAllBytes(src, raw);
            var fileSummary = SaveCleaner.ApplyFile(src, dst, request);
            Assert.False(fileSummary.DryRun);
            Assert.True(File.Exists(dst));
        }
        finally { Directory.Delete(directory, recursive: true); }
    }

    [Fact]
    public void DisposedSavedMapMarkersThrowObjectDisposedException()
    {
        var markers = SavedMapMarkers.Open(DirtySave());
        var handle = (System.Runtime.InteropServices.SafeHandle)markers.GetType()
            .GetFields(System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)
            .Single(f => typeof(System.Runtime.InteropServices.SafeHandle).IsAssignableFrom(f.FieldType))
            .GetValue(markers)!;
        var added = false;
        handle.DangerousAddRef(ref added);

        markers.Dispose();

        Assert.True(added);
        Assert.False(handle.IsClosed);
        handle.DangerousRelease();
        Assert.True(handle.IsClosed);
        markers.Dispose();
        Assert.Throws<ObjectDisposedException>(() => markers.Count);
        Assert.Throws<ObjectDisposedException>(() => markers.At(0));
        Assert.Throws<ObjectDisposedException>(() => markers.TryLookup(1u, out _));
        Assert.Throws<ObjectDisposedException>(() => markers.ReadAll());
    }

    [Fact]
    public void GameIniTypedAndMergeDoorwaysWork()
    {
        using var ini = GameIni.Create();
        Assert.Equal(0, ini.SectionCount);
        Assert.Equal(0, ini.EntryCount);

        ini.Merge("[General]\nsName=Vault\niCount=42\nfScale=1.5\nbEnabled=1\n");
        Assert.Equal(1, ini.SectionCount);
        Assert.Equal(4, ini.EntryCount);
        Assert.Equal("Vault", ini.Get("General", "sName"));
        Assert.Equal(42L, ini.GetInt("General", "iCount"));
        Assert.Equal(1.5, ini.GetFloat("General", "fScale"));
        Assert.True(ini.GetBool("General", "bEnabled"));
        Assert.Null(ini.GetInt("General", "missing"));

        using var parsed = GameIni.Parse("[Display]\nbFull Screen=0\n");
        Assert.False(parsed.GetBool("Display", "bFull Screen"));
    }

    [Fact]
    public void F4seBindingsEmitAndRoundTripReturnJson()
    {
        const string sample = """{"name":"Demo","papyrusScript":"DemoScript","functions":[]}""";
        var emitted = F4seBindings.Emit(sample);
        Assert.Contains("success", emitted);
        var roundTrip = F4seBindings.RoundTrip(sample);
        Assert.Contains("roundTrip", roundTrip);
    }

    [Fact]
    public void XrmgAndNavcSchemaRowsReadThroughRecordFields()
    {
        using var temp = new TempDirectory();
        var navc = Bytes.F32(10f, 20f, 30f, 0.25f, 0.5f, 0.75f, 1.0f).Concat(Bytes.U32(1u)).ToArray();
        var path = temp.Write("NavcXrmg.esp", PluginWriter.Build(0, Array.Empty<string>(),
            PluginWriter.Top("REFR", new Rec("REFR", 0x800, new[]
            {
                ("XRMG", Bytes.U32(0x801u)),
                ("NAVC", navc),
            }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var rec = env.Winner(new FormKey("NavcXrmg.esp", 0x800))!.Value;
        Assert.Equal("10", env.GetScalar(rec, "REFR\\NavcutBoundsX"));
        Assert.Equal("20", env.GetScalar(rec, "REFR\\NavcutBoundsY"));
        Assert.Equal("30", env.GetScalar(rec, "REFR\\NavcutBoundsZ"));
        Assert.Equal("1", env.GetScalar(rec, "REFR\\NavcutPrimitiveType"));
        Assert.Equal("000801:NavcXrmg.esp", env.GetField(rec, "REFR\\RoomGroup"));
    }
}

public class LoadOrderTests
{
    [Fact]
    public void ReadsPluginListAndCccWithBomKeptCrlfCommentsAndDuplicates()
    {
        using var temp = new TempDirectory();
        var list = temp.Write("plugins.txt", Encoding.UTF8.GetBytes("\uFEFF*Base.esm\r\n# comment\r\nx\r\nMod.esp\r\n*mod.esp\r\n"));
        var ccc = temp.Write("Fallout4.ccc", Encoding.UTF8.GetBytes("\uFEFFcc_b.esl \r\n\r\ncc_a.esl\n"));

        Assert.Equal(new[] { new PluginListEntry("ï»¿*Base.esm", false, 1), new PluginListEntry("x", false, 3), new PluginListEntry("Mod.esp", true, 4) },
                     LoadOrderFiles.ReadPluginList(list).ToArray());
        Assert.Equal(new[] { "ï»¿cc_b.esl ", "cc_a.esl" }, LoadOrderFiles.ReadCcc(ccc).ToArray());
    }

    [Fact]
    public void ReadPluginListSkipsNamesWithControlCharactersWithoutThrowing()
    {
        using var temp = new TempDirectory();
        var list = temp.Write("plugins.txt", Encoding.ASCII.GetBytes("*Good.esp\r\n*Bad\tName.esp\r\nLast.esp\r\n"));

        Assert.Equal(new[] { new PluginListEntry("Good.esp", true, 1), new PluginListEntry("Last.esp", false, 3) },
                     LoadOrderFiles.ReadPluginList(list).ToArray());
    }

    [Fact]
    public void ReadPluginListSplitsTrailingTabFieldsFromTheRight()
    {
        using var temp = new TempDirectory();
        var comments = string.Concat(Enumerable.Repeat("# note\r\n", 10));
        var list = temp.Write("plugins.txt", Encoding.ASCII.GetBytes(comments + "*Mod With Spaces.esp\r\nLate.esp\r\n"));

        Assert.Equal(new[] { new PluginListEntry("Mod With Spaces.esp", true, 11), new PluginListEntry("Late.esp", false, 12) },
                     LoadOrderFiles.ReadPluginList(list).ToArray());
    }

    [Fact]
    public void AssemblesOfficialThenCccThenPluginListWithHoistAndChecks()
    {
        using var temp = new TempDirectory();
        var data = Path.Combine(temp.Path, "Data");
        temp.Write("Data/Fallout4.esm", Build(0x1, System.Array.Empty<string>()));
        temp.Write("Data/DLCRobot.esm", Build(0x1, new[] { "Fallout4.esm" }));
        temp.Write("Data/cc_a.esl", Build(0, System.Array.Empty<string>()));
        temp.Write("Data/Mod.esp", Build(0, new[] { "DLCRobot.esm" }));
        var list = temp.Write("plugins.txt", Encoding.ASCII.GetBytes("*Mod.esp\r\n"));
        var ccc = temp.Write("Fallout4.ccc", Encoding.ASCII.GetBytes("cc_a.esl\r\nGone.esl\r\n"));

        var order = LoadOrderFiles.Assemble(data, list, ccc, OfficialTable.OgNg);

        Assert.False(order.Failed);
        Assert.Equal(new[] { "Fallout4.esm", "DLCRobot.esm", "cc_a.esl", "Mod.esp" },
                     order.Entries.Select(entry => entry.Name).ToArray());
        Assert.All(order.Entries, entry => Assert.True(entry.Checked));
        Assert.Contains(order.Findings, finding => finding.Code == "missing_file" && finding.Plugin == "Gone.esl");
    }

    [Fact]
    public void ReportsTooNewMasterAndSilentlyUncheckedTooNewPlugin()
    {
        using var temp = new TempDirectory();
        var data = Path.Combine(temp.Path, "Data");
        temp.Write("Data/Old.esp", Build(0, 1.5f, System.Array.Empty<string>(), System.Array.Empty<Node>()));
        temp.Write("Data/Child.esp", Build(0, 1.0f, new[] { "Old.esp" }, System.Array.Empty<Node>()));
        temp.Write("Data/Bad.esp", Build(0, 1.5f, System.Array.Empty<string>(), System.Array.Empty<Node>()));
        var list = temp.Write("plugins.txt", Encoding.ASCII.GetBytes("*Child.esp\r\n"));

        var tooNew = LoadOrderFiles.Assemble(data, list, null, OfficialTable.Ae);
        Assert.True(tooNew.Failed);
        Assert.Contains(tooNew.Findings, finding => finding.Code == "master_too_new" && finding.Plugin == "Child.esp");

        var list2 = temp.Write("plugins2.txt", Encoding.ASCII.GetBytes("*Bad.esp\r\n"));
        var uncheckedPlugin = LoadOrderFiles.Assemble(data, list2, null, OfficialTable.Ae);
        Assert.False(uncheckedPlugin.Failed);
        Assert.False(uncheckedPlugin.Entries.Single(entry => entry.Name == "Bad.esp").Checked);
        Assert.Contains(uncheckedPlugin.Findings, finding => finding.Code == "version_unchecked" && finding.Plugin == "Bad.esp");
    }

    [Fact]
    public void ActivePluginWithMissingMasterIsNeverCheckedAndMutualMastersAreReported()
    {
        using var temp = new TempDirectory();
        var data = Path.Combine(temp.Path, "Data");
        temp.Write("Data/Orphan.esp", Build(0, new[] { "Missing.esm" }));
        var list = temp.Write("plugins.txt", Encoding.ASCII.GetBytes("*Orphan.esp\r\n"));

        var orphan = LoadOrderFiles.Assemble(data, list, null, OfficialTable.OgNg);
        Assert.False(orphan.Failed);
        Assert.False(orphan.Entries.Single().Checked);

        temp.Write("Data/A.esm", Build(0x1, new[] { "B.esm" }));
        temp.Write("Data/B.esm", Build(0x1, new[] { "A.esm" }));
        var cycle = LoadOrderFiles.Assemble(data, null, null, OfficialTable.OgNg);
        Assert.True(cycle.Failed);
        Assert.Contains(cycle.Findings, finding => finding.Code == "hoist_cycle");
    }

    [Fact]
    public void ReadPluginListAndCccOfAMissingFileThrowIoError()
    {
        using var temp = new TempDirectory();
        var missing = Path.Combine(temp.Path, "none.txt");

        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => LoadOrderFiles.ReadPluginList(missing)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => LoadOrderFiles.ReadCcc(missing)).Status);
    }

    [Fact]
    public void AssembleRefusesANonDirectoryAndAnUnknownTable()
    {
        using var temp = new TempDirectory();
        var file = temp.Write("plain.txt", Encoding.ASCII.GetBytes("not a directory"));

        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => LoadOrderFiles.Assemble(file, null, null, OfficialTable.OgNg)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => LoadOrderFiles.Assemble(temp.Path, null, null, (OfficialTable)7)).Status);
    }

    [Fact]
    public void AssembleWithAMissingPluginListOrCccPathThrowsIoError()
    {
        using var temp = new TempDirectory();
        var missing = Path.Combine(temp.Path, "missing.txt");

        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => LoadOrderFiles.Assemble(temp.Path, missing, null, OfficialTable.Ae)).Status);
        Assert.Equal(Status.IoError, Assert.Throws<RadicleException>(() => LoadOrderFiles.Assemble(temp.Path, null, missing, OfficialTable.OgNg)).Status);
    }

    [Fact]
    public void ReadsMo2InstanceAndProfileFromAPortableFixture()
    {
        using var temp = new TempDirectory();
        temp.Write("ModOrganizer.ini", Encoding.UTF8.GetBytes("selected_profile=Test\r\nbase_directory=%BASE_DIR%\r\n"));
        temp.Write("Stock Folder/Data/Fallout4.esm", System.Array.Empty<byte>());
        temp.Write("profiles/Test/modlist.txt", Encoding.UTF8.GetBytes("+High\r\n-Off\r\n+Tools_separator\r\n"));
        temp.Write("profiles/Test/plugins.txt", Encoding.ASCII.GetBytes("*Mod.esp\r\n"));

        var instance = LoadOrderFiles.ReadMo2Instance(temp.Path);
        var profile = LoadOrderFiles.ReadMo2Profile(temp.Path, null);

        Assert.Equal("Test", instance.SelectedProfile);
        Assert.Equal(Path.Combine(temp.Path, "Stock Folder", "Data"), instance.DataDir);
        Assert.Equal(Path.Combine(temp.Path, "mods"), instance.ModsDir);
        Assert.Equal(new[] { new Mo2Mod("High", true, false), new Mo2Mod("Off", false, false), new Mo2Mod("Tools_separator", true, true) },
                     profile.ModsHighToLow);
        Assert.Equal(new[] { new PluginListEntry("Mod.esp", true, 1) }, profile.Plugins);
    }

    [Fact]
    public void ResolvesAssetRootsAndPluginPathsWithTheHigherModWinning()
    {
        using var temp = new TempDirectory();
        temp.Write("ModOrganizer.ini", Encoding.UTF8.GetBytes("base_directory=%BASE_DIR%\r\n"));
        temp.Write("profiles/Test/modlist.txt", Encoding.UTF8.GetBytes("+High\r\n+Low\r\n-Ghost\r\n"));
        temp.Write("profiles/Test/plugins.txt", Encoding.ASCII.GetBytes("*Shared.esp\r\n"));
        temp.Write("mods/Low/Shared.esp", System.Array.Empty<byte>());
        temp.Write("mods/High/Shared.esp", System.Array.Empty<byte>());
        temp.Write("mods/Ghost/Ghost.esp", System.Array.Empty<byte>());

        var roots = LoadOrderFiles.ReadMo2AssetRoots(temp.Path, "Test");
        var paths = LoadOrderFiles.ReadMo2PluginPaths(temp.Path, "Test");

        Assert.Equal(new[] { Path.Combine(temp.Path, "mods", "Low"), Path.Combine(temp.Path, "mods", "High"), Path.Combine(temp.Path, "overwrite") },
                     roots);
        Assert.Equal(new[] { "shared.esp" }, paths.Keys.ToArray());
        Assert.Equal(Path.Combine(temp.Path, "mods", "High", "Shared.esp"), paths["shared.esp"]);
        Assert.Equal(new[] { paths["shared.esp"] }, LoadOrderFiles.ReadMo2ActivePluginPaths(temp.Path, "Test", OfficialTable.OgNg));
    }

    [Fact]
    public void OfficialPluginsListsTheDlcMastersOfEachTable()
    {
        var ogNg = LoadOrderFiles.OfficialPlugins(OfficialTable.OgNg);
        var ae = LoadOrderFiles.OfficialPlugins(OfficialTable.Ae);

        Assert.Equal(7, ogNg.Count);
        Assert.Equal("DLCRobot.esm", ogNg[0]);
        Assert.Equal(ogNg, ae.Take(ogNg.Count).ToArray());
        Assert.Equal("DLCDummy10thAnniversary.esm", ae[^1]);
    }

    [Fact]
    public void DataPluginFilesListsOnlyPluginFilesAndTreatsAMissingFolderAsEmpty()
    {
        using var temp = new TempDirectory();
        foreach (var name in new[] { "Fallout4.esm", "zMod.ESP", "Light.esl", "Textures.ba2", "readme.txt" }) temp.Write(name, new byte[] { 1 });
        temp.Write("Nested/Inner.esp", new byte[] { 1 });

        Assert.Equal(new[] { "Fallout4.esm", "Light.esl", "zMod.ESP" }, LoadOrderFiles.DataPluginFiles(temp.Path).ToArray());
        Assert.Empty(LoadOrderFiles.DataPluginFiles(System.IO.Path.Combine(temp.Path, "absent")));
    }
}
