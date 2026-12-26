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

public class QuestRuntimeTests
{
    private static byte[] MakeQuestPlugin(ushort dnamFlags, int count)
    {
        var bytes = new List<byte>();
        void U8(byte value) => bytes.Add(value);
        void U16(ushort value)
        {
            U8((byte)(value & 0xFF));
            U8((byte)(value >> 8));
        }
        void U32(uint value)
        {
            U16((ushort)(value & 0xFFFF));
            U16((ushort)(value >> 16));
        }
        void Sig(string text)
        {
            for (var i = 0; i < 4; ++i) U8(i < text.Length ? (byte)text[i] : (byte)0);
        }
        void Sub(string signature, IReadOnlyList<byte> data)
        {
            Sig(signature);
            U16((ushort)data.Count);
            bytes.AddRange(data);
        }

        var tes4 = bytes.Count;
        Sig("TES4");
        U32(0);
        U32(0);
        U32(0);
        U16(0);
        U16(0);
        U16(131);
        U16(0);
        var hedr = new List<byte>();
        hedr.AddRange(BitConverter.GetBytes(1.0f));
        hedr.AddRange(BitConverter.GetBytes(2u));
        hedr.AddRange(BitConverter.GetBytes(0x900u));
        Sub("HEDR", hedr);
        PatchU32(bytes, tes4 + 4, (uint)(bytes.Count - (tes4 + 24)));

        var grup = bytes.Count;
        Sig("GRUP");
        U32(0);
        Sig("QUST");
        U32(0);
        U16(0);
        U16(0);
        U16(0);
        U16(0);

        var rec = bytes.Count;
        Sig("QUST");
        U32(0);
        U32(0);
        U32(0x00000800);
        U16(0);
        U16(0);
        U16(131);
        U16(0);
        Sub("EDID", Encoding.ASCII.GetBytes("TestQuest\0"));
        var dnam = new List<byte>();
        dnam.AddRange(BitConverter.GetBytes(dnamFlags));
        dnam.Add(0);
        dnam.Add(0);
        dnam.AddRange(BitConverter.GetBytes(0u));
        dnam.AddRange(BitConverter.GetBytes(0u));
        Sub("DNAM", dnam);
        Sub("VMAD", VmadBytes(count));
        PatchU32(bytes, rec + 4, (uint)(bytes.Count - (rec + 24)));

        PatchU32(bytes, grup + 4, (uint)(bytes.Count - grup));
        return bytes.ToArray();
    }

    private static List<byte> VmadBytes(int count)
    {
        var bytes = new List<byte>();
        void U8(byte value) => bytes.Add(value);
        void U16(ushort value)
        {
            U8((byte)(value & 0xFF));
            U8((byte)(value >> 8));
        }
        void U32(uint value)
        {
            U16((ushort)(value & 0xFFFF));
            U16((ushort)(value >> 16));
        }
        void Wstring(string text)
        {
            var data = Encoding.UTF8.GetBytes(text);
            U16((ushort)data.Length);
            foreach (var value in data) U8(value);
        }

        U16(5);
        U16(2);
        U16(1);
        Wstring("QuestScript");
        U8(0);
        U16(7);
        Wstring("Count");
        U8(3);
        U8(0);
        U32((uint)count);
        Wstring("Ratio");
        U8(4);
        U8(1);
        U32(BitConverter.ToUInt32(BitConverter.GetBytes(1.5f), 0));
        Wstring("Enabled");
        U8(5);
        U8(0);
        U8(1);
        Wstring("Label");
        U8(2);
        U8(0);
        Wstring("Café\tPatch");
        Wstring("Stages");
        U8(13);
        U8(0);
        U32(3);
        U32(1);
        U32(2);
        U32(3);
        Wstring("Embedded");
        U8(2);
        U8(0);
        Wstring("Garden\0Patch");
        Wstring("Empty");
        U8(2);
        U8(0);
        Wstring("");

        U8(0);
        U16(1);
        Wstring("QF_TestQuest");
        U8(0);
        U16(1);
        Wstring("Stage");
        U8(3);
        U8(0);
        U32(10);

        U16(10);
        U16(0);
        U32(0);
        U8(0);
        Wstring("QF_TestQuest");
        Wstring("Fragment_Stage_0010");

        U16(1);
        U16(0);
        U16(5);
        U32(0);
        U16(0);
        U16(2);
        U16(1);
        Wstring("AliasScript");
        U8(0);
        U16(1);
        Wstring("Target");
        U8(1);
        U8(0);
        U16(0);
        U16(5);
        U32(0x00012345);
        return bytes;
    }

    private static void PatchU32(List<byte> bytes, int offset, uint value)
    {
        bytes[offset] = (byte)(value & 0xFF);
        bytes[offset + 1] = (byte)((value >> 8) & 0xFF);
        bytes[offset + 2] = (byte)((value >> 16) & 0xFF);
        bytes[offset + 3] = (byte)((value >> 24) & 0xFF);
    }

    private static PluginFile LoadQuestPlugin(ushort dnamFlags, string root, int count = 7)
    {
        Directory.CreateDirectory(root);
        var path = Path.Combine(root, "Quests.esp");
        File.WriteAllBytes(path, MakeQuestPlugin(dnamFlags, count));
        return PluginFile.Read(path);
    }

    private static QuestRuntimeProperty Property(QuestRuntimeData data, string name)
    {
        foreach (var property in data.ScriptProperties)
            if (property.Name == name) return property;
        foreach (var property in data.FragmentProperties)
            if (property.Name == name) return property;
        throw new InvalidOperationException("no property named " + name);
    }

    private static QuestRuntimeData DecodeCount(int count, string root)
    {
        using var plugin = LoadQuestPlugin(1, root, count);
        return QuestRuntime.Decode(plugin, new FormKey("Quests.esp", 0x000800));
    }

    [Fact]
    public void DecodesScriptsFragmentsAndAliasScripts()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var plugin = LoadQuestPlugin(1, root);
        var data = QuestRuntime.Decode(plugin, new FormKey("Quests.esp", 0x000800));

        Assert.True(data.StartGameEnabled);
        Assert.Empty(data.Unsupported);
        Assert.Contains(new QuestRuntimeScript(QuestRuntime.QuestOwnedAlias, "QuestScript"), data.Scripts);
        Assert.Equal(7, data.ScriptProperties.Count);
        Assert.Equal("QF_TestQuest", data.FragmentScript);
        Assert.Single(data.FragmentProperties);
        Assert.Contains(new QuestRuntimeFragment(10, 0, "QF_TestQuest", "Fragment_Stage_0010"), data.Fragments);
        Assert.Contains(5, data.Aliases);
        Assert.Contains(new QuestRuntimeScript(5, "AliasScript"), data.AliasScripts);
        Assert.Single(data.AliasScriptProperties);
    }

    [Fact]
    public void EveryValueKindSurvives()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var plugin = LoadQuestPlugin(1, root);
        var data = QuestRuntime.Decode(plugin, new FormKey("Quests.esp", 0x000800));

        var integer = Property(data, "Count");
        Assert.Equal("QuestScript", integer.Script);
        Assert.Equal(3, integer.Type);
        Assert.Equal(0, integer.Flags);
        Assert.Equal(7, integer.Value.Integer);
        Assert.Null(integer.Value.Real);

        var real = Property(data, "Ratio");
        Assert.Equal(1, real.Flags);
        Assert.Equal(1.5f, real.Value.Real);
        Assert.Null(real.Value.Integer);

        var boolean = Property(data, "Enabled");
        Assert.True(boolean.Value.Boolean);

        var text = Property(data, "Label");
        Assert.Equal("Café\tPatch", text.Value.Text);

        var embedded = Property(data, "Embedded");
        var expectedBytes = new byte[] { 0x47, 0x61, 0x72, 0x64, 0x65, 0x6E, 0x00, 0x50, 0x61, 0x74, 0x63, 0x68 };
        Assert.NotNull(embedded.Value.TextBytes);
        Assert.True(expectedBytes.AsSpan().SequenceEqual(embedded.Value.TextBytes));
        Assert.Equal("Garden\0Patch", embedded.Value.Text);
        Assert.Equal(12, embedded.Value.Text!.Length);

        var empty = Property(data, "Empty");
        Assert.NotNull(empty.Value.TextBytes);
        Assert.Empty(empty.Value.TextBytes!);
        Assert.Equal(string.Empty, empty.Value.Text);

        var noString = Property(data, "Count");
        Assert.Null(noString.Value.Text);
        Assert.Null(noString.Value.TextBytes);

        var elements = Property(data, "Stages");
        Assert.Equal(3u, elements.Value.ElementCount);

        var fragment = Property(data, "Stage");
        Assert.Equal(string.Empty, fragment.Script);
        Assert.Equal(10, fragment.Value.Integer);
        Assert.Equal("QF_TestQuest", data.FragmentScript);

        var alias = Assert.Single(data.AliasScriptProperties);
        Assert.Equal(5, alias.Alias);
        Assert.Equal("AliasScript", alias.Script);
        Assert.Equal("Target", alias.Name);
        Assert.Equal(1, alias.Type);
        Assert.Equal(0x00012345u, alias.Value.ObjectFormId);
        Assert.Equal((short)5, alias.Value.Alias);
    }

    [Fact]
    public void StartGameFlagComesFromDnam()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var plugin = LoadQuestPlugin(0, root);
        var data = QuestRuntime.Decode(plugin, new FormKey("Quests.esp", 0x000800));

        Assert.False(data.StartGameEnabled);
        Assert.Empty(data.Unsupported);
    }

    [Fact]
    public void MissingQuestIsReportedAsUnsupported()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var plugin = LoadQuestPlugin(1, root);
        var data = QuestRuntime.Decode(plugin, new FormKey("Quests.esp", 0x000900));

        Assert.NotEmpty(data.Unsupported);
        Assert.Empty(data.Fragments);
        Assert.Empty(data.ScriptProperties);
    }

    [Fact]
    public void RowsAreTabSeparatedAndReleasable()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var plugin = LoadQuestPlugin(1, root);
        var rows = QuestRuntime.Rows(plugin, new FormKey("Quests.esp", 0x000800));

        Assert.Equal(6, rows.Length);
        Assert.Contains("quest\t000800:Quests.esp\t1", rows);
        Assert.Contains("fragment\t10\t0\tQF_TestQuest\tFragment_Stage_0010", rows);
        Assert.DoesNotContain(rows, row => row.Contains("property", StringComparison.Ordinal));
    }

    [Fact]
    public void EnvironmentRuntimeApisDecodeTheWinningQuest()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        var path = Path.Combine(root, "Quests.esp");
        Directory.CreateDirectory(root);
        File.WriteAllBytes(path, MakeQuestPlugin(1, 7));
        using var env = RadicleEnvironment.Load(new[] { path });
        using var plugin = PluginFile.Read(path);
        var quest = new FormKey("Quests.esp", 0x000800);

        Assert.Equal(QuestRuntime.Rows(plugin, quest), QuestRuntime.Rows(env, quest));
        var data = QuestRuntime.Decode(env, quest);
        Assert.Contains(new QuestRuntimeScript(QuestRuntime.QuestOwnedAlias, "QuestScript"), data.Scripts);
        Assert.Equal(7, Property(data, "Count").Value.Integer);
        Assert.Equal("Garden\0Patch", Property(data, "Embedded").Value.Text);
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => QuestRuntime.Rows(env, quest));
        Assert.Throws<ObjectDisposedException>(() => QuestRuntime.Properties(env, quest));
    }

    [Fact]
    public void TheRowApiCarriesNoPropertyValues()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        using var seven = LoadQuestPlugin(1, Path.Combine(root, "seven"), 7);
        using var ninetyNine = LoadQuestPlugin(1, Path.Combine(root, "ninety_nine"), 99);

        Assert.Equal(
            QuestRuntime.Rows(seven, new FormKey("Quests.esp", 0x000800)),
            QuestRuntime.Rows(ninetyNine, new FormKey("Quests.esp", 0x000800)));
    }

    [Fact]
    public void IntegerPropertyValuesAreDistinguishable()
    {
        using var temp = new TempDirectory();
        var root = temp.Path;
        var seven = DecodeCount(7, Path.Combine(root, "seven"));
        var ninetyNine = DecodeCount(99, Path.Combine(root, "ninety_nine"));

        Assert.Equal(7, Property(seven, "Count").Value.Integer);
        Assert.Equal(99, Property(ninetyNine, "Count").Value.Integer);
        Assert.NotEqual(seven.ScriptProperties, ninetyNine.ScriptProperties);
    }
}

public class MessageTests
{
    private static byte[] Dl(uint id, string text) =>
        U32(1, (uint)(4 + Z(text).Length), id, 0, (uint)Z(text).Length).Concat(Z(text)).ToArray();

    private static Rec Mesg(uint formId, params (string, byte[])[] subs) => new("MESG", formId, subs);

    [Fact]
    public void InlineMessageReadsTextButtonsFlagsSwfAndQuest()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(1, Array.Empty<string>(), Top("MESG", Mesg(0x800,
            ("FULL", Z("Title")), ("DESC", Z("Body")), ("ITXT", Z("Yes")), ("ITXT", Z("No")), ("DNAM", U32(3)),
            ("TNAM", U32(7)), ("SNAM", Z("msg.swf")), ("QNAM", U32(0x810))))));
        MessageRecord message;
        using (var env = RadicleEnvironment.Load(new[] { path }))
            message = env.Message(env.Winner(new FormKey("Mesg.esm", 0x800))!.Value);
        Assert.Equal("Title", message.Title);
        Assert.Equal("Body", message.Body);
        Assert.Equal(new[] { "Yes", "No" }, message.Buttons.ToArray());
        Assert.True(message.IsMessageBox);
        Assert.True(message.DelayInitialDisplay);
        Assert.Equal(7u, message.DisplayTime);
        Assert.Equal("msg.swf", message.Swf);
        Assert.Equal(new FormKey("Mesg.esm", 0x810), message.OwnerQuest);
    }

    [Fact]
    public void FlagBitsAreIndependentAndAbsentFieldsAreNull()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(1, Array.Empty<string>(), Top("MESG",
            Mesg(0x800, ("DNAM", U32(1))), Mesg(0x801, ("DNAM", U32(2))), Mesg(0x802, ("DNAM", U32(0))), Mesg(0x803))));
        using var env = RadicleEnvironment.Load(new[] { path });
        MessageRecord Read(uint id) => env.Message(env.Winner(new FormKey("Mesg.esm", id))!.Value);

        Assert.True(Read(0x800).IsMessageBox);
        Assert.False(Read(0x800).DelayInitialDisplay);
        Assert.False(Read(0x801).IsMessageBox);
        Assert.True(Read(0x801).DelayInitialDisplay);
        Assert.False(Read(0x802).IsMessageBox);
        Assert.False(Read(0x802).DelayInitialDisplay);
        var bare = Read(0x803);
        Assert.False(bare.IsMessageBox);
        Assert.False(bare.DelayInitialDisplay);
        Assert.Null(bare.DisplayTime);
        Assert.Null(bare.Title);
        Assert.Null(bare.Body);
        Assert.Null(bare.Swf);
        Assert.Null(bare.OwnerQuest);
        Assert.Empty(bare.Buttons);
    }

    [Fact]
    public void LocalizedMessageResolvesThroughStringsAndDlstringsAndMissingIdsAreNull()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(0x81, Array.Empty<string>(), Top("MESG",
            Mesg(0x800, ("FULL", U32(1)), ("DESC", U32(2)), ("ITXT", U32(3)), ("ITXT", U32(4)), ("DNAM", U32(1))),
            Mesg(0x801, ("FULL", U32(99)), ("DESC", U32(1)), ("ITXT", Z("inline"))))));
        temp.Write("Mesg_en.STRINGS", StringsWriter.Table((1, "Title"), (3, "Yes")));
        temp.Write("Mesg_en.DLSTRINGS", Dl(2, "Body"));
        using var env = RadicleEnvironment.Load(new[] { path });
        using var tables = StringTables.Load(env, temp.Path);

        var message = env.Message(env.Winner(new FormKey("Mesg.esm", 0x800))!.Value, tables);
        Assert.Equal("Title", message.Title);
        Assert.Equal("Body", message.Body);
        Assert.Equal(new[] { "Yes", string.Empty }, message.Buttons.ToArray());
        Assert.True(message.IsMessageBox);

        var missing = env.Message(env.Winner(new FormKey("Mesg.esm", 0x801))!.Value, tables);
        Assert.Null(missing.Title);
        Assert.Null(missing.Body);
        Assert.Equal(new[] { string.Empty }, missing.Buttons.ToArray());

        var untabled = env.Message(env.Winner(new FormKey("Mesg.esm", 0x800))!.Value);
        Assert.Null(untabled.Title);
        Assert.Null(untabled.Body);
        Assert.Equal(new[] { string.Empty, string.Empty }, untabled.Buttons.ToArray());
    }

    // Detects: an inline FULL decoded as UTF-8 instead of Windows-1252, so the lone 0xE9 would become U+FFFD instead of U+00E9.
    [Fact]
    public void InlineTextDecodesWindows1252()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(1, Array.Empty<string>(), Top("MESG",
            Mesg(0x800, ("FULL", new byte[] { 0x43, 0x61, 0x66, 0xE9, 0x00 })))));
        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal("Caf\u00e9", env.Message(env.Winner(new FormKey("Mesg.esm", 0x800))!.Value).Title);
    }

    // Detects: QNAM index 0 in a one-master plugin attributed to the owning plugin instead of its master.
    [Fact]
    public void OwnerQuestResolvesThroughTheOwningPluginsMasterTable()
    {
        using var temp = new TempDirectory();
        var master = temp.Write("Master.esm", Build(1, Array.Empty<string>(), Top("BOOK",
            new Rec("BOOK", 0x800, new[] { ("EDID", Z("Book")) }))));
        var patch = temp.Write("Patch.esp", Build(0, new[] { "Master.esm" }, Top("MESG",
            Mesg(0x01000801, ("QNAM", U32(0x00000810))))));
        using var env = RadicleEnvironment.Load(new[] { master, patch });
        var message = env.Message(env.Winner(new FormKey("Patch.esp", 0x801))!.Value);
        Assert.Equal(new FormKey("Master.esm", 0x810), message.OwnerQuest);
    }

    // Detects: an out-of-range QNAM master index throwing out of Message and discarding Title, Body and Buttons.
    [Fact]
    public void InvalidOwnerQuestMasterIndexLeavesTheRestOfTheMessageReadable()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(1, Array.Empty<string>(), Top("MESG", Mesg(0x800,
            ("FULL", Z("Title")), ("DESC", Z("Body")), ("ITXT", Z("Yes")), ("QNAM", U32(0x05000810))))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var message = env.Message(env.Winner(new FormKey("Mesg.esm", 0x800))!.Value);
        Assert.Null(message.OwnerQuest);
        Assert.Equal("Title", message.Title);
        Assert.Equal("Body", message.Body);
        Assert.Equal(new[] { "Yes" }, message.Buttons.ToArray());
    }

    // Detects: Message accepting StringTables loaded for a different environment and looking up another plugin's ids.
    [Fact]
    public void StringsFromAnotherEnvironmentAreRefused()
    {
        using var temp = new TempDirectory();
        var first = temp.Write("First.esm", Build(0x81, Array.Empty<string>(), Top("MESG", Mesg(0x800, ("FULL", U32(1))))));
        var second = temp.Write("Second.esm", Build(0x81, Array.Empty<string>(), Top("MESG", Mesg(0x800, ("FULL", U32(1))))));
        temp.Write("First_en.STRINGS", StringsWriter.Table((1, "One")));
        temp.Write("Second_en.STRINGS", StringsWriter.Table((1, "Two")));
        using var owner = RadicleEnvironment.Load(new[] { first });
        using var other = RadicleEnvironment.Load(new[] { second });
        using var tables = StringTables.Load(owner, temp.Path);
        var record = other.Winner(new FormKey("Second.esm", 0x800))!.Value;
        Assert.Throws<ArgumentException>(() => other.Message(record, tables));
        Assert.Equal("One", owner.Message(owner.Winner(new FormKey("First.esm", 0x800))!.Value, tables).Title);
    }

    [Fact]
    public void NonMessageRecordIsRefused()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Mesg.esm", Build(1, Array.Empty<string>(),
            Top("BOOK", new Rec("BOOK", 0x800, new[] { ("EDID", Z("Book")) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var record = env.Winner(new FormKey("Mesg.esm", 0x800))!.Value;
        Assert.Throws<ArgumentException>(() => env.Message(record));
        Assert.Throws<ArgumentException>(() => env.Message(default));
    }
}
