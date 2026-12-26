using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

// source:Radicle/src/plugin/reader.cpp; fixture records and groups must use the layout it parses.
internal abstract record Node;

internal sealed record Rec(string Signature, uint FormId, (string Sig, byte[] Data)[] Subs, uint Flags = 0, ushort FormVersion = 131) : Node;

internal sealed record Grp(uint Label, int Type, Node[] Children) : Node;

internal static class Bytes
{
    public static byte[] U32(params uint[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();
    public static byte[] F32(params float[] values) => values.SelectMany(BitConverter.GetBytes).ToArray();
    public static byte[] Z(string text) => Encoding.ASCII.GetBytes(text + "\0");
    public static uint Label(string signature) => BitConverter.ToUInt32(Encoding.ASCII.GetBytes(signature));
}

internal static class PluginWriter
{
    public static Grp Top(string signature, params Node[] children) => new(Bytes.Label(signature), 0, children);

    public static byte[] Build(uint flags, string[] masters, params Node[] groups) => Build(flags, 1.0f, masters, groups);

    public static byte[] Build(uint flags, float version, string[] masters, Node[] groups)
    {
        using var stream = new MemoryStream();
        using var w = new BinaryWriter(stream);
        var tes4 = new List<(string, byte[])> { ("HEDR", Bytes.F32(version).Concat(Bytes.U32(0, 0x900)).ToArray()) };
        foreach (var master in masters)
        {
            tes4.Add(("MAST", Bytes.Z(master)));
            tes4.Add(("DATA", Bytes.U32(0, 0)));
        }
        WriteRecord(w, new Rec("TES4", 0, tes4.ToArray(), flags));
        foreach (var group in groups) WriteNode(w, group);
        return stream.ToArray();
    }

    private static void WriteNode(BinaryWriter w, Node node)
    {
        if (node is Rec rec)
        {
            WriteRecord(w, rec);
            return;
        }
        var grp = (Grp)node;
        using var inner = new MemoryStream();
        using (var iw = new BinaryWriter(inner))
        {
            foreach (var child in grp.Children) WriteNode(iw, child);
        }
        var body = inner.ToArray();
        w.Write(Encoding.ASCII.GetBytes("GRUP"));
        w.Write((uint)(24 + body.Length));
        w.Write(grp.Label);
        w.Write(grp.Type);
        w.Write(0u);
        w.Write(0u);
        w.Write(body);
    }

    private static void WriteRecord(BinaryWriter w, Rec rec)
    {
        var payload = rec.Subs.SelectMany(s =>
            Encoding.ASCII.GetBytes(s.Sig).Concat(BitConverter.GetBytes((ushort)s.Data.Length)).Concat(s.Data)).ToArray();
        w.Write(Encoding.ASCII.GetBytes(rec.Signature));
        w.Write((uint)payload.Length);
        w.Write(rec.Flags);
        w.Write(rec.FormId);
        w.Write(0u);
        // source:Radicle/include/fo4/forms/weather.hpp; WTHR subrecord sizes must match this header form version.
        w.Write(rec.FormVersion);
        w.Write((ushort)0);
        w.Write(payload);
    }
}

internal static class StringsWriter
{
    // Invariant: DL/IL records are a u32 length then the NUL-terminated bytes.
    public static byte[] LengthPrefixedTable(uint id, string text)
    {
        var z = Bytes.Z(text);
        return Bytes.U32(1, (uint)(4 + z.Length), id, 0, (uint)z.Length).Concat(z).ToArray();
    }

    /// <summary>A .STRINGS table: count, data size, (id, offset) rows, NUL-terminated text.</summary>
    public static byte[] Table(params (uint Id, string Text)[] rows)
    {
        using var data = new MemoryStream();
        var offsets = new List<uint>();
        foreach (var (_, text) in rows)
        {
            offsets.Add((uint)data.Length);
            data.Write(Bytes.Z(text));
        }
        using var stream = new MemoryStream();
        using var w = new BinaryWriter(stream);
        w.Write((uint)rows.Length);
        w.Write((uint)data.Length);
        for (var i = 0; i < rows.Length; ++i)
        {
            w.Write(rows[i].Id);
            w.Write(offsets[i]);
        }
        w.Write(data.ToArray());
        return stream.ToArray();
    }
}

public sealed class TempDirectory : IDisposable
{
    public TempDirectory()
    {
        Path = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "radicle_cs_" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path);
    }

    public string Path { get; }

    public string Write(string relative, byte[] bytes)
    {
        var full = System.IO.Path.Combine(Path, relative);
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(full)!);
        File.WriteAllBytes(full, bytes);
        return full;
    }

    public void Dispose()
    {
        try { Directory.Delete(Path, recursive: true); } catch (IOException) { }
    }
}

internal static class GameplayFixture
{
    public const uint FactionA = 0x900, FactionB = 0x901, FactionC = 0x902, FactionD = 0x903, FactionE = 0x904;
    public const uint Health = 0x930, Strength = 0x931, ActionPoints = 0x932;
    public const uint Race = 0x940, Class = 0x941, Style = 0x942, Spell = 0x943, Perk = 0x944, Npc = 0x910;
    public const uint NoStyleNpc = 0x911, CrimeFaction = 0x920, Zone = 0x960, LevelScaling = 0x964;

    public static FormKey Key(uint local) => new("Base.esm", local);

    private static byte[] Words(params uint[] values) => U32(values);

    private static byte[] Acbs(uint flags, ushort level, ushort templateFlags) =>
        U32(flags).Concat(new byte[2]).Concat(BitConverter.GetBytes(level)).Concat(new byte[6])
            .Concat(BitConverter.GetBytes(templateFlags)).Concat(new byte[4]).ToArray();

    private static byte[] Membership(uint id, byte rank) => U32(id).Append(rank).ToArray();

    private static byte[] CalculatedStats(ushort health, ushort actionPoints) =>
        BitConverter.GetBytes(health).Concat(BitConverter.GetBytes(actionPoints)).Concat(new byte[4]).ToArray();

    private static Rec Simple(string signature, uint id, string edid) =>
        new(signature, id, new[] { ("EDID", Z(edid)) });

    private static Rec Fact(uint id, string edid, params (uint Target, int Modifier, uint Reaction)[] relations) =>
        new("FACT", id, new[] { ("EDID", Z(edid)) }
            .Concat(relations.Select(r => ("XNAM", Words(r.Target, unchecked((uint)r.Modifier), r.Reaction)))).ToArray());

    public static Rec RichNpc(uint flags = 0, ushort level = 12, ushort templateFlags = 0) =>
        new("NPC_", Npc, new (string, byte[])[]
        {
            ("EDID", Z("Npc")), ("ACBS", Acbs(flags, level, templateFlags)),
            ("SNAM", Membership(FactionA, 2)), ("DNAM", CalculatedStats(150, 40)),
            ("RNAM", Words(Race)), ("CNAM", Words(Class)), ("ZNAM", Words(Style)),
            ("SPLO", Words(Spell)), ("PRKZ", Words(1)), ("PRKR", Membership(Perk, 3)),
            ("AIDT", new byte[] { 1, 2, 3, 4, 5, 6 }.Concat(new byte[18]).ToArray()),
        });

    public static Rec NpcWithoutStyle() =>
        RichNpc() with
        {
            FormId = NoStyleNpc,
            Subs = RichNpc().Subs.Where(sub => sub.Sig is not ("ZNAM" or "EDID")).Prepend(("EDID", Z("NoStyle"))).ToArray(),
        };

    private static byte[] CrimeValues() =>
        new byte[] { 1, 1 }.Concat(new byte[] { 10, 0, 20, 0, 30, 0, 40, 0, 50, 0 }).Concat(F32(0.5f))
            .Concat(new byte[] { 60, 0, 70, 0 }).ToArray();

    private static byte[] ZoneData(byte minLevel, byte flags, byte maxLevel) =>
        U32(0, 0).Concat(new[] { (byte)0, minLevel, flags, maxLevel }).ToArray();

    public static RadicleEnvironment Load(TempDirectory temp, params Rec[] npcs) =>
        LoadGroups(temp, Array.Empty<Grp>(), npcs);

    public static RadicleEnvironment LoadWithLevelScaling(TempDirectory temp, float slope, params Rec[] npcs) =>
        LoadGroups(temp, new[]
        {
            Top("GMST", new Rec("GMST", LevelScaling, new[] { ("EDID", Z("fLevelScalingMult")), ("DATA", F32(slope)) })),
        }, npcs);

    private static RadicleEnvironment LoadGroups(TempDirectory temp, Grp[] extra, Rec[] npcs)
    {
        var path = temp.Write("Base.esm", Build(0x1, Array.Empty<string>(), new[]
        {
            Top("FACT",
            Fact(FactionA, "FactionA", (FactionB, 0, 1)),
            Fact(FactionB, "FactionB", (FactionA, 0, 2)),
            Fact(FactionC, "FactionC", (FactionD, 5, 3), (FactionE, -50, 1)),
            Fact(FactionD, "FactionD"), Fact(FactionE, "FactionE"),
            new Rec("FACT", CrimeFaction, new[] { ("EDID", Z("Crime")), ("CRVA", CrimeValues()) })),
            Top("ECZN", new Rec("ECZN", Zone, new[] { ("EDID", Z("ZonePlain")), ("DATA", ZoneData(10, 0, 0)) })),
            Top("AVIF", Simple("AVIF", Health, "Health"), Simple("AVIF", Strength, "Strength"),
                Simple("AVIF", ActionPoints, "ActionPoints")),
            Top("RACE", Simple("RACE", Race, "Race")), Top("CLAS", Simple("CLAS", Class, "Class")),
            Top("CSTY", Simple("CSTY", Style, "Style")), Top("SPEL", Simple("SPEL", Spell, "Spell")),
            Top("PERK", Simple("PERK", Perk, "Perk")), Top("NPC_", npcs),
        }.Concat(extra).ToArray()));
        return RadicleEnvironment.Load(new[] { path });
    }
}
