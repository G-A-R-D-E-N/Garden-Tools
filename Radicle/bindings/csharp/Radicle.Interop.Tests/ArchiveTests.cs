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

public class ArchiveTests
{
    [Fact]
    public void ReadsArchivesWithGamePrecedenceAndArchivedStrings()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        var plugin = temp.Write("Data/Base.esm", Build(0x81, System.Array.Empty<string>(),
            Top("WRLD", new Rec("WRLD", 0x800, new[] { ("FULL", U32(0x10)) }))));
        var low = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(
            ("Meshes\\Shared.nif", Encoding.ASCII.GetBytes("low")),
            ("Strings\\Base_en.STRINGS", StringsWriter.Table((0x10, "Archived World")))));
        var high = temp.Write("Data/Base - Textures.ba2", Ba2Writer.General(("meshes\\shared.nif", Encoding.ASCII.GetBytes("high"))));
        temp.Write("Data/Meshes/Loose.nif", Encoding.ASCII.GetBytes("loose"));

        var order = AssetResolver.ArchiveLoadOrder(data, new[] { "Missing.ba2" }, new[] { "Base.esm" });
        Assert.Equal(new[] { "Base - Main.ba2", "Base - Textures.ba2" }, order.Select(System.IO.Path.GetFileName));

        using (var archive = Ba2Archive.Open(low))
        {
            Assert.Equal(Ba2Kind.General, archive.Kind);
            Assert.Equal(2, archive.Count);
            Assert.Equal("Meshes\\Shared.nif", archive.Entry(0).Path);
            var index = archive.Find("meshes/SHARED.nif");
            Assert.Equal(0, index);
            Assert.Equal("low", Encoding.ASCII.GetString(archive.Extract(index!.Value)));
            Assert.Null(archive.Find("meshes/none.nif"));
        }

        using var assets = AssetResolver.Open(data, order);
        Assert.Equal(2, assets.ArchiveCount);
        Assert.Equal(2, assets.Archive(0).Count);
        Assert.Equal(new AssetLocation(AssetOrigin.Archive, 1, 0), assets.Locate("Meshes/Shared.nif"));
        Assert.Equal("high", Encoding.ASCII.GetString(assets.Read("meshes\\shared.nif")!));
        Assert.Equal(AssetOrigin.Loose, assets.Locate("meshes/loose.nif")!.Value.Origin);
        Assert.Null(assets.Read("meshes/none.nif"));
        var loose = assets.LocateLoose("meshes/loose.nif")!.Value;
        var looseInfo = new System.IO.FileInfo(loose.HostPath);
        Assert.True(looseInfo.Exists);
        Assert.Equal((ulong)looseInfo.Length, loose.Size);
        Assert.Equal(looseInfo.LastWriteTimeUtc, loose.ModifiedUtc);
        Assert.Null(assets.LocateLoose("meshes/shared.nif"));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => assets.Locate("../x")).Status);

        using var env = RadicleEnvironment.Load(new[] { plugin });
        using var strings = StringTables.Load(env, System.IO.Path.Combine(data, "Strings"), "en", assets);
        Assert.EndsWith("Strings/Base_en.STRINGS", strings.TablePath(0, StringSource.Normal)!.Replace('\\', '/'));
        Assert.Equal("Archived World", Encoding.Latin1.GetString(strings.ResolveName(env.Winner(new FormKey("Base.esm", 0x800))!.Value)!));
        Assert.Null(strings.Lookup(0, StringSource.Dl, 0x10));
        Assert.Equal(StringSource.Il, StringTables.SourceFor("INFO", "NAM1"));
    }
    [Fact]
    public void WriterEmitsReadableArchivesWithPathHashesAndRefusesUnknownVersions()
    {
        using var temp = new TempDirectory();
        var big = new byte[4096];
        Array.Fill(big, (byte)'m');
        var files = new[] { ("Meshes\\Gun.nif", Encoding.ASCII.GetBytes("gun")), ("Materials\\Gun.bgsm", big) };
        var path = temp.Write("Data/Written - Main.ba2", Ba2Writer.General(files, version: 8, compress: true));

        using var archive = Ba2Archive.Open(path);
        Assert.Equal(8u, archive.Version);
        Assert.Equal(new[] { "Meshes\\Gun.nif", "Materials\\Gun.bgsm" }, archive.Entries.Select(e => e.Path));
        Assert.All(archive.Entries, e => Assert.NotEqual(0u, e.NameHash));
        Assert.Equal(big, archive.Extract(archive.Find("materials/gun.bgsm")!.Value));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => Ba2Writer.General(files, version: 5, compress: false)).Status);
    }

    [Fact]
    public void WriterRefusesNullFileDataBeforePinning()
    {
        var files = new (string Path, byte[] Data)[] { ("Meshes\\Gun.nif", null!) };
        Assert.Throws<ArgumentException>(() => Ba2Writer.General(files, 1, false));
    }

    [Fact]
    public void WriterRefusesNullFileListAndPathWithArgumentExceptions()
    {
        Assert.Throws<ArgumentNullException>(() => Ba2Writer.General(null!));
        var files = new (string Path, byte[] Data)[] { (null!, Encoding.ASCII.GetBytes("x")) };
        Assert.Throws<ArgumentException>(() => Ba2Writer.General(files, 1, false));
    }

    [Fact]
    public void WriterWritesHeaderOnlyArchiveForNoFiles()
    {
        using var temp = new TempDirectory();
        var bytes = Ba2Writer.General(Array.Empty<(string Path, byte[] Data)>(), 1, false);
        Assert.Equal(new byte[] { 0x42, 0x54, 0x44, 0x58, 1, 0, 0, 0, 0x47, 0x4E, 0x52, 0x4C, 0, 0, 0, 0, 0x18, 0, 0, 0, 0, 0, 0, 0 }, bytes);
        using var archive = Ba2Archive.Open(temp.Write("Data/Empty.ba2", bytes));
        Assert.Equal(1u, archive.Version);
        Assert.Equal(0, archive.Count);
    }

    [Fact]
    public void OpenRootsLayersLooseRootsHighToLowOverArchives()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(("meshes\\a.nif", Encoding.ASCII.GetBytes("arc"))));
        temp.Write("ModHigh/Meshes/A.nif", Encoding.ASCII.GetBytes("high"));
        temp.Write("ModLow/Meshes/A.nif", Encoding.ASCII.GetBytes("low"));
        var roots = new[] { System.IO.Path.Combine(temp.Path, "ModHigh"), System.IO.Path.Combine(temp.Path, "ModLow") };

        using var assets = AssetResolver.OpenRoots(roots, new[] { archive });
        var all = assets.List("meshes", ".nif", includeShadowed: true);
        Assert.Equal(new[] { false, true, true }, all.Select(a => a.Shadowed));
        Assert.Equal(new[] { AssetOrigin.Loose, AssetOrigin.Loose, AssetOrigin.Archive }, all.Select(a => a.Location.Origin));
        Assert.Equal(4UL, all[0].Size);
    }

    [Fact]
    public void ReadListedReturnsEachShadowedCopyItsOwnBytes()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(("meshes\\a.nif", Encoding.ASCII.GetBytes("arc"))));
        temp.Write("ModHigh/Meshes/A.nif", Encoding.ASCII.GetBytes("high"));
        temp.Write("ModLow/Meshes/A.nif", Encoding.ASCII.GetBytes("low"));
        var roots = new[] { System.IO.Path.Combine(temp.Path, "ModHigh"), System.IO.Path.Combine(temp.Path, "ModLow") };

        using var assets = AssetResolver.OpenRoots(roots, new[] { archive });
        var winners = assets.ReadListed("meshes", ".nif");
        Assert.Equal("high", Encoding.ASCII.GetString(Assert.Single(winners).Bytes));
        var all = assets.ReadListed("meshes", ".nif", includeShadowed: true);
        Assert.Equal(new[] { "high", "low", "arc" }, all.Select(a => Encoding.ASCII.GetString(a.Bytes)));
        Assert.Equal(new[] { false, true, true }, all.Select(a => a.Listing.Shadowed));
        Assert.Empty(assets.ReadListed("meshes", ".none"));
        Assert.Throws<InvalidOperationException>(() => assets.ReadListed("meshes", ".nif", true, 3));
        Assert.Throws<InvalidOperationException>(() => assets.ReadListed("meshes", ".nif", true, 9));
        Assert.Equal(3, assets.ReadListed("meshes", ".nif", true, 10).Count);
    }

    [Fact]
    public void ReadListedRefusesMoreEntriesThanMaxEntries()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(("meshes\\a.nif", Encoding.ASCII.GetBytes("arc"))));
        temp.Write("ModHigh/Meshes/A.nif", Encoding.ASCII.GetBytes("high"));
        temp.Write("ModLow/Meshes/A.nif", Encoding.ASCII.GetBytes("low"));
        var roots = new[] { System.IO.Path.Combine(temp.Path, "ModHigh"), System.IO.Path.Combine(temp.Path, "ModLow") };

        using var assets = AssetResolver.OpenRoots(roots, new[] { archive });
        Assert.Throws<InvalidOperationException>(() => assets.ReadListed("meshes", ".nif", true, ulong.MaxValue, 2));
        Assert.Equal(3, assets.ReadListed("meshes", ".nif", true, ulong.MaxValue, 3).Count);
        Assert.Throws<ArgumentOutOfRangeException>(() => assets.ReadListed("meshes", ".nif", true, ulong.MaxValue, -1));
    }

    [Fact]
    public void ListsWinningAssetsWithOriginSizeAndShadowedCopies()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        var low = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(
            ("Meshes\\Shared.nif", Encoding.ASCII.GetBytes("low")),
            ("Meshes\\Only.nif", Encoding.ASCII.GetBytes("only")),
            ("Textures\\T.dds", Encoding.ASCII.GetBytes("t"))));
        var high = temp.Write("Data/Base - Textures.ba2", Ba2Writer.General(("meshes\\shared.nif", Encoding.ASCII.GetBytes("high"))));
        temp.Write("Data/Meshes/Shared.NIF", Encoding.ASCII.GetBytes("loose!"));

        using var assets = AssetResolver.Open(data, new[] { low, high });
        var winners = assets.List("meshes", ".nif");
        Assert.Equal(new[] { "meshes/only.nif", "meshes/shared.nif" }, winners.Select(w => w.Path));
        Assert.Equal(new AssetLocation(AssetOrigin.Archive, 0, 1), winners[0].Location);
        Assert.Equal((AssetOrigin.Loose, 6UL, false), (winners[1].Location.Origin, winners[1].Size, winners[1].Shadowed));

        var all = assets.List("meshes", ".nif", includeShadowed: true);
        Assert.Equal(new[] { false, false, true, true },
            all.Select(a => a.Shadowed));
        Assert.Equal(new[] { AssetOrigin.Loose, AssetOrigin.Archive, AssetOrigin.Archive },
            all.Skip(1).Select(a => a.Location.Origin));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => assets.List("../x")).Status);
    }

    [Fact]
    public void ScriptSetOpensWithoutAnAssetHandleAndReportsSkippedArchives()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/SyntheticObject.pex", PexModelTests.SyntheticPex());
        temp.Write("Data/Scripts/Junk.pex", Encoding.ASCII.GetBytes("not a pex"));
        var good = temp.Write("Mods/Good - Main.ba2", Ba2Writer.General(("Scripts\\Other.pex", Encoding.ASCII.GetBytes("other"))));
        var broken = temp.Write("Mods/Broken.ba2", Encoding.ASCII.GetBytes("not a ba2"));

        Assert.Throws<RadicleException>(() => ScriptSet.Open(new[] { data }, new[] { good, broken }));

        using var set = ScriptSet.Open(new[] { data }, new[] { good, broken }, ArchiveFailurePolicy.Skip);
        Assert.Equal(new[] { "junk", "other", "syntheticobject" }, set.Winners.Select(w => w.Name));
        var failure = Assert.Single(set.Failures);
        Assert.Equal(1, failure.ArchiveIndex);
        Assert.Equal(broken, failure.Path);
        Assert.NotEmpty(failure.Message);
        Assert.Equal("other", Encoding.ASCII.GetString(set.Read(1)));

        Assert.False(set.ParentChainValid("SyntheticObject"));
        Assert.False(set.ParentChainValid("Junk"));
        Assert.False(set.ParentChainValid("Missing"));
        var census = set.Census();
        Assert.Equal(1, census.Objects);
        Assert.Equal(new[] { "junk", "other" }, census.Unreadable);
        Assert.Empty(census.Sites);
    }

    [Fact]
    public void WriterWritesTextureArchivesFromDdsFiles()
    {
        using var temp = new TempDirectory();
        var dds = new byte[148 + 8];
        void Put(int at, uint value) => BitConverter.GetBytes(value).CopyTo(dds, at);
        Put(0, 0x20534444U);
        Put(4, 124);
        Put(12, 4);
        Put(16, 4);
        Put(28, 1);
        Put(76, 32);
        Put(80, 0x4U);
        Put(84, 0x30315844U);
        Put(108, 0x1000);
        Put(128, 71);
        Put(132, 3);
        Put(140, 1);
        for (var i = 0; i < 8; i++) dds[148 + i] = (byte)(i + 1);

        var path = temp.Write("Data/Written - Textures.ba2", Ba2Writer.Textures(new[] { ("Textures\\Gun_d.dds", dds) }, version: 8, compress: false));
        using var archive = Ba2Archive.Open(path);
        Assert.Equal(Ba2Kind.Texture, archive.Kind);
        Assert.Equal(8u, archive.Version);
        Assert.Equal("Textures\\Gun_d.dds", archive.Entry(0).Path);
        Assert.Equal((ushort)4, archive.Entry(0).Width);
        Assert.Equal(71, archive.Entry(0).DxgiFormat);
        Assert.Equal(dds[148..], archive.Extract(0)[128..]);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => Ba2Writer.Textures(new[] { ("Textures\\Gun_d.png", dds) }, 8, false)).Status);
    }
}

public class StringsFromAssetsTests
{
    private sealed class Fixture : IDisposable
    {
        public TempDirectory Temp { get; } = new();
        public string Data => System.IO.Path.Combine(Temp.Path, "Data");
        public string Mod => System.IO.Path.Combine(Temp.Path, "ModB");
        public string[] Plugins { get; }
        public string Archive { get; }

        public Fixture()
        {
            var baseEsm = Temp.Write("Data/Base.esm", Build(0x81, Array.Empty<string>(),
                Top("WRLD", new Rec("WRLD", 0x800, new[] { ("FULL", U32(0x10)) }))));
            var patch = Temp.Write("Data/Patch.esp", Build(0x80, new[] { "Base.esm" },
                Top("WRLD", new Rec("WRLD", 0x800, new[] { ("FULL", U32(0x11)) }))));
            Plugins = new[] { baseEsm, patch };
            Temp.Write("Data/Strings/Base_en.STRINGS", StringsWriter.Table((0x10, "Vanilla world")));
            Temp.Write("Data/Strings/Base_en.DLSTRINGS", StringsWriter.LengthPrefixedTable(0x20, "Vanilla description"));
            Temp.Write("Data/Strings/Base_de.STRINGS", StringsWriter.Table((0x10, "Welt")));
            Temp.Write("ModB/Strings/base_en.strings", StringsWriter.Table((0x10, "Mod world")));
            Temp.Write("ModB/Strings/Patch_en.STRINGS", StringsWriter.Table((0x11, "Mod patch")));
            Archive = Temp.Write("Data/Patch - Main.ba2", Ba2Writer.General(
                ("Strings\\Patch_fr.STRINGS", StringsWriter.Table((0x11, "Patch fr"))),
                ("Strings\\Base_en.ILSTRINGS", StringsWriter.LengthPrefixedTable(0x30, "Archived il")),
                ("Strings\\Base_en.STRINGS", StringsWriter.Table((0x10, "Archived world")))));
        }

        public AssetResolver Open(bool modFirst = true) =>
            AssetResolver.OpenRoots(modFirst ? new[] { Mod, Data } : new[] { Data, Mod }, new[] { Archive });

        public void Dispose() => Temp.Dispose();
    }

    private static string? Text(StringTables strings, int plugin, StringSource source, uint id) =>
        strings.Lookup(plugin, source, id) is { } bytes ? Encoding.Latin1.GetString(bytes) : null;

    [Fact]
    public void LoadsEachTableFromTheHighestRootThenArchives()
    {
        using var f = new Fixture();
        using var env = RadicleEnvironment.Load(f.Plugins);
        using var assets = f.Open();
        using var strings = StringTables.Load(env, assets);

        Assert.Equal("Mod world", Text(strings, 0, StringSource.Normal, 0x10));
        Assert.StartsWith(f.Mod, strings.TablePath(0, StringSource.Normal), StringComparison.OrdinalIgnoreCase);
        Assert.Equal("Vanilla description", Text(strings, 0, StringSource.Dl, 0x20));
        Assert.StartsWith(f.Data, strings.TablePath(0, StringSource.Dl), StringComparison.OrdinalIgnoreCase);
        Assert.Equal("Archived il", Text(strings, 0, StringSource.Il, 0x30));
        Assert.EndsWith("Strings/Base_en.ILSTRINGS", strings.TablePath(0, StringSource.Il)!.Replace('\\', '/'));

        Assert.Equal("Mod patch", Text(strings, 1, StringSource.Normal, 0x11));
        Assert.Null(strings.TablePath(1, StringSource.Dl));
        Assert.Null(strings.Lookup(1, StringSource.Dl, 0x20));
        Assert.Equal("Mod patch", Encoding.Latin1.GetString(strings.ResolveName(env.Winner(new FormKey("Base.esm", 0x800))!.Value)!));
    }

    [Fact]
    public void RootOrderDecidesTheWinner()
    {
        using var f = new Fixture();
        using var env = RadicleEnvironment.Load(f.Plugins);
        using var assets = f.Open(modFirst: false);
        using var strings = StringTables.Load(env, assets);

        Assert.Equal("Vanilla world", Text(strings, 0, StringSource.Normal, 0x10));
        Assert.Equal("Mod patch", Text(strings, 1, StringSource.Normal, 0x11));
    }

    [Fact]
    public void LanguageSelectsTheTableAndAMissingLanguageHasNoTables()
    {
        using var f = new Fixture();
        using var env = RadicleEnvironment.Load(f.Plugins);
        using var assets = f.Open();

        using (var german = StringTables.Load(env, assets, "de"))
        {
            Assert.Equal("Welt", Text(german, 0, StringSource.Normal, 0x10));
            Assert.Null(german.TablePath(0, StringSource.Dl));
            Assert.Null(german.TablePath(1, StringSource.Normal));
        }

        using (var french = StringTables.Load(env, assets, "fr"))
        {
            Assert.Equal("Patch fr", Text(french, 1, StringSource.Normal, 0x11));
            Assert.EndsWith("Strings/Patch_fr.STRINGS", french.TablePath(1, StringSource.Normal)!.Replace('\\', '/'));
            Assert.Null(french.TablePath(0, StringSource.Normal));
        }

        using var none = StringTables.Load(env, assets, "ja");
        Assert.Null(none.TablePath(0, StringSource.Normal));
        Assert.Null(none.Lookup(1, StringSource.Normal, 0x11));
    }

    [Fact]
    public void RootsWithoutStringsYieldNoTablesAndBadInputIsRefused()
    {
        using var f = new Fixture();
        using var env = RadicleEnvironment.Load(f.Plugins);
        using (var empty = AssetResolver.OpenRoots(new[] { System.IO.Path.Combine(f.Temp.Path, "Nope") }, Array.Empty<string>()))
        using (var none = StringTables.Load(env, empty))
            Assert.Null(none.TablePath(0, StringSource.Normal));

        using var assets = f.Open();
        Assert.Throws<ArgumentNullException>(() => StringTables.Load(env, (AssetResolver)null!));
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => StringTables.Load(env, assets, "e/n")).Status);
        f.Temp.Write("ModB/Strings/Base_en.ILSTRINGS", new byte[] { 1, 0 });
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => StringTables.Load(env, assets)).Status);
    }

    [Fact]
    public void DirectoryLoadStillReadsOnlyThatDirectory()
    {
        using var f = new Fixture();
        using var env = RadicleEnvironment.Load(f.Plugins);
        using var assets = f.Open();
        using var strings = StringTables.Load(env, System.IO.Path.Combine(f.Data, "Strings"), "en", assets);

        Assert.Equal("Vanilla world", Text(strings, 0, StringSource.Normal, 0x10));
        Assert.Null(strings.TablePath(1, StringSource.Normal));
        Assert.Equal("Archived il", Text(strings, 0, StringSource.Il, 0x30));
    }
}
