using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System;
using Flash.Display;
using Flash.Events;
using Flash.Filters;
using Flash.Geom;
using Flash.Text;
using Flash;
using Radicle.Interop.Native;
using Scaleform.Gfx;
using Xunit;

namespace Radicle.Interop.Tests;

public class SwfMorphSvgTests
{
    private const ushort MorphId = 3;
    private const ushort SpriteId = 4;

    private static byte[] Rect(int xMax, int yMax)
    {
        var bits = new SwfBitWriter();
        bits.Rect(0, xMax, 0, yMax, 9);
        return bits.ToArray();
    }

    private static byte[] Edges(int moveX, int moveY, int dx, int dy, bool fill = false)
    {
        var bits = new SwfBitWriter();
        bits.Push(0, 1);
        bits.Push(fill ? 0x05u : 0x01u, 5);
        bits.Push(8, 5);
        bits.Push((uint)moveX & 0xFF, 8);
        bits.Push((uint)moveY & 0xFF, 8);
        if (fill) bits.Push(1, 1);
        bits.Push(1, 1);
        bits.Push(1, 1);
        bits.Push(2, 4);
        bits.Push(1, 1);
        bits.Push((uint)dx & 0xF, 4);
        bits.Push((uint)dy & 0xF, 4);
        bits.Push(0, 6);
        return bits.ToArray();
    }

    private static byte[] MorphPayload()
    {
        var start = new List<byte> { 1, 0x00, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0x10 };
        start.AddRange(Edges(1, 2, 4, 6, true));
        var payload = new List<byte>();
        payload.AddRange(SwfFixtures.U16(MorphId));
        payload.AddRange(Rect(100, 80));
        payload.AddRange(Rect(160, 120));
        payload.AddRange(BitConverter.GetBytes((uint)start.Count));
        payload.AddRange(start);
        payload.Add(0);
        payload.AddRange(Edges(-1, -2, -2, -2));
        return payload.ToArray();
    }

    private static byte[] Place(bool move, ushort? character, ushort? ratio)
    {
        var bytes = new List<byte> { (byte)((move ? 0x01 : 0) | (character.HasValue ? 0x02 : 0) | (ratio.HasValue ? 0x10 : 0)) };
        bytes.AddRange(SwfFixtures.U16(1));
        if (character.HasValue) bytes.AddRange(SwfFixtures.U16(character.Value));
        if (ratio.HasValue) bytes.AddRange(SwfFixtures.U16(ratio.Value));
        return bytes.ToArray();
    }

    private static byte[] MorphSpriteMovie()
    {
        var sprite = new List<byte>();
        sprite.AddRange(SwfFixtures.U16(SpriteId));
        sprite.AddRange(SwfFixtures.U16(3));
        sprite.AddRange(SwfFixtures.Tag(26, Place(false, MorphId, 0)));
        sprite.AddRange(SwfFixtures.Tag(1, Array.Empty<byte>()));
        sprite.AddRange(SwfFixtures.Tag(26, Place(true, null, 32768)));
        sprite.AddRange(SwfFixtures.Tag(1, Array.Empty<byte>()));
        sprite.AddRange(SwfFixtures.Tag(26, Place(true, null, 65535)));
        sprite.AddRange(SwfFixtures.Tag(1, Array.Empty<byte>()));
        sprite.AddRange(SwfFixtures.Tag(0, Array.Empty<byte>()));

        var body = new List<byte>();
        body.AddRange(Rect(100, 50));
        body.AddRange(BitConverter.GetBytes((ushort)0x0C00));
        body.AddRange(BitConverter.GetBytes((ushort)1));
        body.AddRange(SwfFixtures.Tag(46, MorphPayload()));
        body.AddRange(SwfFixtures.Tag(39, sprite.ToArray()));
        body.AddRange(SwfFixtures.Tag(26, Place(false, SpriteId, null)));
        body.AddRange(SwfFixtures.Tag(1, Array.Empty<byte>()));
        body.AddRange(SwfFixtures.Tag(0, Array.Empty<byte>()));

        var file = new List<byte> { (byte)'F', (byte)'W', (byte)'S', 10 };
        file.AddRange(BitConverter.GetBytes((uint)(body.Count + 8)));
        file.AddRange(body);
        return file.ToArray();
    }

    [Fact]
    public void ExportsAMorphAtThreeRatiosAsDistinctSvg()
    {
        using var swf = SwfFile.FromBytes(MorphSpriteMovie());

        var start = swf.MorphShapeSvg(MorphId, 0);
        var middle = swf.MorphShapeSvg(MorphId, 32768);
        var end = swf.MorphShapeSvg(MorphId, 65535);
        Assert.StartsWith("<svg", start);
        Assert.Contains("width=\"5\"", start);
        Assert.Contains("width=\"8\"", end);
        Assert.NotEqual(start, middle);
        Assert.NotEqual(middle, end);
        Assert.Contains("fill=\"#ff0000\"", start);
        Assert.Contains("fill=\"#0000ff\"", end);
        Assert.Contains("fill=\"#7f0080\"", middle);
        Assert.Contains("d=\"M0.05 0.1L0 0\"", middle);
        Assert.Equal(start, swf.MorphShapeSvg(MorphId, 0));
    }

    [Fact]
    public void RefusesANonMorphAndAnUnknownCharacter()
    {
        using var swf = SwfFile.FromBytes(MorphSpriteMovie());

        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() => swf.MorphShapeSvg(SpriteId, 0)).Status);
        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() => swf.MorphShapeSvg(99, 0)).Status);
    }

    [Fact]
    public void ReportsThePlaceObjectRatioOnTheFrameInstances()
    {
        using var swf = SwfFile.FromBytes(MorphSpriteMovie());
        using var frames = swf.OpenFrames();

        var timeline = Enumerable.Range(0, frames.TimelineCount).Single(index => frames.TimelineAt(index).CharacterId == SpriteId);
        Assert.Equal(3, frames.TimelineAt(timeline).FrameCount);
        Assert.Equal(new ushort?[] { 0, 32768, 65535 },
                     Enumerable.Range(0, 3).Select(frame => Assert.Single(frames.Instances(timeline, frame)).Ratio));
        Assert.Null(frames.Instances(0, 0).First(instance => instance.CharacterId == SpriteId).Ratio);
    }

    private static readonly string[] SpinnerMovies = { "interface/loadingmenu.swf", "interface/fadermenu.swf" };

    [DataFileFact("Fallout4 - Interface.ba2")]
    public void VanillaSpinnerMorphsExportAtBothEndsAndCarryRatios()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR")!;
        var archivePath = Path.Combine(dataDir, "Fallout4 - Interface.ba2");
        using var archive = Ba2Archive.Open(archivePath);
        foreach (var movie in SpinnerMovies)
        {
            var entry = archive.Entries.First(item => item.Path.Replace('\\', '/').Equals(movie, StringComparison.OrdinalIgnoreCase));
            using var swf = SwfFile.FromArchive(archive, entry.Path);
            var morphs = swf.Characters().Where(item => item.Kind == SwfCharacterKind.Morph).Select(item => item.CharacterId).ToList();
            Assert.NotEmpty(morphs);
            foreach (var id in morphs)
            {
                var start = swf.MorphShapeSvg(id, 0);
                var end = swf.MorphShapeSvg(id, 65535);
                Assert.StartsWith("<svg", start);
                Assert.NotEqual(start, end);
            }

            using var frames = swf.OpenFrames();
            var ratios = new Dictionary<ushort, HashSet<ushort>>();
            for (var timeline = 0; timeline < frames.TimelineCount; ++timeline)
            {
                var info = frames.TimelineAt(timeline);
                for (var frame = 0; frame < info.FrameCount; ++frame)
                {
                    foreach (var instance in frames.Instances(timeline, frame))
                    {
                        if (!morphs.Contains(instance.CharacterId)) continue;
                        if (!ratios.TryGetValue(instance.CharacterId, out var set)) ratios[instance.CharacterId] = set = new HashSet<ushort>();
                        set.Add(instance.Ratio ?? 0);
                    }
                }
            }
            Assert.NotEmpty(ratios);
            Assert.Contains(ratios.Values, set => set.Any(ratio => ratio > 0));
        }
    }
}

public class SwfFontExportTests
{
    private const int Bits = 14;

    private static void Pair(SwfBitWriter bits, int x, int y)
    {
        bits.Push((uint)x & 0x3FFF, Bits);
        bits.Push((uint)y & 0x3FFF, Bits);
    }

    private static byte[] Square()
    {
        var bits = new SwfBitWriter();
        bits.Push(0x10, 8);
        bits.Push(0, 1);
        bits.Push(0x05, 5);
        bits.Push(Bits, 5);
        Pair(bits, 1000, 1000);
        bits.Push(1, 1);
        foreach (var (dx, dy) in new[] { (4000, 0), (0, 4000), (-4000, 0), (0, -4000) })
        {
            bits.Push(3, 2);
            bits.Push(Bits - 2, 4);
            bits.Push(1, 1);
            Pair(bits, dx, dy);
        }
        bits.Push(0, 6);
        return bits.ToArray();
    }

    private static byte[] Blank() => new byte[] { 0x10, 0x00 };

    private static byte[] FontMovie(bool layout)
    {
        var glyphs = new[] { Square(), Blank() };
        var payload = new List<byte>();
        payload.AddRange(SwfFixtures.U16(5));
        payload.Add((byte)(layout ? 0x84 : 0x04));
        payload.Add(1);
        payload.Add(4);
        payload.AddRange(Encoding.ASCII.GetBytes("Test"));
        payload.AddRange(SwfFixtures.U16(2));
        var offset = 6;
        foreach (var glyph in glyphs)
        {
            payload.AddRange(SwfFixtures.U16(offset));
            offset += glyph.Length;
        }
        payload.AddRange(SwfFixtures.U16(offset));
        foreach (var glyph in glyphs) payload.AddRange(glyph);
        payload.AddRange(SwfFixtures.U16(0x41));
        payload.AddRange(SwfFixtures.U16(0x20));
        if (layout)
        {
            payload.AddRange(SwfFixtures.U16(16000));
            payload.AddRange(SwfFixtures.U16(4000));
            payload.AddRange(SwfFixtures.U16(0));
            payload.AddRange(SwfFixtures.U16(3000));
            payload.AddRange(SwfFixtures.U16(1500));
            for (var glyph = 0; glyph < 2; ++glyph) payload.Add(0);
            payload.AddRange(SwfFixtures.U16(1));
            payload.AddRange(SwfFixtures.U16(0x41));
            payload.AddRange(SwfFixtures.U16(0x20));
            payload.AddRange(SwfFixtures.U16(-100 & 0xFFFF));
        }
        var tags = new List<byte>();
        tags.AddRange(SwfFixtures.Tag(75, payload.ToArray(), true));
        tags.AddRange(SwfFixtures.Tag(0, Array.Empty<byte>()));
        var header = new List<byte>();
        header.AddRange(Encoding.ASCII.GetBytes("FWS"));
        header.Add(10);
        header.AddRange(BitConverter.GetBytes((uint)(8 + 9 + 4 + tags.Count)));
        var frame = new SwfBitWriter();
        frame.Rect(0, 11000, 0, 8000, 15);
        header.AddRange(frame.ToArray());
        header.AddRange(SwfFixtures.U16(0x0C00));
        header.AddRange(SwfFixtures.U16(1));
        header.AddRange(tags);
        return header.ToArray();
    }

    [Fact]
    public void FontMetricsReturnsAdvancesAsEmFractionsAndKerning()
    {
        using var movie = SwfFile.FromBytes(FontMovie(layout: true));
        var metrics = movie.FontMetrics(0);
        Assert.Equal(20480u, metrics.UnitsPerEm);
        Assert.Equal((ushort)16000, metrics.Ascent);
        Assert.Equal((ushort)4000, metrics.Descent);
        Assert.Equal(2, metrics.Advances.Count);
        Assert.Equal(3000.0, metrics.Advances[0] * metrics.UnitsPerEm, 6);
        Assert.Equal(1500.0, metrics.Advances[1] * metrics.UnitsPerEm, 6);
        var pair = Assert.Single(metrics.Kerning);
        Assert.Equal(new SwfFontKerningRecord(0x41, 0x20, -100), pair);
    }

    [Fact]
    public void FontTtfReturnsASfntWithTheGlyphsAndANotdef()
    {
        using var movie = SwfFile.FromBytes(FontMovie(layout: true));
        var ttf = movie.FontTtf(0);
        Assert.Equal(0x00010000u, BinaryPrimitives.ReadUInt32BigEndian(ttf));
        uint sum = 0;
        for (var index = 0; index < ttf.Length; index += 4)
            sum += BinaryPrimitives.ReadUInt32BigEndian(ttf.AsSpan(index, 4));
        Assert.Equal(0xB1B0AFBAu, sum);
        var tables = BinaryPrimitives.ReadUInt16BigEndian(ttf.AsSpan(4, 2));
        for (var index = 0; index < tables; ++index)
        {
            var entry = 12 + 16 * index;
            if (Encoding.ASCII.GetString(ttf, entry, 4) != "maxp") continue;
            var offset = (int)BinaryPrimitives.ReadUInt32BigEndian(ttf.AsSpan(entry + 8, 4));
            Assert.Equal(3, BinaryPrimitives.ReadUInt16BigEndian(ttf.AsSpan(offset + 4, 2)));
            return;
        }
        Assert.Fail("the sfnt has no maxp table");
    }

    [Fact]
    public void FontTtfRefusesAFontWithoutALayoutAndATagThatIsNotAFont()
    {
        using var movie = SwfFile.FromBytes(FontMovie(layout: false));
        Assert.Throws<RadicleException>(() => movie.FontTtf(0));
        Assert.Throws<RadicleException>(() => movie.FontTtf(1));
        Assert.Throws<RadicleException>(() => movie.FontMetrics(1));
        Assert.Empty(movie.FontMetrics(0).Advances);
    }
}

internal sealed class SwfBitWriter
{
    private readonly List<byte> _bytes = new();
    private uint _pending;
    private int _filled;

    public void Push(uint value, int count)
    {
        for (var index = 0; index < count; ++index)
        {
            _pending = (_pending << 1) | ((value >> (count - 1 - index)) & 1u);
            if (++_filled == 8)
            {
                _bytes.Add((byte)_pending);
                _pending = 0;
                _filled = 0;
            }
        }
    }

    public void Rect(int xMin, int xMax, int yMin, int yMax, int nbits)
    {
        Push((uint)nbits, 5);
        var mask = (1u << nbits) - 1u;
        Push((uint)xMin & mask, nbits);
        Push((uint)xMax & mask, nbits);
        Push((uint)yMin & mask, nbits);
        Push((uint)yMax & mask, nbits);
        Align();
    }

    public void Align()
    {
        if (_filled != 0) Push(0, 8 - _filled);
    }

    public byte[] ToArray()
    {
        Align();
        return _bytes.ToArray();
    }
}

internal static class SwfFixtures
{
    public static byte[] U16(int value) => new[] { (byte)value, (byte)(value >> 8) };

    public static byte[] Z(string text)
    {
        var bytes = new List<byte>(Encoding.ASCII.GetBytes(text)) { 0 };
        return bytes.ToArray();
    }

    public static byte[] Tag(int code, byte[] payload, bool longHeader = false)
    {
        using var stream = new MemoryStream();
        using var writer = new BinaryWriter(stream);
        if (longHeader || payload.Length >= 0x3F)
        {
            writer.Write((ushort)(((code & 0x3FF) << 6) | 0x3F));
            writer.Write((uint)payload.Length);
        }
        else
        {
            writer.Write((ushort)(((code & 0x3FF) << 6) | payload.Length));
        }
        writer.Write(payload);
        return stream.ToArray();
    }

    private static byte[] EditTextPayload()
    {
        var bytes = new List<byte>();
        bytes.AddRange(U16(11));
        var bits = new SwfBitWriter();
        bits.Rect(0, 400, 0, 200, 12);
        bytes.AddRange(bits.ToArray());
        bytes.Add(0);
        bytes.Add(0);
        bytes.AddRange(Z("variable"));
        return bytes.ToArray();
    }

    private static byte[] PlaceObjectPayload(bool withMatrix)
    {
        var bytes = new List<byte>();
        bytes.Add(withMatrix ? (byte)0x06 : (byte)0x02);
        bytes.AddRange(U16(1));
        bytes.AddRange(U16(11));
        if (withMatrix) bytes.Add(0x00);
        return bytes.ToArray();
    }

    private static byte[] SpritePayload()
    {
        var bytes = new List<byte>();
        bytes.AddRange(U16(14));
        bytes.AddRange(U16(1));
        bytes.AddRange(Tag(43, Z("inner")));
        bytes.AddRange(Tag(1, Array.Empty<byte>()));
        bytes.AddRange(Tag(0, Array.Empty<byte>()));
        return bytes.ToArray();
    }

    public static byte[] Movie(bool withMatrix = true, bool withFilters = false)
    {
        var tags = new List<byte>();
        tags.AddRange(Tag(37, EditTextPayload()));
        tags.AddRange(Tag(43, Z("start")));
        if (withFilters)
        {
            var place = new List<byte> { 0x02, 0x01, 1, 0, 11, 0, 2, 0, 0x10, 0x20, 0x30, 0x40 };
            foreach (var value in new uint[] { 0x00020000, 0x00030000, 0x00010000, 0x00040000 })
                place.AddRange(BitConverter.GetBytes(value));
            place.AddRange(new byte[] { 0x80, 0x01, 0x21, 0x01 });
            place.AddRange(BitConverter.GetBytes(0x00050000u));
            place.AddRange(BitConverter.GetBytes(0x00060000u));
            place.Add(0x10);
            tags.AddRange(Tag(70, place.ToArray()));
        }
        else tags.AddRange(Tag(26, PlaceObjectPayload(withMatrix)));
        tags.AddRange(Tag(1, Array.Empty<byte>()));
        tags.AddRange(Tag(39, SpritePayload()));
        tags.AddRange(Tag(0, Array.Empty<byte>()));

        var header = new List<byte>();
        header.AddRange(Encoding.ASCII.GetBytes("FWS"));
        header.Add(10);
        var total = 8 + 9 + 4 + tags.Count;
        header.AddRange(BitConverter.GetBytes((uint)total));
        var headBits = new SwfBitWriter();
        headBits.Rect(0, 11000, 0, 8000, 15);
        header.AddRange(headBits.ToArray());
        header.AddRange(U16(0x0C00));
        header.AddRange(U16(1));
        header.AddRange(tags);
        return header.ToArray();
    }
}
