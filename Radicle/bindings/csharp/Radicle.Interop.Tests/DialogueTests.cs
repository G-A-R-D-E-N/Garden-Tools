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

public class DialogueTests
{
    private static byte[] U16(ushort value) => BitConverter.GetBytes(value);
    private static byte[] Response(byte number) => U32(0x810).Concat(new[] { number }).Concat(U32(0x811))
        .Concat(new byte[] { 0xAB, 90, 0 }).Concat(U32(uint.MaxValue, 42)).ToArray();
    private static byte[] Condition(ushort function) => new byte[] { 0xE1, 0, 0, 0 }.Concat(U32(0x80000000))
        .Concat(U16(function)).Concat(U16(0)).Concat(U32(unchecked((uint)-7), 99, 0, 0, uint.MaxValue)).ToArray();

    [Fact]
    public void TopicGetterKeepsRawSubtypeBytesAndAbsentValues()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("DIAL", new Rec("DIAL", 0x800,
            new[] { ("DATA", new byte[] { 0xA5, 0x80, 0xFF, 0xFE }), ("PNAM", F32(7.5f)), ("TIFC", U32(3)),
                ("SNAM", new byte[] { 67, 66, 65, 0 }), ("QNAM", U32(0x810)) }), new Rec("DIAL", 0x801, Array.Empty<(string, byte[])>()))));
        Radicle.Interop.DialogueTopic topic;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            topic = env.DialogueTopic(env.Winner(new FormKey("Dialogue.esm", 0x800))!.Value);
            Assert.Null(env.DialogueTopic(env.Winner(new FormKey("Dialogue.esm", 0x801))!.Value).Subtype);
        }
        Assert.Equal((ushort)0xFEFF, topic.Subtype); Assert.Equal((byte)0xA5, topic.Flags); Assert.Equal((byte)0x80, topic.Category);
        Assert.Equal(7.5f, topic.Priority); Assert.Equal(3u, topic.InfoCount); Assert.Equal(new byte[] { 67, 66, 65, 0 }, topic.SubtypeName);
        Assert.Equal(new FormKey("Dialogue.esm", 0x810), topic.Quest); Assert.Null(topic.Branch);
    }

    [Fact]
    public void InfoGetterCopiesScopedResponsesRawConditionsAndInlineText()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("INFO", new Rec("INFO", 0x800, new[] {
            ("ENAM", U32(0xFFFF8001)), ("TRDA", Response(1)), ("NAM1", Z("first")), ("SNAM", U32(0x813)),
            ("TRDA", Response(2)), ("NAM1", Z("second")), ("LNAM", U32(0x814)), ("CTDA", Condition(14)),
            ("CIS1", Z("operand")), ("RNAM", Z("prompt")) }))));
        Radicle.Interop.DialogueInfo info;
        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            var record = env.Winner(new FormKey("Dialogue.esm", 0x800))!.Value;
            info = env.DialogueInfo(record);
            using var tables = StringTables.Load(env, temp.Path);
            Assert.Equal("first", Encoding.UTF8.GetString(tables.ResolveDialogueText(record, "NAM1", info.Responses[0].Text)!));
        }
        Assert.Equal(2, info.Responses.Count); Assert.Equal("first", info.Responses[0].Text.Text); Assert.Equal("second", info.Responses[1].Text.Text);
        Assert.Equal(new FormKey("Dialogue.esm", 0x813), info.Responses[0].SpeakerIdle); Assert.Null(info.Responses[1].SpeakerIdle);
        Assert.Equal(new FormKey("Dialogue.esm", 0x814), info.Responses[1].ListenerIdle); Assert.Equal(-1, info.Responses[0].CameraTargetAlias);
        Assert.Equal((ushort)0xFFFF, info.ResetTimeEncoded); Assert.Equal(24.0, info.ResetHours); Assert.Equal("prompt", info.Prompt.Text);
        var c = Assert.Single(info.Conditions); Assert.Equal((byte)0xE1, c.FlagsByte); Assert.Equal(-7, c.Param1); Assert.Equal("operand", c.Parameter1String);
    }

    [Fact]
    public void InfoTextIdsUseTheExistingIlAndNormalStringTables()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(0x81, Array.Empty<string>(), Top("INFO", new Rec("INFO", 0x800,
            new[] { ("TRDA", Response(1)), ("NAM1", U32(123)), ("RNAM", U32(456)) }))));
        temp.Write("Dialogue_en.STRINGS", StringsWriter.Table((456, "prompt")));
        var il = U32(1, 13, 123, 0, 9).Concat(Z("response")).ToArray();
        temp.Write("Dialogue_en.ILSTRINGS", il);
        using var env = RadicleEnvironment.Load(new[] { path }); using var tables = StringTables.Load(env, temp.Path);
        var record = env.Winner(new FormKey("Dialogue.esm", 0x800))!.Value; var info = env.DialogueInfo(record);
        Assert.Equal(NameKind.StringId, info.Responses[0].Text.Kind); Assert.Equal(123u, info.Responses[0].Text.StringId);
        Assert.Equal("response", Encoding.ASCII.GetString(tables.ResolveDialogueText(record, "NAM1", info.Responses[0].Text)!));
        Assert.Null(info.ResetHours);
        Assert.Equal("prompt", Encoding.ASCII.GetString(tables.ResolveDialogueText(record, "RNAM", info.Prompt)!));
        Assert.Null(tables.ResolveDialogueText(record, "NAM1", new(NameKind.StringId, null, 999)));
    }

    [Fact]
    public void ResolveDialogueTextReturnsNullForAbsentAndMalformedAndUtf8ForInline()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(0x81, Array.Empty<string>(), Top("INFO", new Rec("INFO", 0x800,
            new[] { ("TRDA", Response(1)), ("NAM1", U32(123)), ("RNAM", U32(456)) }))));
        temp.Write("Dialogue_en.STRINGS", StringsWriter.Table((456, "prompt")));
        temp.Write("Dialogue_en.ILSTRINGS", U32(1, 13, 123, 0, 9).Concat(Z("response")).ToArray());
        using var env = RadicleEnvironment.Load(new[] { path }); using var tables = StringTables.Load(env, temp.Path);
        var record = env.Winner(new FormKey("Dialogue.esm", 0x800))!.Value;

        Assert.Null(tables.ResolveDialogueText(record, "NAM1", new(NameKind.Absent, null, 123)));
        Assert.Null(tables.ResolveDialogueText(record, "NAM1", new(NameKind.Malformed, null, 123)));
        Assert.Equal(new byte[] { 0x63, 0x61, 0x66, 0xC3, 0xA9 }, tables.ResolveDialogueText(record, "NAM1", new(NameKind.Inline, "café", 0)));
    }

    [Fact]
    public void SceneSpecCreatesAPhaseAndRefusesAnIndexPastTheEnd()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Dialogue.esm",
            Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x800, new[] { ("PNAM", U32(0x812)) })))));
        var key = new FormKey("Dialogue.esm", 0x800);
        Assert.True(plugin.ApplySceneSpec(key, "phase", 0, "{\"name\":\"Made\"}"));
        Assert.Throws<RadicleException>(() => plugin.ApplySceneSpec(key, "phase", 5, "{\"name\":\"Skip\"}"));
        Assert.False(plugin.ApplySceneSpec(new FormKey("Dialogue.esm", 0x999), "scene", 0, "{}"));
        var path = Path.Combine(temp.Path, "Saved.esm"); plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal("Made", Assert.Single(env.Scene(env.Winner(new FormKey("Saved.esm", 0x800))!.Value).Phases).Name);
    }

    [Fact]
    public void SceneGetterCopiesScopedGroupsAndOpaqueActionPayloads()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x800, new[] {
            ("FNAM", U32(0x80000001)), ("HNAM", Array.Empty<byte>()), ("NAM0", Z("phase")), ("CTDA", Condition(14)),
            ("NEXT", Array.Empty<byte>()), ("CTDA", Condition(15)), ("NEXT", Array.Empty<byte>()), ("FNAM", U16(0x8001)),
            ("SCQS", U32(0x000AFFFF)), ("HNAM", Array.Empty<byte>()), ("ALID", U32(uint.MaxValue)), ("LNAM", U32(2)), ("DNAM", U32(4)),
            ("ANAM", U16(2)), ("NAM0", Z("action")), ("ALID", U32(8)), ("INAM", U32(9)), ("FNAM", U32(16)),
            ("SNAM", U32(65537)), ("ENAM", U32(uint.MaxValue)), ("SNAM", F32(10)), ("PNAM", U32(0x813)), ("ANAM", Array.Empty<byte>()),
            ("PNAM", U32(0x812)), ("CTDA", Condition(16)) }))));
        Radicle.Interop.Scene scene;
        using (var env = RadicleEnvironment.Load(new[] { path })) scene = env.Scene(env.Winner(new FormKey("Dialogue.esm", 0x800))!.Value);
        Assert.Equal(0x80000001u, scene.Flags); Assert.Equal(new FormKey("Dialogue.esm", 0x812), scene.ParentQuest);
        var phase = Assert.Single(scene.Phases); Assert.Equal((ushort)0x8001, phase.Flags); Assert.Equal((short)-1, phase.QuestStages!.Value.Start);
        Assert.Equal((ushort)14, Assert.Single(phase.StartConditions).Function); Assert.Equal((ushort)15, Assert.Single(phase.CompletionConditions).Function);
        Assert.Equal(-1, Assert.Single(scene.Actors).Alias); var action = Assert.Single(scene.Actions); Assert.Equal(8, action.ActorAlias);
        Assert.Equal(65537u, action.StartPhase); Assert.Equal(uint.MaxValue, action.EndPhase);
        Assert.Equal("SNAM", action.Payload[0].Signature); Assert.Equal(F32(10), action.Payload[0].Bytes);
        Assert.Equal("PNAM", action.Payload[1].Signature); Assert.Equal((ushort)16, Assert.Single(scene.Conditions).Function);
    }

    [Fact]
    public void SceneActionTypeNamesCoverTheNamedIdsAndLeaveUnknownIdsEmpty()
    {
        Assert.Equal("dialogue", RadicleEnvironment.SceneActionTypeName(0));
        Assert.Equal("player_dialogue", RadicleEnvironment.SceneActionTypeName(3));
        Assert.Equal("radio", RadicleEnvironment.SceneActionTypeName(6));
        Assert.Equal(string.Empty, RadicleEnvironment.SceneActionTypeName(7));
        Assert.Equal(string.Empty, RadicleEnvironment.SceneActionTypeName(0xFFFF));
    }

    private static (string, byte[])[] ActionGroup(ushort type, params (string, byte[])[] payload) =>
        new[] { ("ANAM", U16(type)), ("ALID", U32(1)), ("INAM", U32(0)), ("FNAM", U32(0x10000)), ("SNAM", U32(0)), ("ENAM", U32(1)) }
            .Concat(payload).Append(("ANAM", Array.Empty<byte>())).ToArray();
    private static (string, byte[])[] Cat(params (string, byte[])[][] parts) => parts.SelectMany(part => part).ToArray();
    private static byte[] Wide(string text) => U16((ushort)text.Length).Concat(Encoding.ASCII.GetBytes(text)).ToArray();
    private static FormKey Key(uint id) => new("Dialogue.esm", id);

    private static byte[] InfoVmad(byte flags, params (byte Unknown, string Function)[] rows)
    {
        var bytes = U16(5).Concat(U16(2)).Concat(U16(0)).Concat(new byte[] { 3, flags }).Concat(Wide("PF_Info"))
            .Concat(new byte[] { 0 }).Concat(U16(1)).Concat(Wide("Caps")).Concat(new byte[] { 1, 1 })
            .Concat(U16(0)).Concat(U16(0xFFFF)).Concat(U32(0xF));
        foreach (var (unknown, function) in rows) bytes = bytes.Concat(new[] { unknown }).Concat(Wide("PF_Info")).Concat(Wide(function));
        return bytes.ToArray();
    }

    [Fact]
    public void SceneExposesTheTailQuestStagesAndEveryActionTargetSubtype()
    {
        using var temp = new TempDirectory();
        var subs = Cat(
            ActionGroup(0, ("DATA", U32(0x810)), ("DMAX", F32(5f)), ("DMIN", F32(1f)), ("CRIS", F32(60f, 2f)), ("DEMO", U32(5)),
                ("DEVA", U32(40)), ("HTID", U32(2, uint.MaxValue)), ("VENC", U32(0x811)), ("ONAM", U32(0x812)), ("PNAM", U32(0x813))),
            ActionGroup(1, ("PNAM", U32(0x820)), ("PNAM", U32(0x821))),
            ActionGroup(2, ("SNAM", F32(9f)), ("SCQS", U16(20)), ("TNAM", F32(3f))),
            ActionGroup(3, ("PTOP", U32(0x830)), ("NTOP", U32(0x831)), ("VENC", U32(0x832)), ("DTID", U32(7)), ("ONAM", U32(0x833)),
                ("NPOT", U32(0x834)), ("NPOS", U32(0x835)), ("DTGT", U32(4))),
            ActionGroup(4, ("STSC", U32(0x850)), ("LCEP", U32(0x851)), ("INTT", U16(3)), ("SSPN", Z("Phase2")), ("CITC", U32(1)),
                ("CTDA", Condition(14)), ("LCEP", U32(0x852)), ("HTID", Array.Empty<byte>())),
            ActionGroup(5, ("PTOP", U32(0x840)), ("QTOP", U32(0x841)), ("DALC", U32(0x842)), ("DTID", U32(8, 9))),
            ActionGroup(6, ("DATA", U32(0x860)), ("HTID", U32(0x861)), ("DMAX", F32(7f)), ("VENC", U32(0x862))),
            new[] { ("PNAM", U32(0x812)), ("INAM", U32(6)), ("CRIS", F32(75f)), ("SCQS", U16(0xFFFF).Concat(U16(5)).ToArray()),
                ("TNAM", U32(0x870)) });
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x800, subs))));
        Radicle.Interop.Scene scene;
        using (var env = RadicleEnvironment.Load(new[] { path })) scene = env.Scene(env.Winner(Key(0x800))!.Value);
        Assert.Equal(((short)-1, (short)5), scene.QuestStages!.Value);
        Assert.Equal(7, scene.Actions.Count);
        Assert.Equal(Key(0x870), scene.TemplateScene); Assert.Equal(6u, scene.LastActionIndex); Assert.Equal(75f, scene.FovOverride);
        var dialogue = Assert.IsType<DialogueActionTarget>(scene.Actions[0].Target);
        Assert.False(dialogue.Malformed); Assert.Equal(Key(0x810), dialogue.Topic); Assert.Equal(Key(0x811), dialogue.DialogueSubtype);
        Assert.Equal(Key(0x812), dialogue.AudioOutputOverride); Assert.Equal(Key(0x813), dialogue.AnimArchType);
        Assert.Equal(5f, dialogue.LoopingMaxSeconds); Assert.Equal(1f, dialogue.LoopingMinSeconds);
        Assert.Equal(60f, dialogue.Camera!.Value.Fov); Assert.Equal(2f, dialogue.Camera!.Value.Rate);
        Assert.Equal(SceneEmotionType.Happy, dialogue.EmotionType); Assert.Equal(40u, dialogue.EmotionValue);
        Assert.Equal(new[] { 2, -1 }, dialogue.HeadtrackingAliases);
        var package = Assert.IsType<PackageActionTarget>(scene.Actions[1].Target);
        Assert.Equal(new[] { Key(0x820), Key(0x821) }, package.Packages);
        var timer = Assert.IsType<TimerActionTarget>(scene.Actions[2].Target);
        Assert.Equal(9f, timer.MaxSeconds); Assert.Equal(3f, timer.MinSeconds); Assert.Equal((short)20, timer.QuestStage);
        var player = Assert.IsType<PlayerDialogueActionTarget>(scene.Actions[3].Target);
        Assert.Equal(Key(0x830), player.PlayerResponses.Positive); Assert.Equal(Key(0x831), player.PlayerResponses.Negative);
        Assert.Equal(Key(0x832), player.PlayerSubtypes.Positive); Assert.Equal(Key(0x833), player.AudioOutputOverride);
        Assert.Equal(Key(0x834), player.NpcResponses.Positive); Assert.Equal(Key(0x835), player.NpcSubtypes.Positive);
        Assert.Null(player.PlayerResponses.Neutral); Assert.Equal(new[] { 7 }, player.NpcHeadtrackingAliases);
        Assert.Equal(4, player.DialogueTargetActor);
        var start = Assert.IsType<StartSceneActionTarget>(scene.Actions[4].Target);
        Assert.Equal(Key(0x850), start.Topic); Assert.True(start.EndSceneSayGreeting); Assert.Equal(2, start.Entries.Count);
        Assert.Equal(Key(0x851), start.Entries[0].Scene); Assert.Equal((ushort)3, start.Entries[0].PhaseIndex);
        Assert.Equal("Phase2", start.Entries[0].PhaseName); Assert.Equal((ushort)14, Assert.Single(start.Entries[0].Conditions).Function);
        Assert.Equal(Key(0x852), start.Entries[1].Scene); Assert.Null(start.Entries[1].PhaseName); Assert.Empty(start.Entries[1].Conditions);
        var reply = Assert.IsType<NpcResponseActionTarget>(scene.Actions[5].Target);
        Assert.Equal(Key(0x840), reply.PlayerResponses.Positive); Assert.Equal(Key(0x841), reply.PlayerResponses.Question);
        Assert.Equal(Key(0x842), reply.PlayerSubtypes.Question); Assert.Equal(new[] { 8, 9 }, reply.NpcHeadtrackingAliases);
        var radio = Assert.IsType<RadioActionTarget>(scene.Actions[6].Target);
        Assert.Equal(Key(0x860), radio.Topic); Assert.Equal(Key(0x861), radio.Sound); Assert.Equal(7f, radio.LoopingMaxSeconds);
        Assert.Equal(Key(0x862), radio.DialogueSubtype);
        Assert.All(scene.Actions, action => Assert.False(action.Target!.Malformed));
    }

    [Fact]
    public void SceneTargetsFlagMalformedActionsLeaveUnknownTypesEmptyAndRefuseBadTailStages()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("SCEN",
            new Rec("SCEN", 0x800, Cat(ActionGroup(0, ("DATA", U32(0x810)), ("DMAX", U16(1))), ActionGroup(9, ("ZZZZ", U32(1))))),
            new Rec("SCEN", 0x801, ActionGroup(3, ("NPOT", U32(0x811)), ("NPOT", U32(0x812)))),
            new Rec("SCEN", 0x802, new[] { ("PNAM", U32(0x812)), ("SCQS", U16(1)) }),
            new Rec("SCEN", 0x803, Array.Empty<(string, byte[])>()))));
        using var env = RadicleEnvironment.Load(new[] { path });
        var scene = env.Scene(env.Winner(Key(0x800))!.Value);
        Assert.Null(scene.QuestStages);
        var dialogue = Assert.IsType<DialogueActionTarget>(scene.Actions[0].Target);
        Assert.True(dialogue.Malformed); Assert.Equal(Key(0x810), dialogue.Topic); Assert.Null(dialogue.LoopingMaxSeconds);
        Assert.Equal((ushort)9, scene.Actions[1].Type); Assert.Null(scene.Actions[1].Target);
        var repeated = Assert.IsType<PlayerDialogueActionTarget>(env.Scene(env.Winner(Key(0x801))!.Value).Actions[0].Target);
        Assert.True(repeated.Malformed); Assert.Equal(Key(0x811), repeated.NpcResponses.Positive);
        Assert.ThrowsAny<Exception>(() => env.Scene(env.Winner(Key(0x802))!.Value));
        Assert.Null(env.Scene(env.Winner(Key(0x803))!.Value).QuestStages);
    }

    [Fact]
    public void DialogueInfoResultReportsStagesPhaseAndEachFragmentState()
    {
        using var temp = new TempDirectory();
        var leading = U16(5).Concat(U16(2)).Concat(U16(0)).ToArray();
        var unsupported = U16(5).Concat(U16(2)).Concat(U16(1)).Concat(Wide("S")).Concat(new byte[] { 0 }).Concat(U16(1))
            .Concat(Wide("P")).Concat(new byte[] { 99, 0 }).ToArray();
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(), Top("INFO",
            new Rec("INFO", 0x800, new[] { ("TIQS", U16(3).Concat(U16(0xFFFF)).ToArray()), ("NAM0", Z("Phase_A")), ("VMAD", InfoVmad(2, (7, "Fragment_End"))) }),
            new Rec("INFO", 0x801, Array.Empty<(string, byte[])>()),
            new Rec("INFO", 0x802, new[] { ("VMAD", leading) }),
            new Rec("INFO", 0x803, new[] { ("VMAD", unsupported) }),
            new Rec("INFO", 0x804, new[] { ("TIQS", U16(57).Concat(U16(62)).ToArray()), ("VMAD", InfoVmad(3, (1, "Fragment_Begin"), (2, "Fragment_End"))) }),
            new Rec("INFO", 0x805, new[] { ("VMAD", InfoVmad(1)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        DialogueInfoResult Read(uint id) => env.DialogueInfoResult(env.Winner(Key(id))!.Value);
        var endOnly = Read(0x800);
        Assert.Equal(InfoFragmentState.Present, endOnly.FragmentState); Assert.Null(endOnly.FragmentFailure);
        Assert.Equal((ushort)3, endOnly.OnBeginStage); Assert.Null(endOnly.OnEndStage); Assert.Equal("Phase_A", endOnly.StartScenePhase);
        Assert.Equal(3, endOnly.FragmentVersion); Assert.Equal((byte)2, endOnly.FragmentFlags);
        Assert.Equal(new InfoFragment(InfoFragmentKind.OnEnd, 7, "PF_Info", "Fragment_End"), Assert.Single(endOnly.Fragments));
        Assert.Equal("PF_Info", endOnly.FragmentScript!.Name); Assert.Equal("Caps", Assert.Single(endOnly.FragmentScript.Properties).Name);
        var none = Read(0x801);
        Assert.Equal(InfoFragmentState.NoVmad, none.FragmentState); Assert.Null(none.OnBeginStage); Assert.Null(none.StartScenePhase);
        Assert.Empty(none.Fragments); Assert.Null(none.FragmentScript);
        var bare = Read(0x802);
        Assert.Equal(InfoFragmentState.NoSection, bare.FragmentState); Assert.Empty(bare.Fragments); Assert.Null(bare.FragmentScript);
        var early = Read(0x803);
        Assert.Equal(InfoFragmentState.Unreadable, early.FragmentState); Assert.False(string.IsNullOrEmpty(early.FragmentFailure));
        Assert.Null(early.FragmentScript);
        var both = Read(0x804);
        Assert.Equal((ushort)57, both.OnBeginStage); Assert.Equal((ushort)62, both.OnEndStage);
        Assert.Equal(new[] { InfoFragmentKind.OnBegin, InfoFragmentKind.OnEnd }, both.Fragments.Select(f => f.Kind));
        Assert.Equal(new[] { "Fragment_Begin", "Fragment_End" }, both.Fragments.Select(f => f.Function));
        Assert.Equal(InfoFragmentState.Unreadable, Read(0x805).FragmentState);
    }

    [DataFileFact("Fallout4.esm")]
    public void VanillaSceneStagesAndInfoFragmentsDecodeWhenDataIsAvailable()
    {
        var master = Path.Combine(Environment.GetEnvironmentVariable("FO4_DATA_DIR")!, "Fallout4.esm");
        using var env = RadicleEnvironment.Load(new[] { master });
        FormKey Vanilla(uint id) => new("Fallout4.esm", id);
        var staged = env.Winner(Vanilla(0x17B58));
        Assert.NotNull(staged);
        Assert.Equal(((short)102, (short)91), env.Scene(staged!.Value).QuestStages!.Value);
        Assert.Equal(((short)-1, (short)45), env.Scene(env.Winner(Vanilla(0x71407))!.Value).QuestStages!.Value);
        var begin = env.DialogueInfoResult(env.Winner(Vanilla(0x17D124))!.Value);
        Assert.Equal(InfoFragmentState.Present, begin.FragmentState);
        var row = Assert.Single(begin.Fragments);
        Assert.Equal(InfoFragmentKind.OnBegin, row.Kind); Assert.Equal("Fragment_Begin", row.Function);
        Assert.Equal("Caps001", Assert.Single(begin.FragmentScript!.Properties).Name);
        var both = env.DialogueInfoResult(env.Winner(Vanilla(0x34CF6))!.Value);
        Assert.Equal(2, both.Fragments.Count);
        Assert.Equal((ushort)57, env.DialogueInfoResult(env.Winner(Vanilla(0x3A487))!.Value).OnBeginStage);
        Assert.Equal("Barter", env.DialogueInfoResult(env.Winner(Vanilla(0x673E3))!.Value).StartScenePhase);
    }

    [Fact]
    public void LocationRefTypesShortNameAndSceneFragmentsDecodeThroughInterop()
    {
        using var temp = new TempDirectory();
        var acsr = U32(0x900, 0x910, 0x920).Concat(BitConverter.GetBytes((short)-3)).Concat(BitConverter.GetBytes((short)7)).ToArray();
        var lcsr = U32(0x901, 0x911, 0).Concat(BitConverter.GetBytes((short)0)).Concat(BitConverter.GetBytes((short)0)).ToArray();
        var vmad = new List<byte>();
        void U16(ushort v) => vmad.AddRange(BitConverter.GetBytes(v));
        void U32B(uint v) => vmad.AddRange(BitConverter.GetBytes(v));
        void WStr(string s) { var b = System.Text.Encoding.Latin1.GetBytes(s); U16((ushort)b.Length); vmad.AddRange(b); }
        U16(5); U16(2); U16(0);
        vmad.Add(3); vmad.Add(3);
        WStr("SF_InteropScene"); vmad.Add(0); U16(1);
        WStr("AliasProp"); vmad.Add(1); vmad.Add(1); U16(0); U16(2); U32B(0x800);
        vmad.Add(1); WStr("SF_InteropScene"); WStr("Fragment_Begin");
        vmad.Add(2); WStr("SF_InteropScene"); WStr("Fragment_End");
        U16(1);
        vmad.Add(2); U32B(3); vmad.Add(0); WStr("SF_InteropScene"); WStr("Fragment_Phase3_End");

        var inlinePath = temp.Write("Inline.esm", Build(1, Array.Empty<string>(),
            Top("LCTN", new Rec("LCTN", 0x800, new[] { ("ACSR", acsr), ("LCSR", lcsr), ("RCSR", U32(0x911)) })),
            Top("NPC_", new Rec("NPC_", 0x801, new[] { ("SHRT", Z("Dogmeat")) }),
                        new Rec("NPC_", 0x802, Array.Empty<(string, byte[])>())),
            Top("SCEN", new Rec("SCEN", 0x803, new[] { ("VMAD", vmad.ToArray()) }))));
        var locPath = temp.Write("Loc.esm", Build(0x81, Array.Empty<string>(),
            Top("NPC_", new Rec("NPC_", 0x804, new[] { ("SHRT", U32(42)) }))));

        using var env = RadicleEnvironment.Load(new[] { inlinePath, locPath });
        var refs = env.LocationRefTypes(env.Winner(new FormKey("Inline.esm", 0x800))!.Value);
        Assert.Equal(2, refs.SpecialRefs.Count);
        Assert.Equal(new FormKey("Inline.esm", 0x900), refs.SpecialRefs[0].RefType);
        Assert.Equal(new FormKey("Inline.esm", 0x910), refs.SpecialRefs[0].Reference);
        Assert.Equal(new FormKey("Inline.esm", 0x920), refs.SpecialRefs[0].Location);
        Assert.Equal((short)7, refs.SpecialRefs[0].GridX);
        Assert.Equal((short)-3, refs.SpecialRefs[0].GridY);
        Assert.True(refs.SpecialRefs[0].Added);
        Assert.False(refs.SpecialRefs[0].Removed);
        Assert.False(refs.SpecialRefs[1].Added);
        Assert.True(refs.SpecialRefs[1].Removed);
        Assert.Equal(new FormKey("Inline.esm", 0x911), Assert.Single(refs.RemovedRefs));

        var inlineShrt = env.ShortName(env.Winner(new FormKey("Inline.esm", 0x801))!.Value);
        Assert.Equal(NameKind.Inline, inlineShrt.Kind);
        Assert.Equal("Dogmeat", inlineShrt.Text);
        Assert.Equal(NameKind.Absent, env.ShortName(env.Winner(new FormKey("Inline.esm", 0x802))!.Value).Kind);
        var locShrt = env.ShortName(env.Winner(new FormKey("Loc.esm", 0x804))!.Value);
        Assert.Equal(NameKind.StringId, locShrt.Kind);
        Assert.Equal(42u, locShrt.StringId);

        var sceneFrags = env.SceneFragments(env.Winner(new FormKey("Inline.esm", 0x803))!.Value);
        Assert.Equal(SceneFragmentState.Present, sceneFrags.State);
        Assert.Equal("SF_InteropScene", sceneFrags.ScriptName);
        Assert.Equal("Fragment_Begin", sceneFrags.OnBegin!.Function);
        Assert.Equal("Fragment_End", sceneFrags.OnEnd!.Function);
        var phase = Assert.Single(sceneFrags.Phases);
        Assert.Equal(3u, phase.PhaseIndex);
        Assert.True(phase.OnEnd);
        Assert.Equal("Fragment_Phase3_End", phase.Function);
        var prop = Assert.Single(sceneFrags.FragmentScript!.Properties);
        Assert.Equal("AliasProp", prop.Name);
        Assert.Equal((short)2, prop.Value.Alias);
    }
}

public class DialogueAuthoringTests
{
    private const string Plugin = "Dlg.esm";

    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static readonly Radicle.Interop.FormKey Quest = K(0x800), Topic = K(0x801), Info = K(0x802), Scene = K(0x803),
        Group = K(0x804), Bare = K(0x806), Keyword = K(0x821), Sound = K(0x822), Misc = K(0x828);

    private static byte[] U16(params ushort[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();

    private static byte[] Response(uint emotion, byte number, uint sound) =>
        U32(emotion).Concat(new[] { number }).Concat(U32(sound)).Concat(new byte[] { 0 }).Concat(U16(50))
            .Concat(U32(0xFFFFFFFF, 0xFFFFFFFF)).ToArray();

    private static byte[] Source()
    {
        var empty = Array.Empty<byte>();
        var topic = new Rec("DIAL", 0x801, new[] { ("EDID", Z("Topic")), ("FULL", Z("Hello")), ("PNAM", F32(50f)),
            ("QNAM", U32(0x800)), ("DATA", U32(0x000E0201)), ("SNAM", U32(0x4E454353)), ("TIFC", U32(1)) });
        var info = new Rec("INFO", 0x802, new[] { ("ENAM", U16(1, 0)), ("TRDA", Response(0x821, 1, 0)), ("NAM1", Z("Line")),
            ("NAM2", Z("")), ("NAM3", Z("")), ("NAM4", Z("")), ("TRDA", Response(0xFFFFFFFF, 2, 0x822)), ("NAM1", Z("Two")),
            ("NAM2", Z("")), ("NAM3", Z("")), ("NAM4", Z("")), ("NAM0", Z("Start")), ("INAM", U32(1)) });
        var group = new Rec("INFO", 0x804, new[] { ("ENAM", U16(0x40, 0)), ("INAM", U32(1)) });
        var scene = new Rec("SCEN", 0x803, new[] { ("EDID", Z("Scene")), ("FNAM", U32(0x24)),
            ("HNAM", empty), ("NAM0", Z("")), ("NEXT", empty), ("NEXT", empty), ("WNAM", U32(350)), ("HNAM", empty),
            ("ALID", U32(0)), ("LNAM", U32(0)), ("DNAM", U32(26)),
            ("ANAM", U16(0)), ("NAM0", Z("")), ("ALID", U32(0)), ("INAM", U32(1)), ("SNAM", U32(0)), ("ENAM", U32(0)),
            ("DATA", U32(0x801)), ("ANAM", empty),
            ("ANAM", U16(2)), ("NAM0", Z("")), ("ALID", U32(0)), ("INAM", U32(2)), ("SNAM", U32(0)), ("SNAM", F32(5f)),
            ("ANAM", empty),
            ("PNAM", U32(0x800)), ("INAM", U32(2)), ("VNAM", U32(3, 3, 3, 3)), ("NNAM", Z("note")), ("XNAM", U32(0)) });
        var bare = new Rec("DIAL", 0x806, new[] { ("EDID", Z("Bare")), ("PNAM", F32(50f)) });
        var edid = ("EDID", Z("Other"));
        return Build(1, Array.Empty<string>(),
            Top("QUST", new Rec("QUST", 0x800, new[] { edid }),
                new Grp(0x800, 10, new Node[] { topic, new Grp(0x801, 7, new Node[] { info, group }), scene, bare })),
            Top("KYWD", new Rec("KYWD", 0x821, new[] { edid })),
            Top("SNDR", new Rec("SNDR", 0x822, new[] { edid })),
            Top("MISC", new Rec("MISC", 0x828, new[] { edid })));
    }

    private static Status Refusal(Action action) => Assert.Throws<RadicleException>(action).Status;

    [Theory]
    [InlineData("DIAL", "BNAM", "DIAL\\Branch", "DLBR")]
    [InlineData("DIAL", "QNAM", "DIAL\\Quest", "QUST")]
    [InlineData("DIAL", "KNAM", "DIAL\\Keyword", "KYWD")]
    [InlineData("INFO", "TPIC", "INFO\\PreviousTopic", "DIAL")]
    [InlineData("INFO", "PNAM", "INFO\\PreviousInfo", "INFO")]
    [InlineData("INFO", "DNAM", "INFO\\SharedInfo", "INFO")]
    [InlineData("INFO", "GNAM", "INFO\\InfoGroup", "INFO")]
    [InlineData("INFO", "ANAM", "INFO\\Speaker", "NPC_")]
    [InlineData("INFO", "TSCE", "INFO\\StartScene", "SCEN")]
    [InlineData("INFO", "ONAM", "INFO\\AudioOutputOverride", "SOPM")]
    [InlineData("INFO", "MODQ", "INFO\\ResetGlobal", "GLOB")]
    public void MalformedTopLevelLinksRefuseWithoutChangingBytes(string record, string subrecord, string field, string target)
    {
        foreach (var size in new[] { 0, 3, 5, 8 })
        {
            using var temp = new TempDirectory();
            var source = Build(1, Array.Empty<string>(),
                Top(record, new Rec(record, 0x800, new[] { (subrecord, Enumerable.Repeat((byte)0x55, size).ToArray()) })),
                Top(target, new Rec(target, 0x801, new[] { ("EDID", Z("Target")) })));
            using var plugin = PluginFile.Read(temp.Write(Plugin, source));
            var before = plugin.ToBytes();
            Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(K(0x800), field, K(0x801))));
            Assert.Equal(before, plugin.ToBytes());
        }
    }

    [Fact]
    public void TopicAndInfoFieldsAndAuthoringSurviveReload()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.SetScalar(Topic, "DIAL\\Priority", "65"));
        Assert.True(plugin.SetScalar(Topic, "DIAL\\Category", "3"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetScalar(Topic, "DIAL\\Category", "8")));
        Assert.True(plugin.SetString(Topic, "DIAL\\Name", "Greeting"));
        Assert.False(plugin.SetFormLink(Topic, "DIAL\\Keyword", Keyword));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Topic, "DIAL\\Quest", Misc)));
        Assert.Equal(2, plugin.FieldCount(Info, "INFO\\SoundFile"));
        Assert.True(plugin.SetFormLink(Info, "INFO\\SoundFile", Sound, 0));
        Assert.True(plugin.SetFormLink(Info, "INFO\\SoundFile", null, 1));
        Assert.True(plugin.SetFormLink(Info, "INFO\\Emotion", Keyword, 1));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetFormLink(Info, "INFO\\Emotion", null, 0)));
        Assert.True(plugin.SetScalar(Info, "INFO\\CameraTargetAlias", "4", 1));
        Assert.True(plugin.SetString(Info, "INFO\\ResponseText", "Changed", 1));
        Assert.True(plugin.SetString(Info, "INFO\\StartScenePhase", "Next"));
        Assert.True(plugin.AddSubrecord(Bare, "DATA"));
        Assert.True(plugin.AddSubrecord(Group, "IOVR"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Info, "IOVR")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.AddSubrecord(Bare, "QNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Bare, "PNAM")));
        Assert.True(plugin.RemoveSubrecord(Topic, "FULL"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.CreateRecord("DIAL", "NewTopic")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.CreateRecord("INFO", "NewInfo")));
        var edited = plugin.ToBytes();
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var topic = env.DialogueTopic(env.Winner(Topic)!.Value);
        Assert.Equal(65f, topic.Priority);
        Assert.Equal((byte)3, topic.Category);
        Assert.Equal((byte)0, env.DialogueTopic(env.Winner(Bare)!.Value).Category);
        var info = env.DialogueInfo(env.Winner(Info)!.Value);
        Assert.Equal(Sound, info.Responses[0].Sound);
        Assert.Null(info.Responses[1].Sound);
        Assert.Equal(Keyword, info.Responses[1].Emotion);
        Assert.Equal(4, info.Responses[1].CameraTargetAlias);
        Assert.Equal("Changed", info.Responses[1].Text.Text);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(edited, reloaded.ToBytes());
    }

    [Fact]
    public void SceneTypedWriterUsesExplicitGroupIndexes()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.Equal(1, plugin.SceneGroupCount(Scene, ScenePart.Phase));
        Assert.Equal(1, plugin.SceneGroupCount(Scene, ScenePart.Actor));
        Assert.Equal(2, plugin.SceneGroupCount(Scene, ScenePart.Action));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\Action\\EndPhase", "1", 0));
        Assert.False(plugin.SetSceneScalar(Scene, "SCEN\\Action\\EndPhase", "1", 1));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\Action\\StartPhase", "1", 1));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\Actor\\BehaviorFlags", "10"));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\Phase\\EditorWidth", "500"));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\Flags", "4"));
        Assert.True(plugin.SetSceneScalar(Scene, "SCEN\\LastActionIndex", "3"));
        Assert.False(plugin.SetSceneScalar(Scene, "SCEN\\Phase\\Flags", "1", 0));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetSceneScalar(Scene, "SCEN\\Phase\\EditorWidth", "-1", 0)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetSceneScalar(Topic, "SCEN\\Flags", "1")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SetSceneFormLink(Scene, "SCEN\\ParentQuest", Keyword)));
        Assert.True(plugin.SetSceneFormLink(Scene, "SCEN\\ParentQuest", Quest));
        Assert.False(plugin.SetSceneFormLink(Scene, "SCEN\\TemplateScene", Scene));
        Assert.True(plugin.SetScalar(Scene, "SCEN\\CombatBehavior", "1"));
        Assert.True(plugin.RemoveSubrecord(Scene, "XNAM"));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.RemoveSubrecord(Scene, "FNAM")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.CreateRecord("SCEN", "NewScene")));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var scene = env.Scene(env.Winner(Scene)!.Value);
        Assert.Equal(4u, scene.Flags);
        Assert.Equal(500u, scene.Phases[0].EditorWidth);
        Assert.Equal(10u, scene.Actors[0].BehaviorFlags);
        Assert.Equal(1u, scene.Actions[0].EndPhase);
        Assert.Equal(1u, scene.Actions[1].StartPhase);
        Assert.Null(scene.Actions[1].EndPhase);
        Assert.Equal("SNAM", Assert.Single(scene.Actions[1].Payload).Signature);
        Assert.Equal(Quest, scene.ParentQuest);
    }

    [Fact]
    public void SceneHeadtrackingAliasesSurviveReload()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);
        Assert.True(plugin.SetSceneActionHeadtracking(Scene, 0, new[] { -1, 3 }));
        Assert.False(plugin.SetSceneActionHeadtracking(Scene, 1, new[] { 5 }));
        plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        var action = env.Scene(env.Winner(Scene)!.Value).Actions[0];
        var headtracking = Assert.Single(action.Payload, p => p.Signature == "HTID");
        Assert.Equal(U32(0xFFFFFFFF, 3), headtracking.Bytes);
    }

    [Fact]
    public void StartSceneTargetsSurviveReload()
    {
        using var temp = new TempDirectory();
        var empty = Array.Empty<byte>();
        var source = Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x803, new[] {
            ("EDID", Z("Scene")), ("ANAM", U16(4)), ("ALID", U32(0xFFFFFFFF)),
            ("LCEP", U32(0x803)), ("HTID", empty), ("ANAM", empty) })));
        var path = temp.Write(Plugin, source);
        using var plugin = PluginFile.Read(path);
        Assert.True(plugin.InsertSceneActionStartScene(Scene, 0, 1, Scene));
        Assert.True(plugin.SetSceneActionStartScene(Scene, 0, 0, Scene));
        Assert.True(plugin.RemoveSceneActionStartScene(Scene, 0, 0));
        plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        var payload = env.Scene(env.Winner(Scene)!.Value).Actions[0].Payload;
        Assert.Equal(U32(0x803), Assert.Single(payload, p => p.Signature == "LCEP").Bytes);
        Assert.Empty(Assert.Single(payload, p => p.Signature == "HTID").Bytes);
    }

    [Fact]
    public void StartScenePhaseFieldsRoundTrip()
    {
        using var temp = new TempDirectory();
        var empty = Array.Empty<byte>();
        var source = Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x803, new[] {
            ("ANAM", U16(4)), ("ALID", U32(0xFFFFFFFF)), ("LCEP", U32(0x803)), ("ANAM", empty) })));
        var path = temp.Write(Plugin, source);
        using var plugin = PluginFile.Read(path);
        Assert.True(plugin.SetSceneActionStartPhaseIndex(Scene, 0, 0, 65535));
        Assert.True(plugin.SetSceneActionStartPhaseName(Scene, 0, 0, "Café"));
        var phase = plugin.ReadSceneActionStartPhase(Scene, 0, 0);
        Assert.Equal((ushort)65535, phase.Index);
        Assert.Equal("Café", phase.Name);
        Assert.True(plugin.SetSceneActionStartPhaseIndex(Scene, 0, 0, null));
        Assert.True(plugin.SetSceneActionStartPhaseName(Scene, 0, 0, null));
        phase = plugin.ReadSceneActionStartPhase(Scene, 0, 0);
        Assert.Null(phase.Index);
        Assert.Null(phase.Name);
    }

    [Fact]
    public void ScenePackageActionListRoundTrips()
    {
        using var temp = new TempDirectory();
        var empty = Array.Empty<byte>();
        var source = Build(1, Array.Empty<string>(), Top("SCEN", new Rec("SCEN", 0x803, new[] {
            ("ANAM", U16(1)), ("ALID", U32(0xFFFFFFFF)), ("ANAM", empty) })),
            Top("PACK", new Rec("PACK", 0x826, new[] { ("EDID", Z("Package")) })));
        var path = temp.Write(Plugin, source);
        using var plugin = PluginFile.Read(path);
        var pack = K(0x826);
        Assert.True(plugin.SetSceneActionPackages(Scene, 0, new[] { pack, pack }));
        plugin.Write(path);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal(new[] { pack, pack }, reloaded.ReadSceneActionPackages(Scene, 0));
        Assert.True(reloaded.SetSceneActionPackages(Scene, 0, Array.Empty<Radicle.Interop.FormKey>()));
        Assert.Empty(reloaded.ReadSceneActionPackages(Scene, 0));
    }

    [Fact]
    public void DialogueCameraPairRoundTrips()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);
        Assert.True(plugin.SetSceneActionCamera(Scene, 0, (65.0f, 0.5f)));
        plugin.Write(path);
        using var reloaded = PluginFile.Read(path);
        Assert.Equal((65.0f, 0.5f), reloaded.ReadSceneActionCamera(Scene, 0));
        Assert.True(reloaded.SetSceneActionCamera(Scene, 0, null));
        Assert.Null(reloaded.ReadSceneActionCamera(Scene, 0));
    }

    [Fact]
    public void SceneGroupCountOfAMissingRecordThrowsKeyNotFoundAndWrongTypeIsRefused()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.Throws<KeyNotFoundException>(() => plugin.SceneGroupCount(K(0x8FF), ScenePart.Actor));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.SceneGroupCount(Topic, ScenePart.Actor)));
    }

    [Fact]
    public void SceneStructureEditsInsertRenameAndRemovePhasesActorsAndActions()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Source());
        using var plugin = PluginFile.Read(path);

        Assert.True(plugin.InsertScenePhase(Scene, 1, "Middle"));
        Assert.True(plugin.SetScenePhaseName(Scene, 1, "Renamed"));
        Assert.True(plugin.InsertSceneActor(Scene, 1));
        Assert.True(plugin.InsertSceneAction(Scene, 1, 2));
        Assert.True(plugin.SetSceneActionName(Scene, 1, "Timer"));
        Assert.Equal(2, plugin.SceneGroupCount(Scene, ScenePart.Phase));
        Assert.Equal(2, plugin.SceneGroupCount(Scene, ScenePart.Actor));
        Assert.Equal(3, plugin.SceneGroupCount(Scene, ScenePart.Action));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.InsertScenePhase(Scene, 9, "TooFar")));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.InsertSceneAction(Scene, 1, 7)));
        Assert.Equal(Status.InvalidArgument, Refusal(() => plugin.InsertSceneActor(Quest, 0)));
        Assert.False(plugin.InsertScenePhase(K(0x8FF), 0, "Ghost"));
        Assert.False(plugin.SetSceneActionName(Scene, 9, "Ghost"));
        plugin.Write(path);

        using (var env = RadicleEnvironment.Load(new[] { path }))
        {
            var scene = env.Scene(env.Winner(Scene)!.Value);
            Assert.Equal("Renamed", scene.Phases[1].Name);
            Assert.Equal((ushort)2, scene.Actions[1].Type);
            Assert.Equal("Timer", scene.Actions[1].Name);
        }

        Assert.True(plugin.RemoveScenePhase(Scene, 1));
        Assert.True(plugin.RemoveSceneActor(Scene, 1));
        Assert.True(plugin.RemoveSceneAction(Scene, 1));
        Assert.Equal(1, plugin.SceneGroupCount(Scene, ScenePart.Phase));
        Assert.Equal(1, plugin.SceneGroupCount(Scene, ScenePart.Actor));
        Assert.Equal(2, plugin.SceneGroupCount(Scene, ScenePart.Action));
        Assert.False(plugin.RemoveScenePhase(K(0x8FF), 0));
    }

    [Fact]
    public void DialogueAuthoringCreatesUpdatesAndRemovesBranchTopicAndInfoAndCreatesAScene()
    {
        using var temp = new TempDirectory();
        var path = temp.Write(Plugin, Build(1, Array.Empty<string>(),
            Top("QUST", new Rec("QUST", 0x800, new[] { ("EDID", Z("Quest")) }))));
        using var plugin = PluginFile.Read(path);

        var branch = plugin.CreateDialogueBranch(Quest, new DialogueBranchDraft("GreetBranch"));
        var topic = plugin.CreateDialogueTopic(Quest, new DialogueTopicDraft("Greeting", "Hello there", 50f, Branch: branch));
        Assert.True(plugin.SetDialogueBranchStart(branch, topic));
        var condition = new DialogueCondition(0x20, 0, 14, 0, 7, 0, 0, 0, -1, null, null);
        var info = plugin.CreateDialogueInfo(topic, new DialogueInfoDraft(0x0200, 24,
            new[] { new DialogueResponseDraft("Hello, friend") }, new[] { condition }));
        var removed = plugin.CreateDialogueInfo(topic, new DialogueInfoDraft(0, 0, new[] { new DialogueResponseDraft("Gone") }));
        var scene = plugin.CreateScene(Quest, new SceneDraft("NewScene"));
        Assert.True(plugin.UpdateDialogueInfo(info, new DialogueInfoDraft(0x0200, 24,
            new[] { new DialogueResponseDraft("Updated", Number: 1), new DialogueResponseDraft("Second", Number: 2) }, new[] { condition })));
        Assert.True(plugin.RemoveDialogueInfo(removed));
        Assert.False(plugin.RemoveDialogueInfo(K(0x8FF)));
        Assert.False(plugin.UpdateDialogueInfo(K(0x8FF), new DialogueInfoDraft(0, 0, new[] { new DialogueResponseDraft("x") })));
        Assert.False(plugin.SetDialogueBranchStart(Topic, Topic));
        Assert.Equal(Status.NotFound, Refusal(() => plugin.CreateDialogueBranch(K(0x8FF), new DialogueBranchDraft("Orphan"))));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        var read = env.DialogueTopic(env.Winner(topic)!.Value);
        Assert.Equal(branch, read.Branch);
        Assert.Equal(Quest, read.Quest);
        Assert.Equal(50f, read.Priority);
        var authored = env.DialogueInfo(env.Winner(info)!.Value);
        Assert.Equal(new[] { "Updated", "Second" }, authored.Responses.Select(r => r.Text.Text));
        Assert.Equal((ushort)14, Assert.Single(authored.Conditions).Function);
        Assert.Null(env.Winner(removed));
        Assert.NotNull(env.Winner(scene));
    }
}

public class TopicReadTests
{
    private static Rec Record(string signature, uint id, string name) => new(signature, id, new[] { ("EDID", Z(name)) });

    [Fact]
    public void SelectedTopicKeepsPhysicalChildVersionsAndOrder()
    {
        using var temp = new TempDirectory();
        var master = temp.Write("Master.esm", Build(1, Array.Empty<string>(), Top("DIAL",
            Record("DIAL", 0x800, "Topic"), new Grp(0x800, 7, new Node[]
            {
                Record("INFO", 0x802, "SecondIdFirst"), Record("INFO", 0x801, "FirstIdSecond"),
            }), Record("DIAL", 0x803, "Sibling"), new Grp(0x803, 7, new Node[] { Record("INFO", 0x804, "SiblingLine") }))));
        var patch = temp.Write("Patch.esp", Build(0, new[] { "Master.esm" }, Top("DIAL",
            new Grp(0x800, 7, new Node[] { Record("INFO", 0x802, "WinningOverride") }))));
        var selected = temp.Write("Selected.esp", Build(0, new[] { "Master.esm", "Patch.esp" },
            Top("QUST", Record("QUST", 0x02000810, "Quest"), new Grp(0x02000810, 10, new Node[]
            {
                Top("DIAL", Record("DIAL", 0x800, "SelectedTopic"), new Grp(0x800, 7, new Node[]
                {
                    Record("INFO", 0x02000805, "OwnLine"), Record("INFO", 0x801, "SelectedLine"),
                })),
            }))));
        using var env = RadicleEnvironment.Load(new[] { master, patch, selected });
        var versions = env.Versions(new FormKey("Master.esm", 0x800));
        var original = env.TopicChildren(versions[0]);
        Assert.Equal(new[] { "SecondIdFirst", "FirstIdSecond" }, original.Select(r => env.Info(r).EditorId));
        Assert.All(original, r => Assert.Equal(0, env.Info(r).PluginIndex));
        Assert.Equal("WinningOverride", env.Info(env.Winner(new FormKey("Master.esm", 0x802))!.Value).EditorId);
        var children = env.TopicChildren(versions[1]);
        Assert.Equal(new[] { "OwnLine", "SelectedLine" }, children.Select(r => env.Info(r).EditorId));
        Assert.All(children, r => Assert.Equal(2, env.Info(r).PluginIndex));
        Assert.Equal(new FormKey("Selected.esp", 0x805), env.Info(children[0]).FormKey);
        Assert.Equal("SiblingLine", env.Info(Assert.Single(env.TopicChildren(env.Winner(new FormKey("Master.esm", 0x803))!.Value))).EditorId);
        Assert.Throws<ArgumentException>(() => env.TopicChildren(default));
        Assert.Throws<RadicleException>(() => env.TopicChildren(children[0]));
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => env.TopicChildren(versions[0]));
    }

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    [InlineData(2)]
    public void MissingEmptyOrDifferentFollowingGroupIsEmpty(int kind)
    {
        using var temp = new TempDirectory();
        Node[] nodes = kind == 0 ? new Node[] { Record("DIAL", 0x800, "Topic") }
            : new Node[] { Record("DIAL", 0x800, "Topic"), new Grp(0x800, kind == 1 ? 7 : 0, Array.Empty<Node>()) };
        var path = temp.Write("Empty.esp", Build(0, Array.Empty<string>(), Top("DIAL", nodes)));
        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Empty(env.TopicChildren(env.Winner(new FormKey("Empty.esp", 0x800))!.Value));
    }

    [Theory]
    [InlineData(0x801u)]
    [InlineData(0u)]
    [InlineData(0xffffffffu)]
    [InlineData(0x01000800u)]
    [InlineData(0xff000800u)]
    public void InvalidOrMismatchedGroupOwnerIsRejected(uint label)
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Bad.esp", Build(0, Array.Empty<string>(), Top("DIAL",
            Record("DIAL", 0x800, "Topic"), new Grp(label, 7, Array.Empty<Node>()))));
        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Throws<RadicleException>(() => env.TopicChildren(env.Winner(new FormKey("Bad.esp", 0x800))!.Value));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void NonInfoOrNestedChildIsRejected(bool nested)
    {
        using var temp = new TempDirectory();
        Node child = nested ? Top("INFO", Record("INFO", 0x801, "Nested")) : Record("BOOK", 0x801, "WrongType");
        var path = temp.Write("Bad.esp", Build(0, Array.Empty<string>(), Top("DIAL",
            Record("DIAL", 0x800, "Topic"), new Grp(0x800, 7, new[] { child }))));
        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Throws<RadicleException>(() => env.TopicChildren(env.Winner(new FormKey("Bad.esp", 0x800))!.Value));
    }
}

// source:Radicle/schema/fallout4/fields.json MESG\Flags, MESG\DisplayTime, MESG\SWF, MESG\OwnerQuest; DNAM bit 0 Message Box, bit 1 Delay Initial Display, TNAM u32.
