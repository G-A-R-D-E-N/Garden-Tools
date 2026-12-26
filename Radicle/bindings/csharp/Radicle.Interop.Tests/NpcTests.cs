using System.Collections.Generic;
using System.Linq;
using System;
using Radicle.Interop.Native;
using Radicle.Interop;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.GameplayFixture;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class NpcVisualTests
{
    private const uint Human = 0x800;
    private const uint Bot = 0x801;

    private static Rec Race()
    {
        var data = new byte[200];
        BitConverter.GetBytes(0x2u).CopyTo(data, 32);
        return new Rec("RACE", Human, new (string, byte[])[]
        {
            ("EDID", Z("HumanRaceT")), ("DATA", data), ("WNAM", U32(0x810)),
            ("MNAM", Array.Empty<byte>()), ("ANAM", Z(@"Actors\Character\CharacterAssets\skeleton.nif")),
            ("FNAM", Array.Empty<byte>()), ("ANAM", Z(@"Actors\Character\CharacterAssets\skeleton.nif")),
        });
    }

    private static Rec BotRace()
    {
        var data = new byte[200];
        return new Rec("RACE", Bot, new (string, byte[])[]
        {
            ("EDID", Z("BotRace")), ("DATA", data),
            ("MNAM", Array.Empty<byte>()), ("ANAM", Z(@"Actors\Robot\CharacterAssets\skeleton.nif")),
            ("FNAM", Array.Empty<byte>()), ("ANAM", Z(@"Actors\CreateABot\CharacterAssets\Skeleton.NIF")),
        });
    }

    private static byte[] OmodData(params uint[] includes)
    {
        var bytes = new byte[28 + includes.Length * 7];
        BitConverter.GetBytes((uint)includes.Length).CopyTo(bytes, 0);
        for (var i = 0; i < includes.Length; i++)
            BitConverter.GetBytes(includes[i]).CopyTo(bytes, 28 + i * 7);
        return bytes;
    }

    private static byte[] ObtsData(params uint[] includes)
    {
        var bytes = new byte[18 + includes.Length * 7];
        BitConverter.GetBytes((uint)includes.Length).CopyTo(bytes, 0);
        for (var i = 0; i < includes.Length; i++)
            BitConverter.GetBytes(includes[i]).CopyTo(bytes, 18 + i * 7);
        return bytes;
    }

    private static Rec Armo(uint id, uint slots, params uint[] addons)
    {
        var subs = new List<(string, byte[])> { ("EDID", Z("Armor")), ("BOD2", U32(slots)) };
        foreach (var addon in addons)
        {
            subs.Add(("INDX", new byte[] { 0, 0 }));
            subs.Add(("MODL", U32(addon)));
        }
        return new Rec("ARMO", id, subs.ToArray());
    }

    private static byte[] Lvlo(ushort level, uint item)
    {
        var bytes = new byte[12];
        BitConverter.GetBytes(level).CopyTo(bytes, 0);
        BitConverter.GetBytes(item).CopyTo(bytes, 4);
        BitConverter.GetBytes((ushort)1).CopyTo(bytes, 8);
        return bytes;
    }

    private static Rec Arma(uint id, uint slots, string male, string female) =>
        new("ARMA", id, new (string, byte[])[]
        {
            ("EDID", Z("Addon")), ("BOD2", U32(slots)), ("RNAM", U32(Human)), ("MOD2", Z(male)), ("MOD3", Z(female)),
        });

    private static Rec Npc(uint id, uint flags, ushort templateFlags, uint template, params (string, byte[])[] extra)
    {
        var acbs = new byte[20];
        BitConverter.GetBytes(flags).CopyTo(acbs, 0);
        BitConverter.GetBytes(templateFlags).CopyTo(acbs, 14);
        var subs = new List<(string, byte[])> { ("EDID", Z("Npc")), ("ACBS", acbs), ("RNAM", U32(Human)) };
        if (template != 0) subs.Add(("TPLT", U32(template)));
        subs.AddRange(extra);
        return new Rec("NPC_", id, subs.ToArray());
    }

    private static byte[] Plugin() => Build(1, Array.Empty<string>(),
        Top("RACE", Race(), BotRace()),
        Top("ARMO", Armo(0x810, 0x8, 0x820, 0x821, 0x822), Armo(0x830, 0x8, 0x831)),
        Top("ARMA",
            Arma(0x820, 0x8, @"Actors\Character\CharacterAssets\MaleBody.nif", @"Actors\Character\CharacterAssets\FemaleBody.nif"),
            Arma(0x821, 0x30, @"Actors\Character\CharacterAssets\MaleHands.nif", @"Actors\Character\CharacterAssets\FemaleHands.nif"),
            Arma(0x822, 0x4, @"Actors\Character\CharacterAssets\MaleHead.nif", @"Actors\Character\CharacterAssets\FemaleHead.nif"),
            Arma(0x831, 0x8, @"Armor\Raider\RaiderMale.nif", @"Armor\Raider\RaiderFemale.nif")),
        Top("OTFT", new Rec("OTFT", 0x840, new (string, byte[])[] { ("EDID", Z("Outfit")), ("INAM", U32(0x830)) })),
        Top("LVLN", new Rec("LVLN", 0x860, new (string, byte[])[] { ("EDID", Z("Leveled")) })),
        Top("LVLN", new Rec("LVLN", 0x861, new (string, byte[])[]
        {
            ("EDID", Z("LeveledTier")), ("LVLD", new byte[] { 0 }), ("LVLM", new byte[] { 0 }),
            ("LVLF", new byte[] { 0 }), ("LLCT", new byte[] { 2 }),
            ("LVLO", Lvlo(1, 0x854)), ("LVLO", Lvlo(20, 0x855)),
        })),
        Top("LVLN", new Rec("LVLN", 0x862, new (string, byte[])[]
        {
            ("EDID", Z("LeveledAllTiers")), ("LVLD", new byte[] { 0 }), ("LVLM", new byte[] { 0 }),
            ("LVLF", new byte[] { 1 }), ("LLCT", new byte[] { 2 }),
            ("LVLO", Lvlo(1, 0x854)), ("LVLO", Lvlo(20, 0x855)),
        })),
        Top("NPC_",
            Npc(0x850, 1, 0, 0, ("DOFT", U32(0x840)), ("QNAM", F32(0.1f, 0.2f, 0.3f, 1f))),
            Npc(0x851, 0, 0x1, 0x860),
            Npc(0x852, 0, 0x1, 0x861),
            Npc(0x854, 0, 0, 0, ("QNAM", F32(0.1f, 0f, 0f, 1f))),
            Npc(0x855, 0, 0, 0, ("QNAM", F32(0.9f, 0f, 0f, 1f))),
            Npc(0x856, 0, 0x1, 0x862),
            new Rec("NPC_", 0x8A1, new (string, byte[])[]
            {
                ("EDID", Z("Robot")), ("ACBS", new byte[20]), ("RNAM", U32(Bot)), ("OBTS", ObtsData(0x8A0)),
            })),
        Top("OMOD", new Rec("OMOD", 0x8A0, new (string, byte[])[]
        {
            ("EDID", Z("Omod")), ("DATA", OmodData()), ("MODL", Z(@"Actors\Robot\Parts\TorsoHandy.nif")),
        })));

    [Fact]
    public void HumanFemaleHasFaceGenUncoveredSkinAndOutfitParts()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var visual = env.NpcVisual(env.Winner(new FormKey("Base.esm", 0x850))!.Value, null, 0);
        Assert.Equal(new FormKey("Base.esm", 0x850), visual.Npc);
        Assert.Equal(new FormKey("Base.esm", Human), visual.Race);
        Assert.Equal("HumanRaceT", visual.RaceEditorId);
        Assert.True(visual.Female);
        Assert.Equal(new[] { 0.1f, 0.2f, 0.3f, 1f }, visual.SkinTint!);
        Assert.Equal("meshes/actors/character/characterassets/skeleton.hkx", visual.SkeletonHkxEntry);
        Assert.Equal("meshes/actors/character/animations/h2h/idle.hkx", visual.IdleClipEntry);
        Assert.Equal(new[]
        {
            new NpcVisualPart("meshes/actors/character/facegendata/facegeom/base.esm/00000850.nif", 0, NpcVisualSource.FaceGen),
            new NpcVisualPart("meshes/actors/character/characterassets/femalehands.nif", 0x30, NpcVisualSource.Skin),
            new NpcVisualPart("meshes/armor/raider/raiderfemale.nif", 0x8, NpcVisualSource.Outfit),
        }, visual.Parts);
        Assert.Empty(visual.Stubs);
    }

    [Fact]
    public void ArmorAddonsPickTheSexMeshAndRefuseNonArmorRecords()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var armor = env.Winner(new FormKey("Base.esm", 0x830))!.Value;
        var female = env.ArmorAddons(armor, new FormKey("Base.esm", Human), true, false);
        Assert.Equal(new[] { new NpcVisualPart("meshes/armor/raider/raiderfemale.nif", 0x8, NpcVisualSource.Outfit) }, female.Parts);
        Assert.Equal(0x8u, female.MatchedSlots);
        Assert.Empty(female.Stubs);
        var bot = env.ArmorAddons(armor, new FormKey("Base.esm", Bot), false, false);
        Assert.Empty(bot.Parts);
        Assert.Equal(0u, bot.MatchedSlots);
        var npc = env.Winner(new FormKey("Base.esm", 0x850))!.Value;
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => env.ArmorAddons(npc, new FormKey("Base.esm", Human), false, false)).Status);
    }

    [Fact]
    public void ArmorBipedSlotsReadFourByteEightByteAbsentAndRejectMalformedOrNonArmor()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Bod2.esm", Build(1, Array.Empty<string>(),
            Top("ARMO",
                new Rec("ARMO", 0x800, new[] { ("EDID", Z("Four")), ("BOD2", U32(0x00000028u)) }),
                new Rec("ARMO", 0x801, new[] { ("EDID", Z("Eight")), ("BOD2", U32(0x00000800u, 1u)) }),
                new Rec("ARMO", 0x802, new[] { ("EDID", Z("Absent")) }),
                new Rec("ARMO", 0x803, new[] { ("EDID", Z("Bad")), ("BOD2", new byte[] { 1, 2 }) })),
            Top("MISC",
                new Rec("MISC", 0x804, new[] { ("EDID", Z("NotArmor")), ("BOD2", U32(0x8u)) }))));
        using var env = RadicleEnvironment.Load(new[] { path });

        var four = env.ArmorBipedSlots(env.Winner(new FormKey("Bod2.esm", 0x800))!.Value);
        Assert.True(four.HasBod2);
        Assert.Equal(0x00000028u, four.FirstPersonFlags);
        Assert.Null(four.ArmorType);

        var eight = env.ArmorBipedSlots(env.Winner(new FormKey("Bod2.esm", 0x801))!.Value);
        Assert.True(eight.HasBod2);
        Assert.Equal(0x00000800u, eight.FirstPersonFlags);
        Assert.Equal(1u, eight.ArmorType);

        var absent = env.ArmorBipedSlots(env.Winner(new FormKey("Bod2.esm", 0x802))!.Value);
        Assert.False(absent.HasBod2);
        Assert.Equal(0u, absent.FirstPersonFlags);
        Assert.Null(absent.ArmorType);

        Assert.Equal(Status.ParseError,
            Assert.Throws<RadicleException>(() => env.ArmorBipedSlots(env.Winner(new FormKey("Bod2.esm", 0x803))!.Value)).Status);
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => env.ArmorBipedSlots(env.Winner(new FormKey("Bod2.esm", 0x804))!.Value)).Status);
    }

    [Fact]
    public void LeveledTemplateIsReportedAsAStubAndNonNpcRecordsAreRefused()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var visual = env.NpcVisual(env.Winner(new FormKey("Base.esm", 0x851))!.Value, null, 0);
        Assert.False(visual.Female);
        Assert.Null(visual.SkinTint);
        Assert.Equal(new[] { "leveled list 000860:Base.esm has no entry at level 1" }, visual.Stubs);
        var race = env.Winner(new FormKey("Base.esm", Human))!.Value;
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => env.NpcVisual(race, null, 0)).Status);
    }

    [Fact]
    public void OptionsCarryTheSpawnLevelIntoALevelledTemplate()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var npc = env.Winner(new FormKey("Base.esm", 0x852))!.Value;
        var low = env.NpcVisual(npc, (ushort)3, 0x5EEDUL);
        Assert.Equal(new[] { 0.1f, 0f, 0f, 1f }, low.SkinTint!);
        Assert.Empty(low.Stubs);
        var high = env.NpcVisual(npc, (ushort)25, 0x5EEDUL);
        Assert.Equal(new[] { 0.9f, 0f, 0f, 1f }, high.SkinTint!);
        Assert.Empty(high.Stubs);
    }

    [Fact]
    public void SeedSelectsAmongTheTiersOfALeveledTemplate()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var npc = env.Winner(new FormKey("Base.esm", 0x856))!.Value;
        var tints = new HashSet<float>();
        for (ulong seed = 0; seed < 64; seed++)
            tints.Add(env.NpcVisual(npc, (ushort)25, seed).SkinTint![0]);
        Assert.Equal(2, tints.Count);
    }

    [Fact]
    public void ObjectTemplatePartsArriveAsSourceThree()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base.esm", Plugin());
        using var env = RadicleEnvironment.Load(new[] { path });
        var npc = env.Winner(new FormKey("Base.esm", 0x8A1))!.Value;
        var visual = env.NpcVisual(npc, null, 0);
        var part = Assert.Single(visual.Parts);
        Assert.Equal("meshes/actors/robot/parts/torsohandy.nif", part.MeshEntry);
        Assert.Equal(NpcVisualSource.ObjectTemplate, part.Source);
        Assert.DoesNotContain(visual.Stubs, stub => stub.Contains("did not decode"));
    }
}

public class NpcTemplateSourceTests
{
    private const ushort KeywordsBit = 0x1000;
    private const uint Compressed = 0x00040000;
    private const uint Child = 0xA00, Parent = 0xA01, Grandparent = 0xA02, Plain = 0xA04, Dangling = 0xA05, ToRace = 0xA06,
        ToLeveled = 0xA07, Loop = 0xA08, ToCorrupt = 0xA09, NoLink = 0xA0A, Race = 0xA10, Leveled = 0xA11, Corrupt = 0xA12,
        Missing = 0xAFF, TargetBase = 0xB00, HostBase = 0xB20, PkA = 0xC10, PkB = 0xC11, PkC = 0xC12, Flst = 0xC20,
        PkOwn = 0xC30, PkChild = 0xC31, PkAiStuck = 0xC33, VA = 0xC50, VB = 0xC51, VParent = 0xC60, VChild = 0xC62,
        VFlaggedOwn = 0xC63, VToLeveled = 0xC66, GlobConst = 0xC70, GlobPlain = 0xC71, GlobNoValue = 0xC72;
    private const ushort AiPackagesBit = 0x20, DefPackListBit = 0x400, TraitsBit = 0x1;
    private const uint ConstantFlag = 0x40;

    private static FormKey Key(uint local) => new("Base.esm", local);

    private static byte[] Acbs(ushort templateFlags) =>
        new byte[14].Concat(BitConverter.GetBytes(templateFlags)).Concat(new byte[4]).ToArray();

    private static Rec Npc(uint id, ushort templateFlags, params (string, byte[])[] extra) =>
        new("NPC_", id, new[] { ("EDID", Z("Npc")), ("ACBS", Acbs(templateFlags)) }.Concat(extra).ToArray());

    private static (string, byte[]) Tplt(uint target) => ("TPLT", U32(target));

    private static (string, byte[]) TptaAt(int slot, uint target)
    {
        var links = new uint[13];
        links[slot] = target;
        return ("TPTA", U32(links));
    }

    private static RadicleEnvironment Load(TempDirectory temp)
    {
        var npcs = new List<Rec>
        {
            Npc(Grandparent, 0),
            Npc(Parent, KeywordsBit, Tplt(Grandparent)),
            Npc(Plain, 0, Tplt(Parent)),
            Npc(Child, KeywordsBit, Tplt(Parent)),
            Npc(Dangling, KeywordsBit, Tplt(Missing)),
            Npc(ToRace, KeywordsBit, Tplt(Race)),
            Npc(ToLeveled, KeywordsBit, Tplt(Leveled)),
            Npc(Loop, KeywordsBit, Tplt(Loop)),
            Npc(ToCorrupt, KeywordsBit, Tplt(Corrupt)),
            Npc(NoLink, KeywordsBit),
            new("NPC_", Corrupt, new[] { ("EDID", Z("Corrupt")) }, Compressed),
            Npc(PkOwn, 0, ("PKID", U32(PkA)), ("PKID", U32(PkA)), ("DPLT", U32(Flst))),
            Npc(PkChild, (ushort)(AiPackagesBit | DefPackListBit), Tplt(PkOwn)),
            Npc(PkAiStuck, AiPackagesBit, Tplt(Leveled)),
            Npc(VParent, 0, ("VTCK", U32(VB))),
            Npc(VChild, 0, Tplt(VParent)),
            Npc(VFlaggedOwn, TraitsBit, ("VTCK", U32(VA)), Tplt(VParent)),
            Npc(VToLeveled, 0, Tplt(Leveled)),
        };
        for (uint slot = 0; slot < 13; ++slot)
        {
            npcs.Add(Npc(TargetBase + slot, 0));
            npcs.Add(Npc(HostBase + slot, (ushort)(1u << (int)slot), TptaAt((int)slot, TargetBase + slot)));
        }
        return RadicleEnvironment.Load(new[] { temp.Write("Base.esm", Build(0x1, Array.Empty<string>(),
            Top("RACE", new Rec("RACE", Race, new[] { ("EDID", Z("Race")) })),
            Top("LVLN", new Rec("LVLN", Leveled, new[] { ("EDID", Z("Leveled")) })),
            Top("FLST", new Rec("FLST", Flst, new[] { ("EDID", Z("Defaults")), ("LNAM", U32(PkB)), ("LNAM", U32(0)), ("LNAM", U32(PkC)) })),
            Top("GLOB",
                new Rec("GLOB", GlobConst, new[] { ("EDID", Z("Const")), ("FNAM", new byte[] { (byte)'f' }), ("FLTV", BitConverter.GetBytes(0.1f)) }, ConstantFlag),
                new Rec("GLOB", GlobPlain, new[] { ("EDID", Z("Plain")), ("FNAM", new byte[] { (byte)'f' }), ("FLTV", BitConverter.GetBytes(-2.25f)) }),
                new Rec("GLOB", GlobNoValue, new[] { ("EDID", Z("NoValue")), ("FNAM", new byte[] { (byte)'f' }) }, ConstantFlag)),
            Top("NPC_", npcs.ToArray()))) });
    }

    private static NpcTemplateSourceResult Resolve(RadicleEnvironment env, uint local, NpcTemplateSlot slot) =>
        env.NpcTemplateSource(env.Winner(Key(local))!.Value, slot);

    [Fact]
    public void ClearFlagMeansTheNpcOwnsTheSlotEvenWithATemplateLink()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new NpcTemplateSourceResult(Key(Plain), NpcTemplateReason.Own, 0, null),
            Resolve(env, Plain, NpcTemplateSlot.Keywords));
    }

    [Fact]
    public void SetFlagFollowsTpltToTheFirstTemplateThatOwnsTheSlot()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new NpcTemplateSourceResult(Key(Grandparent), NpcTemplateReason.TemplateNpc, 2, null),
            Resolve(env, Child, NpcTemplateSlot.Keywords));
        Assert.Equal(new NpcTemplateSourceResult(Key(Child), NpcTemplateReason.Own, 0, null),
            Resolve(env, Child, NpcTemplateSlot.Traits));
    }

    [Fact]
    public void BrokenChainsKeepTheLastNpcAndNameTheBlocker()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new NpcTemplateSourceResult(Key(NoLink), NpcTemplateReason.NoLink, 0, null),
            Resolve(env, NoLink, NpcTemplateSlot.Keywords));
        Assert.Equal(new NpcTemplateSourceResult(Key(Dangling), NpcTemplateReason.NotFound, 0, Key(Missing)),
            Resolve(env, Dangling, NpcTemplateSlot.Keywords));
        var race = Resolve(env, ToRace, NpcTemplateSlot.Keywords);
        Assert.Equal((NpcTemplateReason.NotNpc, (FormKey?)Key(Race)), (race.Reason, race.Blocker));
        var leveled = Resolve(env, ToLeveled, NpcTemplateSlot.Keywords);
        Assert.Equal((NpcTemplateReason.LeveledList, Key(ToLeveled), (FormKey?)Key(Leveled)),
            (leveled.Reason, leveled.Source, leveled.Blocker));
        var corrupt = Resolve(env, ToCorrupt, NpcTemplateSlot.Keywords);
        Assert.Equal((NpcTemplateReason.Undecodable, (FormKey?)Key(Corrupt)), (corrupt.Reason, corrupt.Blocker));
    }

    [Fact]
    public void ACycleStopsAfterEightHops()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(new NpcTemplateSourceResult(Key(Loop), NpcTemplateReason.TooDeep, 8, Key(Loop)),
            Resolve(env, Loop, NpcTemplateSlot.Keywords));
    }

    [Fact]
    public void EveryOfTheThirteenSlotsPairsItsFlagBitWithItsTptaLink()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        for (uint host = 0; host < 13; ++host)
            for (uint slot = 0; slot < 13; ++slot)
            {
                var result = Resolve(env, HostBase + host, (NpcTemplateSlot)slot);
                Assert.Equal(slot == host
                    ? new NpcTemplateSourceResult(Key(TargetBase + slot), NpcTemplateReason.TemplateNpc, 1, null)
                    : new NpcTemplateSourceResult(Key(HostBase + host), NpcTemplateReason.Own, 0, null), result);
            }
    }

    [Fact]
    public void ASlotPastTheTableAndANonNpcAreRefused()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => Resolve(env, Child, (NpcTemplateSlot)13)).Status);
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => Resolve(env, Race, NpcTemplateSlot.Traits)).Status);
    }

    [Fact]
    public void PackageListIsPkidThenFlstMembersWithNullLinksDroppedAndUndecidedWhenAChainStops()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var expected = new[] { Key(PkA), Key(PkA), Key(PkB), Key(PkC) };
        var own = env.NpcPackageList(env.Winner(Key(PkOwn))!.Value);
        Assert.Equal(NpcTemplateReason.Own, own.Origin.Reason);
        Assert.Equal(expected, own.Keys);
        var child = env.NpcPackageList(env.Winner(Key(PkChild))!.Value);
        Assert.Equal((NpcTemplateReason.TemplateNpc, Key(PkOwn)), (child.Origin.Reason, child.Origin.Source));
        Assert.Equal(expected, child.Keys);
        var stuck = env.NpcPackageList(env.Winner(Key(PkAiStuck))!.Value);
        Assert.Null(stuck.Keys);
        Assert.Equal((NpcTemplateReason.LeveledList, (FormKey?)Key(Leveled)), (stuck.Origin.Reason, stuck.Origin.Blocker));
        Assert.Equal(Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => env.NpcPackageList(env.Winner(Key(Race))!.Value)).Status);
    }

    [Fact]
    public void VoiceTypeFollowsTpltWithoutTemplateFlagsAndOwnVtckWins()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var child = env.NpcVoiceType(env.Winner(Key(VChild))!.Value);
        Assert.Equal((Key(VB), NpcTemplateReason.TemplateNpc, Key(VParent)), (child.Voice, child.Origin.Reason, child.Origin.Source));
        var flagged = env.NpcVoiceType(env.Winner(Key(VFlaggedOwn))!.Value);
        Assert.Equal((Key(VA), NpcTemplateReason.Own), (flagged.Voice, flagged.Origin.Reason));
        var leveled = env.NpcVoiceType(env.Winner(Key(VToLeveled))!.Value);
        Assert.Null(leveled.Voice);
        Assert.Equal((NpcTemplateReason.LeveledList, (FormKey?)Key(Leveled)), (leveled.Origin.Reason, leveled.Origin.Blocker));
    }

    [Fact]
    public void GlobalValueRequiresTheConstantFlagOnlyWhenAskedAndWidensTheStoredFloat()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Equal((double)0.1f, env.GlobalValue(env.Winner(Key(GlobConst))!.Value, true).Value);
        var plain = env.Winner(Key(GlobPlain))!.Value;
        Assert.Equal(GlobReason.NotConstant, env.GlobalValue(plain, true).Reason);
        Assert.Null(env.GlobalValue(plain, true).Value);
        Assert.Equal(-2.25, env.GlobalValue(plain, false).Value);
        Assert.Equal(GlobReason.NoValue, env.GlobalValue(env.Winner(Key(GlobNoValue))!.Value, false).Reason);
        Assert.Equal(GlobReason.NotGlob, env.GlobalValue(env.Winner(Key(Race))!.Value, false).Reason);
    }

    [Fact]
    public void FaceGenDecodesTintsMorphsHeadPartsAndHairColorThroughInterop()
    {
        static byte[] U16Pair(ushort a, ushort b)
        {
            var buf = new byte[4];
            BitConverter.GetBytes(a).CopyTo(buf, 0);
            BitConverter.GetBytes(b).CopyTo(buf, 2);
            return buf;
        }
        static byte[] Tend(byte value, byte r, byte g, byte b, byte a, short templateIdx)
        {
            var buf = new byte[7];
            buf[0] = value;
            buf[1] = r;
            buf[2] = g;
            buf[3] = b;
            buf[4] = a;
            BitConverter.GetBytes(templateIdx).CopyTo(buf, 5);
            return buf;
        }
        static byte[] Ttec(uint clfmId, float alpha, ushort templateIdx, uint blendOp)
        {
            var buf = new byte[14];
            BitConverter.GetBytes(clfmId).CopyTo(buf, 0);
            BitConverter.GetBytes(alpha).CopyTo(buf, 4);
            BitConverter.GetBytes(templateIdx).CopyTo(buf, 8);
            BitConverter.GetBytes(blendOp).CopyTo(buf, 10);
            return buf;
        }
        static byte[] U32Array(params uint[] values)
        {
            var buf = new byte[values.Length * 4];
            for (var i = 0; i < values.Length; i++) BitConverter.GetBytes(values[i]).CopyTo(buf, i * 4);
            return buf;
        }

        const uint clfmHair = 0xA01;
        const uint clfmLips = 0xA02;
        const uint hdptHair = 0xA10;
        const uint hdptExtra = 0xA11;
        const uint raceId = 0xA20;
        const uint npcId = 0xA30;

        var acbs = new byte[20];
        BitConverter.GetBytes(1u).CopyTo(acbs, 0);
        var raceData = new byte[200];
        BitConverter.GetBytes(2u).CopyTo(raceData, 32);

        var pluginBytes = Build(1, Array.Empty<string>(),
            Top("CLFM",
                new Rec("CLFM", clfmHair, new (string, byte[])[] { ("EDID", Z("HairChestnut")), ("CNAM", F32(0.375f)), ("FNAM", U32(7)) }),
                new Rec("CLFM", clfmLips, new (string, byte[])[] { ("EDID", Z("LipRose")), ("CNAM", new byte[] { 200, 80, 95, 255 }), ("FNAM", U32(1)) })),
            Top("HDPT",
                new Rec("HDPT", hdptExtra, new (string, byte[])[] { ("EDID", Z("Hairline01")), ("MODL", Z(@"Actors\Character\Hairline01.nif")), ("DATA", new byte[] { 0x0C }), ("PNAM", U32(3)) }),
                new Rec("HDPT", hdptHair, new (string, byte[])[] { ("EDID", Z("Hair01")), ("MODL", Z(@"Actors\Character\Hair01.nif")), ("DATA", new byte[] { 0x05 }), ("PNAM", U32(3)), ("HNAM", U32(hdptExtra)) })),
            Top("RACE", new Rec("RACE", raceId, new (string, byte[])[]
            {
                ("EDID", Z("HumanFaceGen")), ("DATA", raceData), ("HCLF", U32Array(clfmLips, clfmHair)),
                ("NAM0", Array.Empty<byte>()), ("FNAM", Array.Empty<byte>()),
                ("TTGP", Z("Makeup")),
                ("TETI", U16Pair(7, 1101)), ("TTGP", Z("Lipstick")),
                ("CTDA", new byte[] { 0, 0, 0, 0, 0, 0, 0, 0, 72, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }),
                ("TTET", Z(@"Actors\Character\TintMasks\Lipstick.dds")), ("TTEB", U32(1)),
                ("TTEC", Ttec(clfmLips, 0.85f, 3, 2)),
                ("TTGE", U32(2)),
                ("MPGN", Z("Nose")), ("MPPI", U32(42)), ("MPPN", Z("Nose Bridge")), ("MPPM", Z("NoseBridgeHigh")),
                ("MSID", U32(100)), ("MSM0", Z("NoseNarrow")), ("MSM1", Z("NoseWide")),
                ("FMRI", U32(7)), ("FMRN", Z("Cheeks")),
            })),
            Top("NPC_", new Rec("NPC_", npcId, new (string, byte[])[]
            {
                ("EDID", Z("NoraTest")), ("ACBS", acbs), ("RNAM", U32(raceId)),
                ("QNAM", F32(0.8f, 0.65f, 0.55f, 0.9f)), ("HCLF", U32(clfmHair)), ("PNAM", U32(hdptHair)),
                ("FMIN", F32(0.75f)), ("MRSV", F32(0.1f, 0.2f, 0.3f, 0.4f, 0.5f)),
                ("TETI", U16Pair(1, 1101)), ("TEND", Tend(80, 210, 70, 90, 255, 3)),
                ("FMRI", U32(7)), ("FMRS", F32(0.1f, -0.2f, 0.3f, 0.01f, 0.02f, 0.03f, 1.05f)),
                ("MSDK", U32Array(100, 42)), ("MSDV", F32(-0.6f, 0.4f)),
            })));

        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { temp.Write("Base.esm", pluginBytes) });

        var raceFg = env.RaceFaceGen(env.Winner(new FormKey("Base.esm", raceId))!.Value, true);
        Assert.Empty(raceFg.Stubs);
        Assert.NotNull(raceFg.DefaultHairColor);
        Assert.True(raceFg.DefaultHairColor!.IsRemappingIndex);
        Assert.Equal(0.375f, raceFg.DefaultHairColor.RemappingIndex);
        Assert.Single(raceFg.TintLayers);
        Assert.Equal("Lipstick", raceFg.TintLayers[0].GroupName);
        Assert.Equal(2u, raceFg.TintLayers[0].CategoryIndex);
        Assert.Equal("textures/actors/character/tintmasks/lipstick.dds", raceFg.TintLayers[0].MaskTextures[0]);
        // Regression: the managed call drops a tint entry's conditions or reads freed rows.
        var tintConditions = env.RaceTintConditions(env.Winner(new FormKey("Base.esm", raceId))!.Value, true);
        Assert.Equal((ushort)72, Assert.Single(Assert.Single(tintConditions)).Function);

        var npcFg = env.NpcFaceGen(env.Winner(new FormKey("Base.esm", npcId))!.Value, 1, 0);
        Assert.Empty(npcFg.Stubs);
        Assert.NotNull(npcFg.HairColor);
        Assert.True(npcFg.HairColor!.IsRemappingIndex);
        Assert.Equal(0.375f, npcFg.HairColor.RemappingIndex);
        Assert.Equal(2, npcFg.HeadParts.Count);
        Assert.Equal("meshes/actors/character/hair01.nif", npcFg.HeadParts[0].ModelEntry);
        Assert.Single(npcFg.HeadParts[0].ExtraParts);
        Assert.Single(npcFg.TintLayers);
        Assert.True(npcFg.TintLayers[0].ResolvedFromRace);
        Assert.Equal("Lipstick", npcFg.TintLayers[0].GroupName);
        Assert.Single(npcFg.FaceBoneMorphs);
        Assert.Equal("Cheeks", npcFg.FaceBoneMorphs[0].RegionName);
        Assert.Equal(2, npcFg.MorphSliders.Count);
        Assert.Equal("NoseNarrow", npcFg.MorphSliders[0].TriMorphName);
        Assert.Equal(0.6f, npcFg.MorphSliders[0].TriWeight, 5);
        Assert.Equal("NoseBridgeHigh", npcFg.MorphSliders[1].TriMorphName);
    }
}

public class NpcGameplayTests
{
    [Fact]
    public void DecodesStoredFactionsPerksAndAi()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var gameplay = env.NpcGameplay(env.Winner(Key(Npc))!.Value);
        Assert.Equal(Key(Npc), gameplay.Npc);
        Assert.Equal(12u, gameplay.LevelRaw);
        Assert.Equal(Key(Race), gameplay.Race);
        Assert.Equal(Key(Style), gameplay.CombatStyle);
        Assert.Null(gameplay.TemplateBase);
        Assert.Equal(new[] { new NpcFaction(Key(FactionA), 2) }, gameplay.Factions);
        Assert.Equal(new[] { new NpcPerk(Key(Perk), 3u) }, gameplay.Perks);
        Assert.Equal(new[] { Key(Spell) }, gameplay.Spells);
        Assert.Equal(new NpcAi(1, 2, 3, 4, 5, 6), gameplay.Ai);
        Assert.Equal<(uint, uint)?>((150u, 40u), gameplay.CalculatedStats);
        Assert.Empty(gameplay.Stubs);
    }

    [Fact]
    public void ActorValueBaseReadsCalculatedStatsAndSumsSpecialFromRecords()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp, RichNpc());
        var npc = env.Winner(Key(Npc))!.Value;
        var health = env.ActorValueBase(npc, Key(Health));
        Assert.Equal(new ActorValueBaseOutcome(150, AvSource.CalculatedHealth, AvEvidence.RecordStored), health);
        var points = env.ActorValueBase(npc, Key(ActionPoints));
        Assert.Equal(new ActorValueBaseOutcome(40, AvSource.CalculatedActionPoints, AvEvidence.RecordStored), points);
        var strength = env.ActorValueBase(npc, Key(Strength));
        Assert.Equal(new ActorValueBaseOutcome(1, AvSource.SumOfRecords, AvEvidence.RecordStored), strength);
        Assert.Equal(new ActorValueBaseExOutcome(1f, AvSource.SumOfRecords, AvEvidence.RecordStored),
            env.ActorValueBaseEx(npc, Key(Strength)));
        Assert.Equal(new ActorValueBaseExOutcome(150f, AvSource.CalculatedHealth, AvEvidence.RecordStored),
            env.ActorValueBaseEx(npc, Key(Health)));
    }
}
