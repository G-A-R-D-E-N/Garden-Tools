using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class RecordReadTests
{
    [Fact]
    public void PayloadKeepsDuplicateUnknownFieldsAndResolvesWinningPluginLinks()
    {
        using var temp = new TempDirectory();
        var source = temp.Write("Master.esm", Build(1, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("EDID", Z("Book")), ("ZZZZ", new byte[] { 0, 255 }) }))));
        var patch = temp.Write("Patch.esp", Build(0, new[] { "Master.esm" },
            Top("BOOK", new Rec("BOOK", 0x800, new[]
            {
                ("EDID", Z("Book")), ("ZZZZ", new byte[] { 1, 0, 255 }), ("ZZZZ", Array.Empty<byte>()),
                ("NAME", U32(0x800)), ("NAME", U32(0x01000801)),
            })), Top("STAT", new Rec("STAT", 0x01000801, new[] { ("EDID", Z("OwnArt")) }))));
        RecordPayload payload;
        using (var env = RadicleEnvironment.Load(new[] { source, patch }))
        {
            var record = env.Winner(new FormKey("Master.esm", 0x800))!.Value;
            payload = env.ReadPayload(record);
            Assert.Equal((ushort)131, payload.FormVersion);
            Assert.Equal(new[] { "EDID", "ZZZZ", "ZZZZ", "NAME", "NAME" }, payload.Subrecords.Select(s => s.Signature));
            Assert.Equal(new byte[] { 1, 0, 255 }, payload.Subrecords[1].Bytes);
            Assert.Empty(payload.Subrecords[2].Bytes);
            Assert.Equal(new FormKey("Master.esm", 0x800), env.ResolveFormId(record, 0x800));
            Assert.Equal(new FormKey("Patch.esp", 0x801), env.ResolveFormId(record, 0x01000801));
            Assert.Null(env.ResolveFormId(record, 0));
            Assert.Null(env.ResolveFormId(record, 0xffffffff));
            Assert.Throws<RadicleException>(() => env.ResolveFormId(record, 0x02000801));
            Assert.Throws<RadicleException>(() => env.ResolveFormId(record, 0xff000801));
            Assert.Throws<ArgumentException>(() => env.ReadPayload(default));
        }
        Assert.Equal(new byte[] { 1, 0, 255 }, payload.Subrecords[1].Bytes);
    }

    [Fact]
    public void ReadsRejectARecordFromAnotherLiveEnvironment()
    {
        using var temp = new TempDirectory();
        var first = temp.Write("First.esp", Build(0, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("EDID", Z("First")) }))));
        var second = temp.Write("Second.esp", Build(0, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("EDID", Z("Second")) }))));

        using var owner = RadicleEnvironment.Load(new[] { first });
        using var other = RadicleEnvironment.Load(new[] { second });
        var record = owner.Winner(new FormKey("First.esp", 0x800))!.Value;

        Assert.Equal(new FormKey("First.esp", 0x800), owner.ResolveFormId(record, 0x800));
        Assert.Throws<ArgumentException>(() => other.ResolveFormId(record, 0x800));
        Assert.Throws<ArgumentException>(() => other.ResolveFormId(record, 0));
        Assert.Throws<ArgumentException>(() => other.ResolveFormId(record, 0xffffffff));
        Assert.Throws<ArgumentException>(() => other.ReadPayload(record));
        Assert.Throws<ArgumentException>(() => owner.ReadPayload(default));
    }

    [Fact]
    public void ExtendedPayloadIsCopiedWithoutLosingItsMarkerOrBytes()
    {
        using var temp = new TempDirectory();
        var bytes = Enumerable.Range(0, 70000).Select(i => (byte)i).ToArray();
        var source = temp.Write("Large.esp", Build(0, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("XXXX", U32((uint)bytes.Length)), ("ZZZZ", bytes) }))));
        using var env = RadicleEnvironment.Load(new[] { source });
        var record = env.Winner(new FormKey("Large.esp", 0x800))!.Value;
        var subs = env.ReadPayload(record).Subrecords;
        Assert.Equal(new[] { "XXXX", "ZZZZ" }, subs.Select(s => s.Signature));
        Assert.Equal(U32((uint)bytes.Length), subs[0].Bytes);
        Assert.False(subs[0].ExtendedSize);
        var sub = subs[1];
        Assert.Equal("ZZZZ", sub.Signature);
        Assert.True(sub.ExtendedSize);
        Assert.Equal(bytes, sub.Bytes);
    }

    [Fact]
    public void UnknownSignatureBytesRemainReversible()
    {
        using var temp = new TempDirectory();
        var plugin = Build(0, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("ZZZZ", new byte[] { 12 }) })));
        int signature = Array.FindIndex(plugin, b => b == (byte)'Z');
        Assert.True(signature >= 0);
        plugin[signature] = 0xff;
        var path = temp.Write("Unknown.esp", plugin);
        using var env = RadicleEnvironment.Load(new[] { path });
        var record = env.Winner(new FormKey("Unknown.esp", 0x800))!.Value;
        var sub = Assert.Single(env.ReadPayload(record).Subrecords);
        Assert.Equal(new byte[] { 255, 90, 90, 90 }, System.Text.Encoding.Latin1.GetBytes(sub.Signature));
        Assert.Equal(new byte[] { 12 }, sub.Bytes);
    }

    [Fact]
    public void GetScalarReadsEmbeddedAndWholePayloadFieldsAndReturnsNullWhenAbsent()
    {
        using var temp = new TempDirectory();
        var enit = U32(25, 2, 0, 0, 0);
        var path = temp.Write("Items.esp", Build(0, Array.Empty<string>(),
            Top("ALCH", new Rec("ALCH", 0x800, new[] { ("EDID", Z("Potion")), ("ENIT", enit), ("DATA", F32(2.5f)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var record = env.Winner(new FormKey("Items.esp", 0x800))!.Value;
        Assert.Equal("25", env.GetScalar(record, "ALCH\\Value"));
        Assert.Equal("2.5", env.GetScalar(record, "ALCH\\Weight"));
        Assert.Equal("2", env.GetScalar(record, "ALCH\\Flags"));
        Assert.Null(env.GetScalar(record, "ALCH\\NoSuchField"));
        Assert.Null(env.GetScalar(record, "ALCH\\Value", 1));
        Assert.Throws<ArgumentOutOfRangeException>(() => env.GetScalar(record, "ALCH\\Value", -1));
        Assert.Throws<ArgumentException>(() => env.GetScalar(default, "ALCH\\Value"));
    }

    [Fact]
    public void GetScalarReadsAWindows1252StringFieldAsUtf8AndItWritesBack()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Items.esp", Build(0, Array.Empty<string>(),
            Top("ALCH", new Rec("ALCH", 0x800, new[] { ("EDID", Z("Potion")), ("ICON", new byte[] { (byte)'c', (byte)'a', (byte)'f', 0xE9, 0 }) }))));
        var key = new FormKey("Items.esp", 0x800);
        using (var env = RadicleEnvironment.Load(new[] { path }))
            Assert.Equal("caf\u00e9", env.GetScalar(env.Winner(key)!.Value, "ALCH\\Icon"));

        var output = System.IO.Path.Combine(temp.Path, "saved", "Items.esp");
        using (var plugin = PluginFile.Read(path))
        {
            Assert.True(plugin.SetString(key, "ALCH\\Icon", "\u00e9t\u00e9"));
            System.IO.Directory.CreateDirectory(System.IO.Path.GetDirectoryName(output)!);
            plugin.Write(output);
        }
        using var edited = RadicleEnvironment.Load(new[] { output });
        Assert.Equal("\u00e9t\u00e9", edited.GetScalar(edited.Winner(key)!.Value, "ALCH\\Icon"));
    }
}

public class EngineValueTests
{
    [Fact]
    public void ProjectileFlagBitsAreFoundByTheNamesTheEngineAsksFor()
    {
        Assert.Equal(0x02L, RecordFieldSchemaEx.ValueOf("PROJ", "PROJ\\Flags", "Explosive"));
        Assert.Equal(0x40L, RecordFieldSchemaEx.ValueOf("PROJ", "PROJ\\Flags", "Can Be Picked Up"));
        Assert.Null(RecordFieldSchemaEx.ValueOf("PROJ", "PROJ\\Flags", "Mine"));
    }

    [Fact]
    public void EngineDefaultsRefuseAFileThatIsNotTheGame()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("game.exe", Encoding.ASCII.GetBytes("not an executable"));

        Assert.Null(EngineDefaults.Load(path));
    }
}

public class RecordKeywordTests
{
    private const uint Two = 0x910, None = 0x912, BadCount = 0x913, NullEntry = 0x914, Twice = 0x915, Quest = 0x917;
    private const uint KeywordA = 0x920, KeywordB = 0x921;

    private static FormKey Key(uint local) => new("Base.esm", local);

    private static Rec Npc(uint id, params (string, byte[])[] extra) =>
        new("NPC_", id, new[] { ("EDID", Z("Npc")) }.Concat(extra).ToArray());

    private static RadicleEnvironment Load(TempDirectory temp) =>
        RadicleEnvironment.Load(new[] { temp.Write("Base.esm", Build(0x1, Array.Empty<string>(),
            Top("NPC_",
                Npc(Two, ("KSIZ", U32(2)), ("KWDA", U32(KeywordB, KeywordA))),
                Npc(None),
                Npc(BadCount, ("KSIZ", U32(3)), ("KWDA", U32(KeywordA))),
                Npc(NullEntry, ("KSIZ", U32(2)), ("KWDA", U32(0, KeywordA))),
                Npc(Twice, ("KSIZ", U32(1)), ("KWDA", U32(KeywordA)), ("KWDA", U32(KeywordB)))),
            Top("QUST", new Rec("QUST", Quest, new[] { ("EDID", Z("Quest")), ("KSIZ", U32(1)), ("KWDA", U32(KeywordA)) })))) });

    private static Status StatusOf(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Fact]
    public void KeywordsComeBackInStoredOrder()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new[] { Key(KeywordB), Key(KeywordA) }, env.RecordKeywords(env.Winner(Key(Two))!.Value));
    }

    [Fact]
    public void RecordWithoutKwdaAnswersAnEmptyList()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Empty(env.RecordKeywords(env.Winner(Key(None))!.Value));
    }

    [Fact]
    public void NullKeywordEntriesAreDropped()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new[] { Key(KeywordA) }, env.RecordKeywords(env.Winner(Key(NullEntry))!.Value));
    }

    [Fact]
    public void MalformedKeywordsAreParseErrorsAndAQuestIsRefused()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(Status.ParseError, StatusOf(() => env.RecordKeywords(env.Winner(Key(BadCount))!.Value)));
        Assert.Equal(Status.ParseError, StatusOf(() => env.RecordKeywords(env.Winner(Key(Twice))!.Value)));
        Assert.Equal(Status.InvalidArgument, StatusOf(() => env.RecordKeywords(env.Winner(Key(Quest))!.Value)));
    }
}

public sealed class RecordFieldWinnersTests
{
    private static byte[] FormsPlugin() =>
        Build(0, Array.Empty<string>(),
            Top("MISC", new Rec("MISC", 0x800, new[]
            {
                ("EDID", Z("MiscItem")),
                ("CVPA", U32(0x800, 2, 0x804, 1)),
            })),
            Top("ARMO", new Rec("ARMO", 0x804, new[] { ("EDID", Z("Plain")) })),
            Top("GMST", new Rec("GMST", 0x812, new[] { ("EDID", Z("sInline")), ("DATA", Z("PlainGmst")) })),
            Top("ALCH", new Rec("ALCH", 0x810, new[]
            {
                ("EDID", Z("Potion")),
                ("ENIT", U32(25, 2, 0, 0, 0)),
                ("DATA", F32(2.5f)),
                ("FULL", Z("PlainChem")),
            })),
            Top("MESG", new Rec("MESG", 0x811, new[] { ("EDID", Z("Message")), ("DNAM", U32(3)) })));

    private static byte[] LocalizedPlugin() =>
        Build(0x80, Array.Empty<string>(),
            Top("GMST", new Rec("GMST", 0x800, new[] { ("EDID", Z("sLabel")), ("DATA", U32(0x1234)) })),
            Top("ALCH", new Rec("ALCH", 0x820, new[]
            {
                ("EDID", Z("LocPotion")),
                ("FULL", U32(0x5678)),
            })));

    [Fact]
    public void BulkWinnerReadKeepsLocalizedRowsNullWithoutFailingScalarsInMixedLoadOrder()
    {
        using var temp = new TempDirectory();
        var plain = temp.Write("Forms.esp", FormsPlugin());
        var localized = temp.Write("Localized.esp", LocalizedPlugin());
        using var env = RadicleEnvironment.Load(new[] { plain, localized });

        var gmstRows = RecordFieldWinners.Read(env, "GMST\\StringValue");
        Assert.Equal(2, gmstRows.Count);
        Assert.Equal("PlainGmst", Assert.Single(gmstRows, r => r.Key.Plugin == "Forms.esp").Text);
        Assert.Null(Assert.Single(gmstRows, r => r.Key.Plugin == "Localized.esp").Text);

        var scalarRows = RecordFieldWinners.Read(env, "ALCH\\Value");
        Assert.Equal(2, scalarRows.Count);
        Assert.Equal("25", Assert.Single(scalarRows, r => r.Key.Plugin == "Forms.esp").Text);
        Assert.Null(Assert.Single(scalarRows, r => r.Key.Plugin == "Localized.esp").Text);

        var fields = RecordFieldWinners.ReadFields(env, "ALCH", new[] { "ALCH\\Value", "ALCH\\Weight" });
        Assert.Equal(2, fields.Count);
        var formsFields = Assert.Single(fields, r => r.Key.Plugin == "Forms.esp");
        Assert.Equal("25", formsFields.Texts[0]);
        Assert.Equal("2.5", formsFields.Texts[1]);
        var localizedFields = Assert.Single(fields, r => r.Key.Plugin == "Localized.esp");
        Assert.Null(localizedFields.Texts[0]);
        Assert.Null(localizedFields.Texts[1]);

        var localizedGmstRows = RecordFieldWinners.ReadFields(env, "GMST", new[] { "GMST\\StringValue" });
        Assert.Equal(2, localizedGmstRows.Count);
        Assert.Equal("PlainGmst", Assert.Single(localizedGmstRows, r => r.Key.Plugin == "Forms.esp").Texts[0]);
        Assert.Null(Assert.Single(localizedGmstRows, r => r.Key.Plugin == "Localized.esp").Texts[0]);
    }

    [Fact]
    public void BulkWinnerReadResolvesLocalizedRowWhenStringTablesAreLoaded()
    {
        using var temp = new TempDirectory();
        var plain = temp.Write("Forms.esp", FormsPlugin());
        var localized = temp.Write("Localized.esp", LocalizedPlugin());
        temp.Write("Localized_en.STRINGS", StringsWriter.Table((0x1234, "Label")));
        using var env = RadicleEnvironment.Load(new[] { plain, localized });
        using var strings = StringTables.Load(env, temp.Path);

        var rows = RecordFieldWinners.Read(env, "GMST\\StringValue", strings: strings);
        Assert.Equal(2, rows.Count);
        Assert.Equal("PlainGmst", Assert.Single(rows, r => r.Key.Plugin == "Forms.esp").Text);
        Assert.Equal("Label", Assert.Single(rows, r => r.Key.Plugin == "Localized.esp").Text);
    }
}

public class FieldWriterTests
{
    private const string Plugin = "Fields.esp";
    private static readonly string[] Masters = { "Master.esm" };

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static Radicle.Interop.FormKey M(uint id) => new("Master.esm", id);

    private static readonly Radicle.Interop.FormKey Flst = K(0x810);
    private static readonly Radicle.Interop.FormKey Refr = K(0x820);
    private static readonly Radicle.Interop.FormKey Expl = K(0x830);
    private static readonly Radicle.Interop.FormKey Race = K(0x840);
    private static readonly Radicle.Interop.FormKey Stat = K(0x850);

    private static byte[] Fixture()
    {
        var explData = new byte[84];
        BitConverter.GetBytes(0x801u).CopyTo(explData, 0);
        return Build(0, Masters,
            Top("FLST", new Rec("FLST", 0x01000810, new[] { ("EDID", Z("List")), ("LNAM", U32(0x801)), ("LNAM", U32(0x802)) })),
            Top("REFR", new Rec("REFR", 0x01000820, new[] { ("XHLT", U32(50)) })),
            Top("EXPL", new Rec("EXPL", 0x01000830, new[] { ("DATA", explData) })),
            Top("RACE", new Rec("RACE", 0x01000840, new[] { ("RPRM", U32(0x801)), ("NAME", Z("Hand")), ("NAME", Z("Foot")), ("HNAM", Z("hair.dds")) })),
            Top("STAT", new Rec("STAT", 0x01000850, new[] { ("EDID", Z("Rock")) }, Flags: 0x00004000)));
    }

    private static PluginFile Open(TempDirectory temp) => PluginFile.Read(temp.Write(Plugin, Fixture()));

    private static bool Contains(byte[] haystack, byte[] needle) =>
        haystack.AsSpan().IndexOf(needle) >= 0;

    private static PluginFile SaveAndReload(PluginFile plugin, TempDirectory temp, out byte[] bytes)
    {
        var output = Path.Combine(temp.Path, "saved", Plugin);
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        plugin.Write(output);
        bytes = File.ReadAllBytes(output);
        return PluginFile.Read(output);
    }

    [Fact]
    public void SetRecordFlagMovesOneHeaderBitAndRefusesForeignRows()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);
        var before = plugin.ToBytes();

        Assert.False(plugin.GetRecordFlag(Stat, "STAT\\HasDistantLOD"));
        Assert.Throws<RadicleException>(() => plugin.SetRecordFlag(Stat, "STAT\\HasTreeLOD", true));
        Assert.Throws<RadicleException>(() => plugin.SetRecordFlag(Stat, "SCOL\\HasDistantLOD", true));
        Assert.Throws<RadicleException>(() => plugin.SetRecordFlag(K(0x8FF), "STAT\\HasDistantLOD", true));
        Assert.Throws<RadicleException>(() => plugin.GetRecordFlag(Refr, "STAT\\HasDistantLOD"));
        Assert.Equal(before, plugin.ToBytes());

        Assert.True(plugin.SetRecordFlag(Stat, "STAT\\HasDistantLOD", true));
        Assert.False(plugin.SetRecordFlag(Stat, "STAT\\HasDistantLOD", true));
        Assert.True(plugin.GetRecordFlag(Stat, "STAT\\HasDistantLOD"));

        using var reloaded = SaveAndReload(plugin, temp, out var bytes);
        Assert.True(reloaded.GetRecordFlag(Stat, "STAT\\HasDistantLOD"));
        Assert.True(Contains(bytes, U32(0x0000C000, 0x01000850)));
    }

    [Fact]
    public void SetScalarEditsByIndexAndMapsMisses()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetScalar(Refr, "REFR\\HealthPercent", "75"));
        Assert.True(plugin.SetScalar(Refr, "REFR\\HealthPercent", "80", 0));
        Assert.True(plugin.SetScalar(Expl, "EXPL\\Damage", "40"));
        Assert.False(plugin.SetScalar(Refr, "REFR\\HealthPercent", "80", 1));
        Assert.False(plugin.SetScalar(Refr, "REFR\\Scale", "1.5"));
        Assert.False(plugin.SetScalar(K(0x999), "REFR\\HealthPercent", "1"));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.SetScalar(Refr, "REFR\\HealthPercent", "1", -1));
        Assert.Throws<ArgumentNullException>(() => plugin.SetScalar(Refr, null!, "1"));

        foreach (var (record, path, value) in new[]
                 {
                     (Refr, "REFR\\Nope", "1"),
                     (Refr, "REFR\\HealthPercent", "abc"),
                     (Refr, "REFR\\HealthPercent", "150"),
                     (Expl, "REFR\\HealthPercent", "1"),
                     (Race, "RACE\\BipedObjectNames", "x"),
                 })
        {
            var error = Assert.Throws<RadicleException>(() => plugin.SetScalar(record, path, value));
            Assert.Equal(Status.InvalidArgument, error.Status);
        }

        using var reloaded = SaveAndReload(plugin, temp, out var bytes);
        Assert.True(Contains(bytes, Encoding.ASCII.GetBytes("XHLT").Concat(new byte[] { 4, 0, 80, 0, 0, 0 }).ToArray()));
        Assert.True(Contains(bytes, F32(40f)));
    }

    [Fact]
    public void SetFormLinkEditsAndClearsLinks()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetFormLink(Expl, "EXPL\\Light", M(0x900)));
        Assert.True(plugin.SetFormLink(Expl, "EXPL\\Light", M(0x900), 0));
        Assert.True(plugin.SetFormLink(Expl, "EXPL\\Sound1", null));
        Assert.False(plugin.SetFormLink(Expl, "EXPL\\Light", M(0x900), 1));
        Assert.False(plugin.SetFormLink(K(0x999), "EXPL\\Light", M(0x900)));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.SetFormLink(Expl, "EXPL\\Light", null, -1));

        foreach (var (record, path, target) in new[]
                 {
                     (Expl, "EXPL\\Nope", (Radicle.Interop.FormKey?)M(0x900)),
                     (Refr, "EXPL\\Light", M(0x900)),
                     (Expl, "EXPL\\Light", new Radicle.Interop.FormKey("Other.esm", 0x900)),
                     (Expl, "EXPL\\Light", Flst),
                 })
        {
            var error = Assert.Throws<RadicleException>(() => plugin.SetFormLink(record, path, target));
            Assert.Equal(Status.InvalidArgument, error.Status);
        }

        using var reloaded = SaveAndReload(plugin, temp, out var bytes);
        var data = Encoding.ASCII.GetBytes("DATA").Concat(new byte[] { 84, 0, 0x00, 0x09, 0, 0, 0, 0, 0, 0 }).ToArray();
        Assert.True(Contains(bytes, data));
    }

    [Fact]
    public void SetStringEditsOccurrences()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetString(Race, "RACE\\BipedObjectNames", "Torso", 1));
        Assert.True(plugin.SetString(Race, "RACE\\BipedObjectNames", "Torso", 1));
        Assert.True(plugin.SetString(Race, "RACE\\HairColorLookupTexture", "new.dds"));
        Assert.False(plugin.SetString(Race, "RACE\\BipedObjectNames", "x", 2));
        Assert.False(plugin.SetString(Race, "RACE\\HairColorExtendedLookupTexture", "x"));
        Assert.False(plugin.SetString(K(0x999), "RACE\\BipedObjectNames", "x"));
        Assert.Throws<ArgumentException>(() => plugin.SetString(Race, "RACE\\BipedObjectNames", "a\0b"));
        Assert.Throws<ArgumentNullException>(() => plugin.SetString(Race, "RACE\\BipedObjectNames", null!));

        var error = Assert.Throws<RadicleException>(() => plugin.SetString(Race, "RACE\\Nope", "x"));
        Assert.Equal(Status.InvalidArgument, error.Status);
        error = Assert.Throws<RadicleException>(() => plugin.SetString(Refr, "REFR\\HealthPercent", "x"));
        Assert.Equal(Status.InvalidArgument, error.Status);

        using var reloaded = SaveAndReload(plugin, temp, out var bytes);
        Assert.True(Contains(bytes, Z("Torso")));
        Assert.True(Contains(bytes, Z("new.dds")));
        Assert.True(Contains(bytes, Z("Hand")));
        Assert.False(Contains(bytes, Z("Foot")));
        Assert.False(Contains(bytes, Z("hair.dds")));
    }

    [Fact]
    public void SetStringStoresWindows1252AndRefusesUnrepresentableText()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.SetString(Race, "RACE\\HairColorLookupTexture", "caf\u00e9\u20ac"));
        var error = Assert.Throws<RadicleException>(() => plugin.SetString(Race, "RACE\\HairColorLookupTexture", "\u0100"));
        Assert.Equal(Status.InvalidArgument, error.Status);

        using var reloaded = SaveAndReload(plugin, temp, out var bytes);
        Assert.True(Contains(bytes, new byte[] { (byte)'c', (byte)'a', (byte)'f', 0xE9, 0x80, 0 }));
    }

    [Fact]
    public void EmbeddedNulInWritePathsIsRefusedBeforeNativeTruncatesIt()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);
        var before = plugin.ToBytes();

        Assert.Throws<ArgumentException>(() => plugin.SetScalar(Refr, "REFR\\HealthPercent\0junk", "80"));
        Assert.Throws<ArgumentException>(() => plugin.SetString(Race, "RACE\\BipedObjectNames\0junk", "x"));
        Assert.Throws<ArgumentException>(() => plugin.SetFormLink(Expl, "EXPL\\Light\0junk", M(0x900)));
        Assert.Throws<ArgumentException>(() => plugin.FormLinkListInsert(Flst, "FLST\\Items\0junk", 0, M(0x900)));
        Assert.Throws<ArgumentException>(() => plugin.AddSubrecord(Refr, "XHLT\0junk"));
        Assert.Throws<ArgumentException>(() => plugin.SetScalar(new Radicle.Interop.FormKey("Fields.esp\0junk", 0x820), "REFR\\HealthPercent", "80"));

        Assert.Equal(before, plugin.ToBytes());
    }

    [Fact]
    public void EmbeddedNulInFilePathsIsRefused()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.Throws<ArgumentException>(() => PluginFile.Read(Path.Combine(temp.Path, Plugin) + "\0junk"));
        Assert.Throws<ArgumentException>(() => PluginFile.Create(Plugin + "\0junk"));
        Assert.Throws<ArgumentException>(() => plugin.Write(Path.Combine(temp.Path, "Written.esp") + "\0junk"));
        Assert.False(File.Exists(Path.Combine(temp.Path, "Written.esp")));
    }

    [Fact]
    public void FieldCountReportsOccurrences()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.Equal(2, plugin.FieldCount(Race, "RACE\\BipedObjectNames"));
        Assert.Equal(1, plugin.FieldCount(Expl, "EXPL\\Light"));
        Assert.Equal(0, plugin.FieldCount(Refr, "REFR\\Scale"));
        Assert.Throws<KeyNotFoundException>(() => plugin.FieldCount(K(0x999), "REFR\\Scale"));
        Assert.False(plugin.TryFieldCount(K(0x999), "REFR\\Scale", out var missing));
        Assert.Equal(0, missing);
        Assert.True(plugin.TryFieldCount(Refr, "REFR\\Scale", out var none));
        Assert.Equal(0, none);
        Assert.True(plugin.TryFieldCount(Race, "RACE\\BipedObjectNames", out var biped));
        Assert.Equal(2, biped);
        var error = Assert.Throws<RadicleException>(() => plugin.FieldCount(Refr, "REFR\\Nope"));
        Assert.Equal(Status.InvalidArgument, error.Status);
        Assert.Throws<ArgumentNullException>(() => plugin.FieldCount(Refr, null!));
    }

    [Fact]
    public void FormLinkListOperationsEditByPath()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.Equal(2, plugin.FormLinkListCount(Flst, "FLST\\Items"));
        Assert.True(plugin.FormLinkListInsert(Flst, "FLST\\Items", 1, M(0x900)));
        Assert.True(plugin.FormLinkListSet(Flst, "FLST\\Items", 2, M(0x901)));
        Assert.Equal(3, plugin.FormLinkListCount(Flst, "FLST\\Items"));
        Assert.False(plugin.FormLinkListInsert(Flst, "FLST\\Items", 9, M(0x900)));
        Assert.False(plugin.FormLinkListSet(Flst, "FLST\\Items", 9, M(0x900)));
        Assert.False(plugin.FormLinkListRemove(Flst, "FLST\\Items", 9));
        Assert.False(plugin.FormLinkListClear(K(0x999), "FLST\\Items"));
        Assert.Throws<KeyNotFoundException>(() => plugin.FormLinkListCount(K(0x999), "FLST\\Items"));
        Assert.False(plugin.TryFormLinkListCount(K(0x999), "FLST\\Items", out var missing));
        Assert.Equal(0, missing);
        Assert.True(plugin.TryFormLinkListCount(Flst, "FLST\\Items", out var items));
        Assert.Equal(3, items);
        Assert.True(plugin.FormLinkListRemove(Flst, "FLST\\Items", 0));
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.FormLinkListRemove(Flst, "FLST\\Items", -1));

        foreach (var action in new Action[]
                 {
                     () => plugin.FormLinkListInsert(Flst, "FLST\\Items", 0, null),
                     () => plugin.FormLinkListSet(Flst, "FLST\\Items", 0, null),
                     () => plugin.FormLinkListInsert(Flst, "FLST\\Items", 0, new Radicle.Interop.FormKey("Other.esm", 1)),
                     () => plugin.FormLinkListCount(Flst, "FLST\\Nope"),
                     () => plugin.FormLinkListRemove(Refr, "FLST\\Items", 0),
                     () => plugin.FormLinkListClear(Refr, "FLST\\Items"),
                 })
        {
            var error = Assert.Throws<RadicleException>(action);
            Assert.Equal(Status.InvalidArgument, error.Status);
        }

        using (var reloaded = SaveAndReload(plugin, temp, out var bytes))
        {
            Assert.Equal(2, reloaded.FormLinkListCount(Flst, "FLST\\Items"));
            Assert.True(Contains(bytes, Encoding.ASCII.GetBytes("LNAM").Concat(new byte[] { 4, 0, 0x00, 0x09, 0, 0 }).ToArray()));
            Assert.True(Contains(bytes, Encoding.ASCII.GetBytes("LNAM").Concat(new byte[] { 4, 0, 0x01, 0x09, 0, 0 }).ToArray()));
        }

        Assert.True(plugin.FormLinkListClear(Flst, "FLST\\Items"));
        Assert.True(plugin.FormLinkListClear(Flst, "FLST\\Items"));
        Assert.Equal(0, plugin.FormLinkListCount(Flst, "FLST\\Items"));
    }

    [Fact]
    public void NullableListsTakeNullElements()
    {
        using var temp = new TempDirectory();
        using var plugin = Open(temp);

        Assert.True(plugin.FormLinkListInsert(Race, "RACE\\MalePresets", 1, null));
        Assert.Equal(2, plugin.FormLinkListCount(Race, "RACE\\MalePresets"));
        Assert.True(plugin.FormLinkListSet(Race, "RACE\\MalePresets", 0, null));
    }
}

public class BaseRecordTests
{
    [Fact]
    public void DecodesSkyAndBaseRecords()
    {
        using var temp = new TempDirectory();
        var colors = Enumerable.Range(0, 19 * 8).SelectMany(i => new byte[] { (byte)(i / 8), (byte)(i % 8), 0, 0 }).ToArray();
        var speedX = Enumerable.Range(0, 32).Select(i => (byte)i).ToArray();
        var speedY = Enumerable.Range(0, 32).Select(i => (byte)(200 - i)).ToArray();
        var cloudColors = Enumerable.Range(0, 32 * 8).SelectMany(i => new byte[] { (byte)(i / 8), (byte)(i % 8), 9, 255 }).ToArray();
        var cloudAlphas = F32(Enumerable.Range(0, 32 * 8).Select(i => i / 8f).ToArray());
        byte[] dalc(int slot) => slot == 7
            ? Enumerable.Range(0, 6).SelectMany(c => new byte[] { (byte)slot, (byte)c, 3, 0 }).Concat(new byte[] { 7, 8, 9, 0 }).Concat(BitConverter.GetBytes(1.5f)).ToArray()
            : Enumerable.Range(0, 6).SelectMany(c => new byte[] { (byte)slot, (byte)c, 3, 0 }).ToArray();
        var weatherLinks = new[]
        {
            ("LNAM", U32(16)), ("NNAM", U32(0x860)), ("NAM4", F32(Enumerable.Range(0, 32).Select(i => i / 8f).ToArray())),
            ("SNAM", U32(0x861, 2)), ("SNAM", U32(0, 0)), ("TNAM", U32(0x862)), ("TNAM", U32(0)),
            ("IMSP", U32(0x870, 0, 0, 0, 0, 0, 0, 0x877)), ("WGDR", U32(0, 0, 0, 0, 0, 0x878, 0, 0)), ("GNAM", U32(0x879)),
            ("MODL", Z("Sky\\Aurora.nif")), ("UNAM", U32(0x87A).Concat(F32(1.5f)).Concat(U32(0x87B)).ToArray()),
            ("VNAM", F32(0.25f)), ("WNAM", F32(0.75f)),
        };
        var light = U32(0, 256, 0x00FF8040, 0x400).Concat(F32(1, 75, 10, 0, 0, 0, 1, 2)).ToArray();
        var plugin = temp.Write("Sky.esm", Build(0x1, Array.Empty<string>(),
            Top("LIGH", new Rec("LIGH", 0x800, new[] { ("DATA", light), ("FNAM", F32(1)) })),
            Top("LAYR", new Rec("LAYR", 0x810, Array.Empty<(string, byte[])>()), new Rec("LAYR", 0x811, new[] { ("PNAM", U32(0x810)) })),
            Top("CLMT", new Rec("CLMT", 0x820, new[] { ("WLST", U32(0x830, 100, 0)) })),
            Top("WTHR", new Rec("WTHR", 0x830, new[] { ("NAM0", colors), ("FNAM", F32(10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140)), ("30TX", Z("Sky\\Cloud3.dds")), ("QNAM", speedX), ("RNAM", speedY), ("PNAM", cloudColors), ("JNAM", cloudAlphas), ("NAM1", U32(5)), ("MNAM", U32(0x850)) }.Concat(Enumerable.Range(0, 8).Select(i => ("DALC", dalc(i)))).Concat(weatherLinks).ToArray(), FormVersion: 119)),
            Top("SCOL", new Rec("SCOL", 0x840, new[] { ("ONAM", U32(0x850)), ("DATA", F32(1, 2, 3, 0, 0, 0, 1)) })),
            Top("REGN", new Rec("REGN", 0x860, new[] { ("RDAT", U32(3, 0x0A01)), ("RDWT", U32(0x830, 100, 0x850)) }))));
        using var env = RadicleEnvironment.Load(new[] { plugin });
        FormKey K(uint id) => new("Sky.esm", id);

        var lighting = env.Light(env.Winner(K(0x800))!.Value);
        Assert.Equal(256u, lighting.Data!.Radius);
        Assert.Equal(75f, lighting.Data.Fov);
        Assert.Equal(0x400u, lighting.Data.Flags);
        var flags = lighting.Data.FlagSet();
        Assert.True(flags.ShadowSpotlight);
        Assert.True(flags.IsSpot);
        Assert.True(flags.CastsShadows);
        Assert.False(flags.Flicker);
        Assert.False(flags.NonShadowSpotlight);
        Assert.Equal(new ByteColor(0x40, 0x80, 0xFF), lighting.Data.Color);
        Assert.Equal(1f, lighting.Fade);
        Assert.Null(env.LayerParent(env.Winner(K(0x810))!.Value));
        Assert.Equal(K(0x810), env.LayerParent(env.Winner(K(0x811))!.Value));
        var climate = env.Climate(env.Winner(K(0x820))!.Value);
        Assert.Equal(K(0x830), climate.Weathers.Single().Weather);
        Assert.Equal(100, climate.Weathers.Single().Chance);
        var weather = env.Weather(env.Winner(K(0x830))!.Value);
        Assert.Equal((19, 8), (weather.ColorGroups, weather.ColorTimes));
        Assert.Equal(new ByteColor(8, 1, 0), weather.Color(8, Weather.Day));
        Assert.Equal(new[] { 10f, 20f, 30f, 40f, 50f, 60f, 70f, 80f, 90f, 100f, 110f, 120f, 130f, 140f }, weather.FogDistances);
        Assert.Equal("Sky\\Cloud3.dds", weather.CloudTextures[3]);
        Assert.Null(weather.CloudTextures[0]);
        Assert.Equal(32, weather.CloudTextures.Count);
        Assert.Equal(speedX, weather.CloudSpeedX);
        Assert.Equal(speedY, weather.CloudSpeedY);
        Assert.Equal((32, 8), (weather.CloudColorLayers, weather.CloudColorTimes));
        Assert.Equal(new byte[] { 31, 7, 9, 255 }, weather.CloudColors[((31 * 8 + 7) * 4)..][..4]);
        Assert.Equal(31.875f, weather.CloudAlphas[31 * 8 + 7]);
        Assert.Equal(5u, weather.DisabledCloudLayers);
        Assert.Equal(K(0x850), weather.Precipitation);
        Assert.Equal(8, weather.Ambient.Count);
        Assert.Equal(new ByteColor(2, 5, 3), weather.Ambient[2].Directional[5]);
        Assert.Null(weather.Ambient[2].Specular);
        Assert.Equal((new ByteColor(7, 8, 9), 1.5f), (weather.Ambient[7].Specular, weather.Ambient[7].Fresnel));
        Assert.Equal(16u, weather.MaxCloudLayers);
        Assert.Equal(K(0x860), weather.VisualEffect);
        Assert.Equal(3.875f, weather.UnknownNam4[31]);
        Assert.Equal(new WeatherSound(K(0x861), 2), weather.Sounds[0]);
        Assert.Null(weather.Sounds[1].Sound);
        Assert.Equal(new FormKey?[] { K(0x862), null }, weather.SkyStatics);
        Assert.Equal(new FormKey?[] { K(0x870), null, null, null, null, null, null, K(0x877) }, weather.ImageSpaces);
        Assert.Equal(new FormKey?[] { null, null, null, null, null, K(0x878), null, null }, weather.GodRays);
        Assert.Equal(K(0x879), weather.SunGlareLensFlare);
        Assert.Equal("Sky\\Aurora.nif", weather.AuroraModel);
        Assert.Equal(new WeatherMagic(new WeatherMagicSlot(K(0x87A), 1.5f), new WeatherMagicSlot(K(0x87B), null)), weather.Magic);
        Assert.Equal((0.25f, 0.75f), (weather.VolatilityMult, weather.VisibilityMult));
        Assert.Equal(40f, weather.Fog(WeatherFogField.NightFar));
        Assert.Equal(new ByteColor(8, 1, 0), weather.Color(WeatherColorGroup.Horizon, WeatherTime.Day));
        var regionWeather = env.RegionWeathers(env.Winner(K(0x860))!.Value).Single();
        Assert.Equal((K(0x830), 100u, K(0x850), (byte)1, (byte)10),
                     (regionWeather.Weather, regionWeather.Chance, regionWeather.Global, regionWeather.Override, regionWeather.Priority));
        var part = env.StaticCollection(env.Winner(K(0x840))!.Value).Single();
        Assert.Equal(K(0x850), part.Static);
        Assert.Equal((1f, 2f, 3f), part.Placements.Single().Position);
    }

    [Fact]
    public void RegionsAtReturnsContainingRegionsByWeatherPriority()
    {
        using var temp = new TempDirectory();
        (string, byte[])[] Area(float x0, float y0, float x1, float y1) =>
            new[] { ("RPLI", U32(0)), ("RPLD", F32(x0, y0, x1, y0, x1, y1, x0, y1)) };
        Rec Region(uint id, uint world, (string, byte[])[] area, uint priority) =>
            new("REGN", id, new[] { ("WNAM", U32(world)) }.Concat(area).Concat(new[] { ("RDAT", U32(3, priority << 8)), ("RDWT", U32(0x830, 100, 0)) }).ToArray());
        var plugin = temp.Write("Sky.esm", Build(0x1, Array.Empty<string>(),
            Top("REGN",
                Region(0x860, 0x870, Area(0, 0, 10, 10), 5),
                Region(0x861, 0x870, Area(5, 5, 15, 15), 9),
                Region(0x862, 0x871, Area(0, 0, 10, 10), 20))));
        using var env = RadicleEnvironment.Load(new[] { plugin });
        FormKey K(uint id) => new("Sky.esm", id);

        Assert.Equal(new FormKey?[] { K(0x861), K(0x860) }, env.RegionsAt(K(0x870), 7f, 7f));
        Assert.Equal(new FormKey?[] { K(0x860) }, env.RegionsAt(K(0x870), 10f, 0f));
        Assert.Equal(new FormKey?[] { K(0x861) }, env.RegionsAt(K(0x870), 15f, 10f));
        Assert.Equal(new FormKey?[] { K(0x862) }, env.RegionsAt(K(0x871), 7f, 7f));
        Assert.Empty(env.RegionsAt(K(0x870), -1f, 5f));
        Assert.Empty(env.RegionsAt(K(0x8FF), 7f, 7f));
    }

    [Fact]
    public void MagicEffectsReadTheWinnersListWithMasterRelativeKeys()
    {
        using var temp = new TempDirectory();
        var efit = (float magnitude, uint area, uint duration) => F32(magnitude).Concat(U32(area, duration)).ToArray();
        var ctda = new byte[32];
        var master = temp.Write("Sky.esm", Build(0x1, Array.Empty<string>(),
            Top("ALCH",
                new Rec("ALCH", 0x870, new[] { ("EDID", Z("Stim")), ("EFID", U32(0x850)), ("EFIT", efit(5, 0, 0)) }),
                new Rec("ALCH", 0x871, new[] { ("EFID", U32(0x850)), ("EFIT", new byte[11]) }),
                new Rec("ALCH", 0x872, new[] { ("EDID", Z("Plain")) }))));
        var patch = temp.Write("Patch.esp", Build(0, new[] { "Sky.esm" },
            Top("ALCH", new Rec("ALCH", 0x870, new[] { ("EDID", Z("Stim")), ("EFID", U32(0x850)), ("EFIT", efit(50, 3, 0)),
                                                      ("EFID", U32(0x01000801)), ("EFIT", efit(2.5f, 0, 60)), ("CTDA", ctda) }))));
        using var env = RadicleEnvironment.Load(new[] { master, patch });
        FormKey K(string plugin, uint id) => new(plugin, id);

        var effects = env.MagicEffects(env.Winner(K("Sky.esm", 0x870))!.Value);
        Assert.Equal(new[]
        {
            new MagicEffectEntry(K("Sky.esm", 0x850), 50f, 3, 0, false),
            new MagicEffectEntry(K("Patch.esp", 0x801), 2.5f, 0, 60, true),
        }, effects);
        Assert.Empty(env.MagicEffects(env.Winner(K("Sky.esm", 0x872))!.Value));
        Assert.Equal(Native.Status.ParseError, Assert.Throws<RadicleException>(() => env.MagicEffects(env.Winner(K("Sky.esm", 0x871))!.Value)).Status);
    }

    [Fact]
    public void DecodesAndEvaluatesImageSpaceModifier()
    {
        using var temp = new TempDirectory();
        var dnam = new byte[252];
        Buffer.BlockCopy(U32(1), 0, dnam, 0, 4);
        Buffer.BlockCopy(F32(2f), 0, dnam, 4, 4);
        Buffer.BlockCopy(U32(1), 0, dnam, 200, 4);
        Buffer.BlockCopy(F32(0.25f, 0.75f), 0, dnam, 204, 8);
        dnam[224] = 1;
        dnam[225] = 0x05;

        var staticDnam = new byte[244];
        var hdrMultSig = "\u0000IAD";
        var cinSatMultSig = "\u0011IAD";
        var plugin = temp.Write("Imad.esm", Build(0x1, Array.Empty<string>(),
            Top("IMAD",
                new Rec("IMAD", 0x900, new[]
                {
                    ("EDID", Z("VaultWhiteout")),
                    ("DNAM", dnam),
                    ("TNAM", F32(0f, 1f, 0f, 0f, 0f, 1f, 0f, 1f, 0f, 0.5f)),
                    ("NAM3", F32(0f, 1f, 1f, 1f, 0f, 1f, 1f, 1f, 1f, 1f, 2f, 1f, 1f, 1f, 0f)),
                    ("BNAM", F32(0f, 0f, 1f, 4f)),
                    ("NAM5", F32(0f, 0.2f, 1f, 0.6f)),
                    (hdrMultSig, F32(0f, 1f, 2f, 3f)),
                    ("@IAD", F32(0f, 0.5f, 1f, 1.5f)),
                    (cinSatMultSig, F32(0f, 1f, 1f, 0f)),
                }),
                new Rec("IMAD", 0x901, new[]
                {
                    ("DNAM", staticDnam),
                    ("NAM5", F32(0f, 99f)),
                }, FormVersion: 113),
                new Rec("IMAD", 0x902, new[] { ("DNAM", new byte[240]) }))));

        using var env = RadicleEnvironment.Load(new[] { plugin });
        FormKey K(uint id) => new("Imad.esm", id);

        var mod = env.ImageSpaceModifier(env.Winner(K(0x900))!.Value);
        Assert.True(mod.HasData);
        Assert.True(mod.Animatable);
        Assert.Equal(1u, mod.AnimatableFlags);
        Assert.Equal(2f, mod.Duration);
        Assert.True(mod.RadialBlurUseTarget);
        Assert.Equal((0.25f, 0.75f), mod.RadialBlurCenter);
        Assert.True(mod.DofUseTarget);
        Assert.Equal((byte)0x05, mod.DofFlags);
        Assert.Equal(2, mod.TintKeys.Count);
        Assert.Equal(3, mod.FadeKeys.Count);
        Assert.Equal(5, mod.ScalarCurves.Count);

        var fadeMid = mod.EvaluateFade(0.5f);
        Assert.Equal(new ImadColorSample(1f, 1f, 1f, 0.5f), fadeMid);
        var tintMid = mod.EvaluateTint(0.5f);
        Assert.Equal(new ImadColorSample(0.5f, 0.5f, 0f, 0.25f), tintMid);
        Assert.Equal(2f, mod.EvaluateScalar(Native.ImadScalarCurve.BlurRadius, 0.5f));
        Assert.Equal(0.4f, mod.EvaluateScalar(Native.ImadScalarCurve.DofVignetteRadius, 0.5f), 4);
        Assert.Equal(2f, mod.EvaluateScalar(Native.ImadScalarCurve.HdrEyeAdaptSpeedMult, 1f));
        Assert.Equal(1f, mod.EvaluateScalar(Native.ImadScalarCurve.HdrEyeAdaptSpeedAdd, 0.5f));
        Assert.Equal(0.5f, mod.EvaluateScalar(Native.ImadScalarCurve.CinematicSaturationMult, 0.5f));
        Assert.Equal(7f, mod.EvaluateScalar(Native.ImadScalarCurve.MotionBlurStrength, 0.5f, 7f));

        var legacy = env.ImageSpaceModifier(env.Winner(K(0x901))!.Value);
        Assert.True(legacy.HasData);
        Assert.False(legacy.Animatable);
        Assert.Empty(legacy.Curve(Native.ImadScalarCurve.DofVignetteRadius));

        Assert.Equal(Native.Status.ParseError,
                     Assert.Throws<RadicleException>(() => env.ImageSpaceModifier(env.Winner(K(0x902))!.Value)).Status);
    }
}
