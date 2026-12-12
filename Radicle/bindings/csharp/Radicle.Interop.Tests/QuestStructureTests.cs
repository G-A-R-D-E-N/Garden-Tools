using System;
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

public class QuestStructureTests
{
    private static byte[] Condition(ushort function, bool opaque = false) =>
        (opaque ? new byte[] { 0, 0x12, 0x34, 0x56 } : new byte[4])
        .Concat(U32(0x3f800000, function, 0xfffffffd, 5, 2, 0x800, 0xffffffff)).ToArray();

    private static byte[] Fixture(bool localized = false, bool malformed = false, bool opaque = false, bool shortText = false) =>
        Build(localized ? 0x80u : 0u, Array.Empty<string>(), Top("QUST", new Rec("QUST", 0x800, new[]
        {
            ("EDID", Z("TestQuest")), ("CTDA", Condition(70, opaque)), ("NEXT", Array.Empty<byte>()),
            ("CTDA", Condition(277, opaque)), ("INDX", new byte[] { 10, 0, 2, 7 }), ("QSDT", new byte[] { 1 }),
            ("CTDA", malformed ? new byte[1] : Condition(72, opaque)), ("CIS1", Z("")), ("NAM2", Z("")),
            ("CNAM", localized ? U32(0x1234) : new byte[] { 0xe9, 0 }),
            ("QOBJ", new byte[] { 30, 0 }), ("FNAM", U32(2)), ("NNAM", localized ? (shortText ? new byte[] { 0x45, 0x23, 0 } : U32(0x2345)) : Z("")),
            ("QSTA", U32(0xffffffff, 6, 0x800)), ("CTDA", Condition(73, opaque)), ("ANAM", U32(3)),
            ("ALST", U32(1)), ("ALID", Z("ref")), ("FNAM", U32(7)), ("ALFI", U32(0xfffffffd)),
            ("ALFR", U32(0x800)), ("CTDA", Condition(74, opaque)), ("ALED", Array.Empty<byte>()),
            ("ALCS", U32(2)), ("ALMI", new byte[] { 2 })
        })));

    private static byte[] PackageFixture() =>
        Build(0u, Array.Empty<string>(), Top("QUST", new Rec("QUST", 0x800, new[]
        {
            ("EDID", Z("PackageQuest")), ("NEXT", Array.Empty<byte>()), ("ANAM", U32(4)),
            ("ALST", U32(1)), ("ALID", Z("one")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
            ("ALPC", U32(0x803)), ("ALED", Array.Empty<byte>()),
            ("ALST", U32(2)), ("ALID", Z("two")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
            ("ALPC", U32(0x802)), ("ALPC", U32(0x801)), ("ALED", Array.Empty<byte>()),
            ("ALST", U32(3)), ("ALID", Z("skip")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
            ("ALPC", U32(0)), ("ALPC", U32(0x07000805)), ("ALPC", U32(0x804)), ("ALED", Array.Empty<byte>()),
            ("ALST", U32(4)), ("ALID", Z("four")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
            ("ALPC", U32(0x805)), ("ALED", Array.Empty<byte>())
        })));

    [Fact]
    public void ReadsAliasLinksAndPackageEventTopics()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Quests.esp", Build(0u, Array.Empty<string>(),
            Top("QUST", new Rec("QUST", 0x800, new[]
            {
                ("EDID", Z("LinkQuest")), ("NEXT", Array.Empty<byte>()), ("ANAM", U32(1)),
                ("ALST", U32(1)), ("ALID", Z("loaded")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
                ("COCT", U32(1)), ("CNTO", U32(0x811, 3)), ("COED", U32(0x815, 0, 0x3f000000)),
                ("ALLA", U32(0x816, 2, 0, 5)), ("ALED", Array.Empty<byte>())
            })),
            Top("PACK", new Rec("PACK", 0x801, new[]
            {
                ("PKCU", U32(0, 0, 9)), ("POBA", Array.Empty<byte>()), ("INAM", U32(0)), ("PDTO", U32(0, 0x815)),
                ("POEA", Array.Empty<byte>()), ("INAM", U32(0)), ("PDTO", U32(1, 0x4F4C4548)),
                ("POCA", Array.Empty<byte>()), ("INAM", U32(0))
            }))));

        using var plugin = PluginFile.Read(path);
        var links = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800)).Aliases[0].Links!;
        Assert.Equal(new[] { QuestAliasLinkKind.Item, QuestAliasLinkKind.LinkedAlias, QuestAliasLinkKind.LinkedAlias },
            links.Select(link => link.Kind));
        Assert.Null(links[2].Form);
        Assert.Equal(5, links[2].Value);
        Assert.Equal(3, links[0].Value);
        Assert.Equal(new Radicle.Interop.FormKey("Quests.esp", 0x815), links[0].ItemExtra!.Owner);
        Assert.Equal(0.5f, links[0].ItemExtra!.Condition);
        Assert.Null(links[0].ItemExtra!.RequiredRank);
        Assert.Equal(2, links[1].Value);
        Assert.Null(links[1].ItemExtra);

        using var env = RadicleEnvironment.Load(new[] { path });
        var topics = env.Package(env.Winner(new Radicle.Interop.FormKey("Quests.esp", 0x801))!.Value).EventTopics!;
        Assert.Equal(new[] { PackageEvent.Begin, PackageEvent.End }, topics.Select(topic => topic.Event));
        Assert.Equal(new Radicle.Interop.FormKey("Quests.esp", 0x815), topics[0].Topic.Form);
        Assert.Equal("HELO", topics[1].Topic.Subtype);
    }

    [Fact]
    public void AliasPackagesKeepStoredOrderPerAlias()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", PackageFixture()));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        Assert.Equal(4, value.Aliases.Count);
        Assert.Equal(new[] { new Radicle.Interop.FormKey("Quests.esp", 0x803) }, value.Aliases[0].Packages);
        Assert.Equal(new[] { new Radicle.Interop.FormKey("Quests.esp", 0x802), new Radicle.Interop.FormKey("Quests.esp", 0x801) },
            value.Aliases[1].Packages);
        Assert.Equal(new[] { new Radicle.Interop.FormKey("Quests.esp", 0x804) }, value.Aliases[2].Packages);
        Assert.False(value.Aliases[2].Fill.Supported);
        Assert.Equal(new[] { new Radicle.Interop.FormKey("Quests.esp", 0x805) }, value.Aliases[3].Packages);
        Assert.True(value.Aliases[3].Fill.Supported);
    }

    private static byte[] PackageSkipFixture(bool dangling) =>
        Build(0u, Array.Empty<string>(), Top("QUST", new Rec("QUST", 0x800, new[]
        {
            ("EDID", Z("PackageQuest")), ("NEXT", Array.Empty<byte>()), ("ANAM", U32(2)),
            ("ALST", U32(1)), ("ALID", Z("one")), ("FNAM", U32(0)), ("ALFR", U32(0x800)),
            ("ALPC", U32(0x803)), ("ALPC", U32(0)), ("ALPC", U32(dangling ? 0x07000801u : 0x801u)),
            ("ALPC", U32(0x802)), ("ALED", Array.Empty<byte>())
        })));

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void AliasPackagesSkipNullAndDanglingWithFillUnsupported(bool dangling)
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", PackageSkipFixture(dangling)));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        var alias = Assert.Single(value.Aliases);
        var expected = dangling ? 2 : 3;
        Assert.Equal(expected, alias.Packages.Count);
        Assert.Equal(new Radicle.Interop.FormKey("Quests.esp", 0x803), alias.Packages[0]);
        Assert.Equal(new Radicle.Interop.FormKey("Quests.esp", 0x802), alias.Packages[^1]);
        Assert.Equal(!dangling, alias.Fill.Supported);
        Assert.Equal(dangling ? 1 : 0, value.Unsupported.Count);
    }

    [Fact]
    public void CopiesEveryStoredFamilyAndPreservesScopesAfterDisposal()
    {
        using var temp = new TempDirectory();
        var bytes = Fixture();
        QuestStoredStructure value;
        using (var plugin = PluginFile.Read(temp.Write("Quests.esp", bytes)))
        {
            value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
            Assert.Equal(bytes, plugin.ToBytes());
        }
        Assert.True(value.StagesSupported && value.ObjectivesSupported && value.AliasesSupported);
        Assert.Empty(value.Unsupported);
        var stage = Assert.Single(value.Stages);
        Assert.Equal((ushort)10, stage.Index);
        Assert.Equal((byte)7, stage.OpaqueByte);
        Assert.True(stage.IsStartup);
        Assert.Equal((ushort)10, value.StartStage);
        Assert.Equal(1, value.StartStageCount);
        var log = Assert.Single(stage.Logs);
        Assert.Equal(new byte[] { 0xe9 }, log.Text!.InlineBytes);
        Assert.Empty(log.NoteBytes!);
        var objective = Assert.Single(value.Objectives);
        Assert.Equal(30, objective.Index);
        Assert.Empty(objective.Text!.InlineBytes!);
        var target = Assert.Single(objective.Targets);
        Assert.Equal(-1, target.Alias);
        Assert.Equal(new Radicle.Interop.FormKey("Quests.esp", 0x800), target.Keyword);
        var alias = value.Aliases[0];
        Assert.Equal(Encoding.ASCII.GetBytes("ref"), alias.NameBytes);
        Assert.Equal(-3, alias.ForceIntoAlias);
        Assert.Equal(QuestFillType.SpecificReference, alias.Fill.Type);
        Assert.True(alias.Fill.Supported);
        Assert.Equal(QuestAliasKind.Collection, value.Aliases[1].Kind);
        Assert.Null(value.Aliases[1].Id);
        Assert.Empty(value.Aliases[0].Packages);
        Assert.Equal((byte)2, Assert.Single(value.Aliases[1].CollectionEntries).MaxInitialFillCount);
        Assert.Equal(new ushort[] { 70, 277, 72, 73, 74 },
            value.ConditionLists.SelectMany(list => list.Conditions).Select(c => c.Function));
        Assert.Equal(QuestScope.Dialogue, value.ConditionLists[0].Scope);
        Assert.Equal(QuestScope.StoryManager, value.ConditionLists[1].Scope);
        var scoped = value.ConditionLists.Single(list => list.Scope == QuestScope.LogEntry);
        Assert.Equal((nuint)0, scoped.Primary);
        Assert.Equal((nuint)0, scoped.Secondary);
        Assert.Empty(Assert.Single(scoped.Conditions).Parameter1Bytes!);
    }

    [Fact]
    public void LocalizedTextRetainsIds()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture(true)));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        Assert.Equal(0x1234u, value.Stages[0].Logs[0].Text!.StringId);
        Assert.Null(value.Stages[0].Logs[0].Text!.InlineBytes);
        Assert.Equal(0x2345u, value.Objectives[0].Text!.StringId);
    }

    [Fact]
    public void ShortLocalizedObjectiveTextIsReportedAsMalformed()
    {
        using var temp = new TempDirectory();
        var bytes = Fixture(localized: true, shortText: true);
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", bytes));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        var text = value.Objectives[0].Text!;
        Assert.Null(text.StringId);
        Assert.Null(text.InlineBytes);
        Assert.Equal(new byte[] { 0x45, 0x23, 0 }, text.MalformedBytes);
        Assert.Equal(bytes, plugin.ToBytes());
    }

    [Fact]
    public void OpaqueConditionPrefixesRemainSupportedAndByteExact()
    {
        using var temp = new TempDirectory();
        var bytes = Fixture(opaque: true);
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", bytes));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        Assert.Empty(value.Unsupported);
        Assert.All(value.ConditionLists, list => Assert.True(list.Supported));
        var conditions = value.ConditionLists.SelectMany(list => list.Conditions).ToArray();
        Assert.Equal(new ushort[] { 70, 277, 72, 73, 74 }, conditions.Select(c => c.Function));
        Assert.All(conditions, condition =>
        {
            Assert.Equal(0x3f800000u, condition.ComparisonRaw);
            Assert.Equal(-3, condition.Param1);
            Assert.Equal(5, condition.Param2);
            Assert.Equal(0x800u, condition.Reference);
        });
        Assert.Equal(bytes, plugin.ToBytes());
    }

    [Fact]
    public void UnsupportedListsAreObservableAndMissingRecordsFail()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture(malformed: true)));
        var value = QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800));
        var log = value.ConditionLists.Single(list => list.Scope == QuestScope.LogEntry);
        Assert.False(log.Supported);
        Assert.Empty(log.Conditions);
        Assert.Contains(value.Unsupported, item => item.Scope == QuestScope.LogEntry && item.Signature == "CTDA");
        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() =>
            QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x999))).Status);
        plugin.Dispose();
        Assert.Throws<ObjectDisposedException>(() =>
            QuestStructure.Read(plugin, new Radicle.Interop.FormKey("Quests.esp", 0x800)));
    }

    private static readonly Radicle.Interop.FormKey QuestKey = new("Quests.esp", 0x800);

    private static byte[] Override(params (ushort Index, byte Flags)[] stages) =>
        Build(0, new[] { "Quests.esp" }, Top("QUST", new Rec("QUST", 0x800,
            new[] { ("EDID", Z("TestQuest")) }
                .Concat(stages.Select(stage => ("INDX", new[] { (byte)stage.Index, (byte)(stage.Index >> 8), stage.Flags, (byte)0 })))
                .Append(("ANAM", U32(1))).ToArray())),
            Top("GLOB", new Rec("GLOB", 0x01000801, new[] { ("EDID", Z("TestGlobal")) })));

    private static RadicleEnvironment LoadWithOverride(TempDirectory temp, params (ushort Index, byte Flags)[] stages) =>
        RadicleEnvironment.Load(new[]
        {
            temp.Write("Quests.esp", Fixture()),
            temp.Write("Over.esp", Override(stages))
        });

    [Fact]
    public void ReadEnvReturnsTheWinnerAndItsStartStage()
    {
        using var temp = new TempDirectory();
        using var env = LoadWithOverride(temp, (99, 2), (98, 0));
        var read = QuestStructure.ReadEnv(env, QuestKey)!;
        Assert.Equal("Over.esp", read.Structure.SourcePlugin);
        Assert.Equal(new ushort[] { 99, 98 }, read.Structure.Stages.Select(stage => stage.Index));
        Assert.Equal((ushort)99, read.StartStage.Stage);
        Assert.Equal(1, read.StartStage.MarkedCount);
        Assert.True(read.StartStage.StagesSupported);
        Assert.Equal(read.Structure.StartStage, read.StartStage.Stage);
        Assert.Null(QuestStructure.ReadEnv(env, new Radicle.Interop.FormKey("Quests.esp", 0x8ff)));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            QuestStructure.ReadEnv(env, new Radicle.Interop.FormKey("Over.esp", 0x801))).Status);
    }

    [Theory]
    [InlineData(2, 2)]
    [InlineData(0, 0)]
    public void StartStageIsNullUnlessExactlyOneStageIsMarked(int marked, int flags)
    {
        using var temp = new TempDirectory();
        var stages = Enumerable.Range(0, Math.Max(marked, 1)).Select(i => ((ushort)(10 + i), (byte)flags)).ToArray();
        using var env = LoadWithOverride(temp, stages);
        var read = QuestStructure.ReadEnv(env, QuestKey)!;
        Assert.Null(read.StartStage.Stage);
        Assert.Equal(marked, read.StartStage.MarkedCount);
        Assert.Null(read.Structure.StartStage);
    }

    [Fact]
    public void StageWritesChangeOnlyTheStageArray()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.AddQuestStage(QuestKey, 20, 0));
        Assert.Throws<RadicleException>(() => plugin.AddQuestStage(QuestKey, 20, 0));
        Assert.True(plugin.SetQuestStageFlags(QuestKey, 10, 0));
        var value = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(new ushort[] { 10, 20 }, value.Stages.Select(stage => stage.Index));
        Assert.Equal((byte)7, value.Stages[0].OpaqueByte);
        Assert.Single(value.Stages[0].Logs);
        Assert.Null(value.StartStage);
        Assert.Single(value.Objectives);
        Assert.Equal(2, value.Aliases.Count);
        Assert.True(plugin.RemoveQuestStage(QuestKey, 10));
        Assert.False(plugin.RemoveQuestStage(QuestKey, 10));
        Assert.False(plugin.SetQuestStageFlags(QuestKey, 10, 2));
        Assert.False(plugin.AddQuestStage(new Radicle.Interop.FormKey("Quests.esp", 0x8ff), 1, 0));
        Assert.Equal(new ushort[] { 20 }, QuestStructure.Read(plugin, QuestKey).Stages.Select(stage => stage.Index));
    }

    [Fact]
    public void LogEntrySetKeepsConditionsAndTreatsAbsentValuesAsUnchanged()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.SetQuestLogEntry(QuestKey, 10, 0, 2, "Updated", note: "New note"));
        var structure = QuestStructure.Read(plugin, QuestKey);
        var log = Assert.Single(structure.Stages[0].Logs);
        Assert.Equal((byte)2, log.Flags);
        Assert.Equal(Encoding.ASCII.GetBytes("Updated"), log.Text!.InlineBytes);
        Assert.Equal(Encoding.ASCII.GetBytes("New note"), log.NoteBytes);
        var conditions = Assert.Single(structure.ConditionLists, item =>
            item.Scope == QuestScope.LogEntry && item.Primary == 0 && item.Secondary == 0);
        Assert.Single(conditions.Conditions);
        Assert.False(plugin.SetQuestLogEntry(QuestKey, 10, 1, 0));
        Assert.Throws<RadicleException>(() => plugin.SetQuestLogEntry(QuestKey, 10, 0, 0, textStringId: 5));
        structure = QuestStructure.Read(plugin, QuestKey);
        log = Assert.Single(structure.Stages[0].Logs);
        Assert.Equal((byte)2, log.Flags);
        Assert.Equal(Encoding.ASCII.GetBytes("Updated"), log.Text!.InlineBytes);
        Assert.Equal(Encoding.ASCII.GetBytes("New note"), log.NoteBytes);
    }

    [Fact]
    public void LogEntryAppendKeepsExistingLogAndItsConditions()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.AddQuestLogEntry(QuestKey, 10, 3, "Appended", note: "New note"));
        var structure = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(2, structure.Stages[0].Logs.Count);
        Assert.Equal((byte)1, structure.Stages[0].Logs[0].Flags);
        Assert.Equal(new byte[] { 0xe9 }, structure.Stages[0].Logs[0].Text!.InlineBytes);
        var appended = structure.Stages[0].Logs[1];
        Assert.Equal((byte)3, appended.Flags);
        Assert.Equal(Encoding.ASCII.GetBytes("Appended"), appended.Text!.InlineBytes);
        Assert.Equal(Encoding.ASCII.GetBytes("New note"), appended.NoteBytes);
        var existingConditions = Assert.Single(structure.ConditionLists, item =>
            item.Scope == QuestScope.LogEntry && item.Primary == 0 && item.Secondary == 0);
        Assert.Single(existingConditions.Conditions);
        var appendedConditions = Assert.Single(structure.ConditionLists, item =>
            item.Scope == QuestScope.LogEntry && item.Primary == 0 && item.Secondary == 1);
        Assert.Empty(appendedConditions.Conditions);
        Assert.False(plugin.AddQuestLogEntry(QuestKey, 99, 0));
        Assert.Throws<RadicleException>(() => plugin.AddQuestLogEntry(QuestKey, 10, 0, textStringId: 5));
        Assert.Equal(2, QuestStructure.Read(plugin, QuestKey).Stages[0].Logs.Count);
    }

    [Fact]
    public void ObjectiveWritesKeepTheRestAndCheckTextKind()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.AddQuestObjective(QuestKey, 40, 1, "Find it"));
        Assert.Throws<RadicleException>(() => plugin.AddQuestObjective(QuestKey, 41, 0, textStringId: 5));
        Assert.Throws<ArgumentException>(() => plugin.AddQuestObjective(QuestKey, 42, 0, "x", 5));
        Assert.True(plugin.SetQuestObjective(QuestKey, 30, 3));
        Assert.True(plugin.AddQuestObjectiveTarget(QuestKey, 30, 4, 9));
        Assert.True(plugin.AddQuestObjectiveTarget(QuestKey, 30, 5, 1, QuestKey));
        Assert.True(plugin.SetQuestObjectiveTarget(QuestKey, 30, 1, -2, 7, QuestKey));
        Assert.False(plugin.AddQuestObjectiveTarget(QuestKey, 99, 1, 0));
        var value = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(new ushort[] { 30, 40 }, value.Objectives.Select(objective => objective.Index));
        Assert.Equal(Encoding.ASCII.GetBytes("Find it"), value.Objectives[1].Text!.InlineBytes);
        Assert.Equal(3u, value.Objectives[0].Flags);
        Assert.Equal(new[] { -1, -2, 5 }, value.Objectives[0].Targets.Select(target => target.Alias));
        Assert.Equal(QuestKey, value.Objectives[0].Targets[1].Keyword);
        Assert.Equal(QuestKey, value.Objectives[0].Targets[2].Keyword);
        Assert.Single(value.Stages);
        Assert.Equal(2, value.Aliases.Count);
        Assert.True(plugin.RemoveQuestObjectiveTarget(QuestKey, 30, 1));
        Assert.False(plugin.RemoveQuestObjectiveTarget(QuestKey, 30, 9));
        Assert.True(plugin.RemoveQuestObjective(QuestKey, 40));
        Assert.False(plugin.RemoveQuestObjective(QuestKey, 40));
        Assert.Equal(2, QuestStructure.Read(plugin, QuestKey).Objectives[0].Targets.Count);
    }

    [Fact]
    public void AliasWritesAddReplaceAndRemoveById()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.AddQuestAlias(QuestKey, new QuestAliasEdit(QuestAliasKind.Collection, 0)));
        Assert.Equal(3, QuestStructure.Read(plugin, QuestKey).Aliases.Count);
        var added = new QuestAliasEdit(QuestAliasKind.Reference, 5)
        {
            Name = "Added", Flags = 3, FillType = QuestFillType.SpecificReference, Target = QuestKey
        };
        Assert.True(plugin.AddQuestAlias(QuestKey, added));
        Assert.Throws<RadicleException>(() => plugin.AddQuestAlias(QuestKey, added));
        var value = QuestStructure.Read(plugin, QuestKey);
        var alias = value.Aliases.Single(item => item.Id == 5u);
        Assert.Equal(Encoding.ASCII.GetBytes("Added"), alias.NameBytes);
        Assert.Equal(3u, alias.Flags);
        Assert.Equal(QuestFillType.SpecificReference, alias.Fill.Type);
        Assert.Equal(QuestKey, alias.Fill.Target);
        Assert.Throws<RadicleException>(() => plugin.AddQuestAlias(QuestKey,
            new QuestAliasEdit(QuestAliasKind.Reference, 6) { FillType = QuestFillType.CreateReference }));

        var replacement = new QuestAliasEdit(QuestAliasKind.Reference, 1)
        {
            Name = "renamed", Flags = 7, FillType = QuestFillType.UniqueActor, Target = QuestKey
        };
        Assert.True(plugin.ReplaceQuestAlias(QuestKey, 1, replacement));
        Assert.False(plugin.ReplaceQuestAlias(QuestKey, 9, replacement with { Id = 9 }));
        Assert.Throws<RadicleException>(() => plugin.ReplaceQuestAlias(QuestKey, 1, replacement with { Id = 2 }));
        value = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(Encoding.ASCII.GetBytes("renamed"), value.Aliases[0].NameBytes);
        Assert.Equal(QuestFillType.UniqueActor, value.Aliases[0].Fill.Type);
        var kept = value.ConditionLists.Single(list => list.Scope == QuestScope.Alias && list.Primary == 0);
        Assert.Equal((ushort)74, Assert.Single(kept.Conditions).Function);
        Assert.True(plugin.RemoveQuestAlias(QuestKey, 5));
        Assert.False(plugin.RemoveQuestAlias(QuestKey, 5));
        Assert.Equal(3, QuestStructure.Read(plugin, QuestKey).Aliases.Count);
    }

    [Fact]
    public void InlineTextIsStoredAsWindows1252()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        var stored = new byte[] { 0x43, 0x61, 0x66, 0xE9 };
        Assert.True(plugin.AddQuestObjective(QuestKey, 40, 0, "Café"));
        Assert.True(plugin.AddQuestAlias(QuestKey, new QuestAliasEdit(QuestAliasKind.Reference, 5) { Name = "Café" }));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.AddQuestObjective(QuestKey, 41, 0, "漢")).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.AddQuestAlias(QuestKey, new QuestAliasEdit(QuestAliasKind.Reference, 6) { Name = "漢" })).Status);
        var value = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(stored, value.Objectives[1].Text!.InlineBytes);
        Assert.Equal(stored, value.Aliases.Single(item => item.Id == 5u).NameBytes);
    }

    [Fact]
    public void AliasFlagsAreWrittenAndReplaceKeepsTheFill()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        Assert.True(plugin.AddQuestAlias(QuestKey, new QuestAliasEdit(QuestAliasKind.Reference, 5) { Name = "Five" }));
        Assert.Equal(0u, QuestStructure.Read(plugin, QuestKey).Aliases.Single(item => item.Id == 5u).Flags);
        Assert.True(plugin.ReplaceQuestAlias(QuestKey, 1, new QuestAliasEdit(QuestAliasKind.Reference, 1) { Name = "ref", Flags = 7 }));
        var kept = QuestStructure.Read(plugin, QuestKey).Aliases[0];
        Assert.Equal(7u, kept.Flags);
        Assert.Equal(QuestFillType.SpecificReference, kept.Fill.Type);
        Assert.Equal(QuestKey, kept.Fill.Target);
    }

    [Fact]
    public void ReorderWritesMoveMembersAndReportInvalidRequests()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));

        Assert.True(plugin.AddQuestStage(QuestKey, 20, 0));
        Assert.True(plugin.ReorderQuestStage(QuestKey, 20, 0));
        Assert.Equal(new ushort[] { 20, 10 }, QuestStructure.Read(plugin, QuestKey).Stages.Select(stage => stage.Index));
        Assert.False(plugin.ReorderQuestStage(QuestKey, 99, 0));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.ReorderQuestStage(QuestKey, 20, 2)).Status);

        Assert.True(plugin.AddQuestObjective(QuestKey, 40, 0));
        Assert.True(plugin.ReorderQuestObjective(QuestKey, 40, 0));
        Assert.Equal(new ushort[] { 40, 30 }, QuestStructure.Read(plugin, QuestKey).Objectives.Select(objective => objective.Index));
        Assert.False(plugin.ReorderQuestObjective(QuestKey, 99, 0));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.ReorderQuestObjective(QuestKey, 40, 2)).Status);

        Assert.True(plugin.AddQuestAlias(QuestKey, new QuestAliasEdit(QuestAliasKind.Reference, 5) { Name = "Moved", Flags = 3 }));
        Assert.True(plugin.ReorderQuestAlias(QuestKey, 5, 0));
        Assert.Equal(new uint?[] { 5, 1, null }, QuestStructure.Read(plugin, QuestKey).Aliases.Select(alias => alias.Id));
        Assert.False(plugin.ReorderQuestAlias(QuestKey, 99, 0));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.ReorderQuestAlias(QuestKey, 5, 3)).Status);
    }

    [Fact]
    public void AliasPackageWritesSetReplaceClearAndValidate()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Quests.esp", Fixture()));
        var pkgA = new Radicle.Interop.FormKey("Quests.esp", 0x811);
        var pkgB = new Radicle.Interop.FormKey("Quests.esp", 0x822);

        Assert.True(plugin.SetQuestAliasPackages(QuestKey, 1, new[] { pkgA }));
        var afterOne = QuestStructure.Read(plugin, QuestKey);
        Assert.Equal(new[] { pkgA }, afterOne.Aliases[0].Packages);
        Assert.Equal(QuestFillType.SpecificReference, afterOne.Aliases[0].Fill.Type);

        Assert.True(plugin.SetQuestAliasPackages(QuestKey, 1, new[] { pkgB, pkgA }));
        Assert.Equal(new[] { pkgB, pkgA }, QuestStructure.Read(plugin, QuestKey).Aliases[0].Packages);

        Assert.True(plugin.SetQuestAliasPackages(QuestKey, 1, Array.Empty<Radicle.Interop.FormKey>()));
        Assert.Empty(QuestStructure.Read(plugin, QuestKey).Aliases[0].Packages);

        Assert.False(plugin.SetQuestAliasPackages(QuestKey, 99, new[] { pkgA }));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() =>
            plugin.SetQuestAliasPackages(QuestKey, 1, new[] { new Radicle.Interop.FormKey("Missing.esm", 0x811) })).Status);
    }

    [Fact]
    public void AliasDisplayNameDecodesFromAldn()
    {
        using var temp = new TempDirectory();
        var questBytes = Build(0, Array.Empty<string>(), Top("QUST", new Rec("QUST", 0x800, new[]
        {
            ("EDID", Z("AldnQuest")),
            ("ANAM", U32(2)),
            ("ALST", U32(1)),
            ("ALID", Z("Named")),
            ("FNAM", U32(0)),
            ("ALFR", U32(0x800)),
            ("ALDN", U32(0x809)),
            ("ALED", Array.Empty<byte>()),
        })));
        var path = temp.Write("Aldn.esp", questBytes);
        using var env = RadicleEnvironment.Load(new[] { path });
        var read = QuestStructure.ReadEnv(env, new Radicle.Interop.FormKey("Aldn.esp", 0x800))!;
        var alias = Assert.Single(read.Structure.Aliases);
        Assert.Equal(new Radicle.Interop.FormKey("Aldn.esp", 0x809), alias.DisplayName);
    }
}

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

public class QuestRuntimeAttachmentTests
{
    private static readonly FormKey Quest = new("Quests.esp", 0x000800);

    private static QuestRuntimePropertyEntry ScriptProperty(string script, string name, byte type, int? value = null) =>
        new(QuestPropertyOwner.Script, -1, script, name, type, 0,
            new QuestRuntimeValue { Integer = value });

    private static QuestRuntimePropertyEntry AliasScriptProperty(int alias, string script, string name, byte type) =>
        new(QuestPropertyOwner.AliasScript, alias, script, name, type, 0, default);

    [Fact]
    public void AZeroPropertyScriptIsPreserved()
    {
        var rows = new[]
        {
            "quest\t000800:Quests.esp\t1",
            "script\tQF_Empty",
        };

        var data = QuestRuntime.DecodeRows(rows, Array.Empty<QuestRuntimePropertyEntry>(), Quest);

        var script = Assert.Single(data.Scripts);
        Assert.Equal(QuestRuntime.QuestOwnedAlias, script.Alias);
        Assert.Equal("QF_Empty", script.Script);
        Assert.Empty(data.ScriptProperties);
    }

    [Fact]
    public void IdenticalScriptsOnDifferentAliasesStaySeparate()
    {
        var rows = new[]
        {
            "alias\t0",
            "alias-script\t0\tQF_Alias",
            "alias\t1",
            "alias-script\t1\tQF_Alias",
        };
        var properties = new[]
        {
            AliasScriptProperty(0, "QF_Alias", "Target", 1),
            AliasScriptProperty(1, "QF_Alias", "Target", 1),
        };

        var data = QuestRuntime.DecodeRows(rows, properties, Quest);

        Assert.Equal(new[] { 0, 1 }, data.Aliases);
        Assert.Equal(2, data.AliasScripts.Count);
        Assert.Contains(new QuestRuntimeScript(0, "QF_Alias"), data.AliasScripts);
        Assert.Contains(new QuestRuntimeScript(1, "QF_Alias"), data.AliasScripts);
        Assert.Equal(2, data.AliasScriptProperties.Count);
        Assert.Equal(0, data.AliasScriptProperties[0].Alias);
        Assert.Equal(1, data.AliasScriptProperties[1].Alias);
    }

    [Fact]
    public void AliasScriptPropertiesKeepTheirAlias()
    {
        var properties = new[] { AliasScriptProperty(7, "QF_Alias", "Count", 3) };

        var property = Assert.Single(
            QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest).AliasScriptProperties);

        Assert.Equal(7, property.Alias);
        Assert.Equal("QF_Alias", property.Script);
        Assert.Equal("Count", property.Name);
        Assert.Equal(3, property.Type);
    }

    [Fact]
    public void EveryEmittedRowKindIsRepresented()
    {
        var rows = new[]
        {
            "quest\t000800:Quests.esp\t1",
            "script\tQF_TestQuest",
            "fragment-script\tQF_TestQuest",
            "fragment\t10\t0\tQF_TestQuest\tFragment_Stage_0010",
            "alias\t0",
            "alias-script\t0\tQF_TestQuest_Alias",
            "unsupported\talias fill",
        };
        var properties = new[]
        {
            ScriptProperty("QF_TestQuest", "Count", 3, 7),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, string.Empty, "Stage", 3, 0, default),
            AliasScriptProperty(0, "QF_TestQuest_Alias", "Target", 1),
        };

        var data = QuestRuntime.DecodeRows(rows, properties, Quest);

        Assert.True(data.StartGameEnabled);
        Assert.Single(data.Scripts);
        Assert.Single(data.ScriptProperties);
        Assert.Equal("QF_TestQuest", data.FragmentScript);
        Assert.Single(data.FragmentProperties);
        Assert.Single(data.Fragments);
        Assert.Single(data.Aliases);
        Assert.Single(data.AliasScripts);
        Assert.Single(data.AliasScriptProperties);
        Assert.Single(data.Unsupported);
    }

    [Fact]
    public void ScriptPropertiesKeepTheirOwningScript()
    {
        var properties = new[]
        {
            ScriptProperty("QF_A", "Count", 3, 7),
            ScriptProperty("QF_B", "Count", 3, 7),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(2, data.ScriptProperties.Count);
        Assert.Contains(new QuestRuntimeProperty("QF_A", "Count", 3, 0, new QuestRuntimeValue { Integer = 7 }),
            data.ScriptProperties);
        Assert.Contains(new QuestRuntimeProperty("QF_B", "Count", 3, 0, new QuestRuntimeValue { Integer = 7 }),
            data.ScriptProperties);
    }

    [Fact]
    public void FragmentPropertiesKeepTheirOwnScriptField()
    {
        var rows = new[] { "fragment-script\tQF_TestQuest" };
        var emptyScript = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, string.Empty, "Stage", 3, 0,
                new QuestRuntimeValue { Integer = 10 }),
        };
        var namedScript = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Fragment, -1, "QF_Other", "Stage", 3, 0,
                new QuestRuntimeValue { Integer = 10 }),
        };

        var data = QuestRuntime.DecodeRows(rows, emptyScript, Quest);

        Assert.Equal("QF_TestQuest", data.FragmentScript);
        var property = Assert.Single(data.FragmentProperties);
        Assert.Equal(string.Empty, property.Script);
        Assert.Equal(10, property.Value.Integer);

        var other = QuestRuntime.DecodeRows(rows, namedScript, Quest);

        Assert.Equal("QF_TestQuest", other.FragmentScript);
        Assert.Equal("QF_Other", Assert.Single(other.FragmentProperties).Script);
    }

    [Fact]
    public void EmbeddedNulBytesSurviveTheRowMapping()
    {
        var textBytes = new byte[] { 0x47, 0x61, 0x72, 0x64, 0x65, 0x6E, 0x00, 0x50, 0x61, 0x74, 0x63, 0x68 };
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Embedded", 2, 0,
                new QuestRuntimeValue { Text = Encoding.UTF8.GetString(textBytes) }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Empty", 2, 0,
                new QuestRuntimeValue { Text = string.Empty }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Count", 3, 0,
                new QuestRuntimeValue { Integer = 7 }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(3, data.ScriptProperties.Count);
        Assert.True(textBytes.AsSpan().SequenceEqual(data.ScriptProperties[0].Value.TextBytes!));
        Assert.Equal("Garden\0Patch", data.ScriptProperties[0].Value.Text);
        Assert.Equal(12, data.ScriptProperties[0].Value.Text!.Length);
        Assert.NotNull(data.ScriptProperties[1].Value.TextBytes);
        Assert.Empty(data.ScriptProperties[1].Value.TextBytes!);
        Assert.Equal(string.Empty, data.ScriptProperties[1].Value.Text);
        Assert.Null(data.ScriptProperties[2].Value.Text);
        Assert.Null(data.ScriptProperties[2].Value.TextBytes);
    }

    [Fact]
    public void Utf8TextSurvivesTheRowMapping()
    {
        var textBytes = new byte[] { 0x43, 0x61, 0x66, 0xC3, 0xA9 };
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Label", 2, 0,
                new QuestRuntimeValue { Text = Encoding.UTF8.GetString(textBytes) }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);
        var value = Assert.Single(data.ScriptProperties).Value;

        Assert.True(textBytes.AsSpan().SequenceEqual(value.TextBytes!));
        Assert.Equal("Café", value.Text);
    }

    [Fact]
    public void ValuesSurviveTheRowMapping()
    {
        var properties = new[]
        {
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Ratio", 4, 1,
                new QuestRuntimeValue { Real = 1.5f }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Enabled", 5, 0,
                new QuestRuntimeValue { Boolean = true }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Label", 2, 0,
                new QuestRuntimeValue { Text = "Garden\tPatch" }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Target", 1, 0,
                new QuestRuntimeValue { ObjectFormId = 0x00012345, Alias = 5 }),
            new QuestRuntimePropertyEntry(QuestPropertyOwner.Script, -1, "QF_A", "Stages", 13, 0,
                new QuestRuntimeValue { ElementCount = 3 }),
        };

        var data = QuestRuntime.DecodeRows(Array.Empty<string>(), properties, Quest);

        Assert.Equal(5, data.ScriptProperties.Count);
        Assert.Equal(1.5f, data.ScriptProperties[0].Value.Real);
        Assert.Equal(1, data.ScriptProperties[0].Flags);
        Assert.True(data.ScriptProperties[1].Value.Boolean);
        Assert.Equal("Garden\tPatch", data.ScriptProperties[2].Value.Text);
        Assert.Equal(0x00012345u, data.ScriptProperties[3].Value.ObjectFormId);
        Assert.Equal((short)5, data.ScriptProperties[3].Value.Alias);
        Assert.Equal(3u, data.ScriptProperties[4].Value.ElementCount);
    }

    private static uint FourCc(string text) =>
        (uint)text[0] | ((uint)text[1] << 8) | ((uint)text[2] << 16) | ((uint)text[3] << 24);

    private static byte[] F32(float value) => BitConverter.GetBytes(value);

    private static byte[] StoryCondition(ushort function) =>
        new byte[4].Concat(U32(0x3f800000, function, 0xfffffffd, 5, 2, 0x800, 0xffffffff)).ToArray();

    private static byte[] StoryManagerFixture(uint maxConcurrentOverride = 3u, bool malformed = false) =>
        Build(0u, Array.Empty<string>(),
            Top("SMEN", new Rec("SMEN", 0x800, new[]
            {
                ("EDID", Z("EventLoc")),
                ("PNAM", U32(0)),
                ("SNAM", U32(0)),
                ("CITC", U32(1)),
                ("CTDA", StoryCondition(70)),
                ("CIS1", Z("Region")),
                ("DNAM", U32((uint)StoryManagerNodeFlags.WarnIfNoChildQuestStarted)),
                ("XNAM", U32(5)),
                ("ENAM", U32(FourCc("CLOC")))
            })),
            Top("SMBN",
                new Rec("SMBN", 0x801, new[]
                {
                    ("EDID", Z("BranchB")),
                    ("PNAM", U32(0x800)),
                    ("SNAM", U32(0x802)),
                    ("CITC", U32(0)),
                    ("DNAM", U32((uint)StoryManagerNodeFlags.Random)),
                    ("XNAM", U32(2))
                }),
                new Rec("SMBN", 0x802, new[]
                {
                    ("EDID", Z("BranchA")),
                    ("PNAM", U32(0x800)),
                    ("SNAM", U32(0)),
                    ("CITC", U32(0)),
                    ("DNAM", U32(0)),
                    ("XNAM", U32(1))
                })),
            Top("SMQN", new Rec("SMQN", 0x803, malformed
                ? new[] { ("EDID", Z("BrokenQuestNode")), ("QNAM", U32(2)), ("NNAM", U32(0x900)) }
                : new[]
                {
                    ("EDID", Z("QuestNode")),
                    ("PNAM", U32(0x802)),
                    ("SNAM", U32(0)),
                    ("CITC", U32(1)),
                    ("CTDA", StoryCondition(277)),
                    ("CIS2", Z("Param")),
                    ("DNAM", U32((uint)(StoryManagerNodeFlags.DoAllBeforeRepeating | StoryManagerNodeFlags.SharesEvent))),
                    ("XNAM", U32(maxConcurrentOverride)),
                    ("MNAM", U32(2)),
                    ("HNAM", F32(12.5f)),
                    ("QNAM", U32(2)),
                    ("NNAM", U32(0x900)),
                    ("RNAM", F32(4.0f)),
                    ("NNAM", U32(0x901))
                })),
            Top("QUST",
                new Rec("QUST", 0x900, new[] { ("EDID", Z("QuestOne")) }),
                new Rec("QUST", 0x901, new[] { ("EDID", Z("QuestTwo")) })));

    [Fact]
    public void StoryManagerTreeAndNodeRoundTripThroughPluginAndEnvironment()
    {
        using var temp = new TempDirectory();
        var pluginPath = temp.Write("Story.esp", StoryManagerFixture());
        using var plugin = PluginFile.Read(pluginPath);

        var tree = StoryManager.ReadTree(plugin);
        Assert.Equal(4, tree.Nodes.Count);
        var rootIndex = Assert.Single(tree.Roots);
        var root = tree.Nodes[rootIndex];
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x800), root.Key);
        Assert.Equal(StoryManagerNodeKind.Event, root.Kind);
        Assert.Equal("EventLoc", root.EditorId);
        Assert.Equal(FourCc("CLOC"), root.EventType);
        Assert.Equal(StoryManagerNodeFlags.WarnIfNoChildQuestStarted, root.Flags);
        Assert.Equal(5u, root.MaxConcurrentQuests);
        var rootCond = Assert.Single(root.Conditions);
        Assert.Equal((ushort)70, rootCond.Function);
        Assert.Equal(Encoding.ASCII.GetBytes("Region"), rootCond.Parameter1Bytes);

        Assert.Equal(2, root.Children.Count);
        var firstBranch = tree.Nodes[root.Children[0]];
        var secondBranch = tree.Nodes[root.Children[1]];
        Assert.Equal("BranchA", firstBranch.EditorId);
        Assert.Equal("BranchB", secondBranch.EditorId);
        Assert.Equal(firstBranch.Key, secondBranch.PreviousNode);

        var leaf = tree.Nodes[Assert.Single(firstBranch.Children)];
        Assert.Equal(StoryManagerNodeKind.Quest, leaf.Kind);
        Assert.Equal(3u, leaf.MaxConcurrentQuests);
        Assert.Equal(2u, leaf.NumQuestsToRun);
        Assert.Equal(12.5f, leaf.HoursUntilReset);
        Assert.Equal(StoryManagerNodeFlags.DoAllBeforeRepeating | StoryManagerNodeFlags.SharesEvent, leaf.Flags);
        Assert.Equal(2, leaf.Quests.Count);
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x900), leaf.Quests[0].Quest);
        Assert.Equal(4.0f, leaf.Quests[0].HoursUntilReset);
        Assert.Equal(new Radicle.Interop.FormKey("Story.esp", 0x901), leaf.Quests[1].Quest);
        Assert.Null(leaf.Quests[1].HoursUntilReset);

        var single = StoryManager.ReadNode(plugin, leaf.Key);
        Assert.Equal(leaf.EditorId, single.EditorId);
        Assert.Equal(leaf.Quests, single.Quests);

        var patchBytes = Build(0u, new[] { "Story.esp" },
            Top("SMQN", new Rec("SMQN", 0x00000803u, new[]
            {
                ("EDID", Z("QuestNodeOverride")),
                ("PNAM", U32(0x00000802u)),
                ("SNAM", U32(0)),
                ("CITC", U32(0)),
                ("DNAM", U32((uint)StoryManagerNodeFlags.NumQuestsToRun)),
                ("XNAM", U32(9)),
                ("MNAM", U32(4)),
                ("HNAM", F32(1.5f)),
                ("QNAM", U32(1)),
                ("NNAM", U32(0x00000901u))
            })));
        var overridePath = temp.Write("Override.esp", patchBytes);
        using var env = RadicleEnvironment.Load(new[] { pluginPath, overridePath });

        var envTree = StoryManager.ReadTreeEnv(env);
        var envLeaf = Assert.Single(envTree.Nodes, n => n.Key == leaf.Key);
        Assert.Equal("Override.esp", envLeaf.SourcePlugin);
        Assert.Equal("QuestNodeOverride", envLeaf.EditorId);
        Assert.Equal(9u, envLeaf.MaxConcurrentQuests);
        Assert.Equal(4u, envLeaf.NumQuestsToRun);
        Assert.Equal(1.5f, envLeaf.HoursUntilReset);
        Assert.Single(envLeaf.Quests);

        var envNode = StoryManager.ReadNodeEnv(env, leaf.Key);
        Assert.NotNull(envNode);
        Assert.Equal("Override.esp", envNode!.SourcePlugin);
        Assert.Null(StoryManager.ReadNodeEnv(env, new Radicle.Interop.FormKey("Story.esp", 0x999)));
    }

    [Fact]
    public void StoryManagerRejectsMalformedNodeWithParseError()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("BadStory.esp", StoryManagerFixture(malformed: true)));
        var ex = Assert.Throws<RadicleException>(() => StoryManager.ReadTree(plugin));
        Assert.Equal(Status.ParseError, ex.Status);
    }
}
