using System;
using System.Collections.Generic;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record SwfGradientStopRecord(byte Ratio, uint Color);

public sealed record SwfFillStyleRecord(
    byte Kind,
    uint Color,
    ushort BitmapId,
    byte Spread,
    byte Interpolation,
    short? FocalPoint,
    SwfMatrixRecord? Matrix,
    IReadOnlyList<SwfGradientStopRecord> Stops);

public sealed record SwfLineStyleRecord(ushort Width, ushort Flags, uint Color, ushort? MiterLimit,
                                        SwfFillStyleRecord? Fill);

public enum SwfShapeCommandKind
{
    Move,
    StyleChange,
    StraightEdge,
    CurvedEdge,
}

public sealed record SwfShapeCommandRecord(
    SwfShapeCommandKind Kind,
    int X,
    int Y,
    int ControlX,
    int ControlY,
    ushort Fill0,
    ushort Fill1,
    ushort Line);

public sealed record SwfShapeRecord(
    int TagIndex,
    ushort CharacterId,
    byte Version,
    bool HasEdgeBounds,
    byte Flags,
    SwfRectRecord Bounds,
    SwfRectRecord EdgeBounds,
    uint EdgeCount,
    uint CurvedEdgeCount,
    uint StyleChangeCount,
    IReadOnlyList<SwfFillStyleRecord> Fills,
    IReadOnlyList<SwfLineStyleRecord> Lines,
    IReadOnlyList<SwfShapeCommandRecord> Commands);

public sealed record SwfBitmapRecord(int TagIndex, ushort CharacterId, byte Format, ushort Width, ushort Height,
                                     byte? ColorTableSize, long DataSize);

public sealed record SwfJpegRecord(int TagIndex, ushort CharacterId, ushort Deblock, long ImageSize, long? AlphaSize);

public sealed record SwfJpegTablesRecord(int TagIndex, long Size);

public readonly record struct SwfRectRecord(int XMin, int XMax, int YMin, int YMax);

public sealed record SwfMatrixRecord(int ScaleX, int ScaleY, int RotateSkew0, int RotateSkew1, int TranslateX,
                                     int TranslateY);

public sealed record SwfMorphGradientStopRecord(byte StartRatio, byte EndRatio, uint StartColor, uint EndColor);

public sealed record SwfMorphFillStyleRecord(
    byte Kind,
    uint StartColor,
    uint EndColor,
    ushort BitmapId,
    byte Spread,
    byte Interpolation,
    short? StartFocalPoint,
    short? EndFocalPoint,
    SwfMatrixRecord? StartMatrix,
    SwfMatrixRecord? EndMatrix,
    IReadOnlyList<SwfMorphGradientStopRecord> Stops);

public sealed record SwfMorphLineStyleRecord(
    ushort StartWidth,
    ushort EndWidth,
    ushort Flags,
    uint StartColor,
    uint EndColor,
    ushort? StartMiterLimit,
    ushort? EndMiterLimit,
    SwfMorphFillStyleRecord? Fill);

public sealed record SwfMorphShapeRecord(
    int TagIndex,
    ushort CharacterId,
    byte Version,
    bool HasEdgeBounds,
    byte Flags,
    SwfRectRecord StartBounds,
    SwfRectRecord EndBounds,
    SwfRectRecord StartEdgeBounds,
    SwfRectRecord EndEdgeBounds,
    uint StartEdgeCount,
    uint EndEdgeCount,
    IReadOnlyList<SwfMorphFillStyleRecord> Fills,
    IReadOnlyList<SwfMorphLineStyleRecord> Lines,
    IReadOnlyList<SwfShapeCommandRecord> StartCommands,
    IReadOnlyList<SwfShapeCommandRecord> EndCommands);

public readonly record struct SwfEditTextLayoutRecord(
    byte Align, ushort LeftMargin, ushort RightMargin, ushort Indent, short Leading);

public sealed record SwfEditTextRecord(
    int TagIndex,
    ushort CharacterId,
    SwfRectRecord Bounds,
    byte Flags1,
    byte Flags2,
    ushort? FontId,
    string FontClass,
    ushort? FontHeightTwips,
    uint? Color,
    ushort? MaxLength,
    SwfEditTextLayoutRecord? Layout,
    string Variable,
    string Text);

public readonly record struct SwfPaddedSvg(string Svg, float OriginX, float OriginY, float OriginalWidth, float OriginalHeight, float Pad, bool Padded);

public sealed record SwfGlyphSvg(string Svg, double Advance, double Ascent);

public sealed record SwfEditTextEdit(string? Text = null, uint? Color = null, SwfRectRecord? Bounds = null);

public static class SwfEditTextCodec
{
    private sealed class Bits
    {
        private readonly byte[] _data;
        private int _bit;

        public Bits(byte[] data, int bitOffset) => (_data, _bit) = (data, bitOffset);

        public int Bit => _bit;

        public uint Read(int count)
        {
            uint value = 0;
            for (var index = 0; index < count; ++index)
            {
                var current = (uint)((_data[_bit >> 3] >> (7 - (_bit & 7))) & 1);
                value = (value << 1) | current;
                ++_bit;
            }
            return value;
        }

        public int ReadSigned(int count)
        {
            var raw = Read(count);
            var sign = 1u << (count - 1);
            return (int)((raw ^ sign) - sign);
        }

        public void Align() => _bit = (_bit + 7) & ~7;
    }

    private static SwfRectRecord ReadRect(byte[] payload, out int next)
    {
        var bits = new Bits(payload, 16);
        var nbits = (int)bits.Read(5);
        var rect = new SwfRectRecord(bits.ReadSigned(nbits), bits.ReadSigned(nbits),
                                     bits.ReadSigned(nbits), bits.ReadSigned(nbits));
        bits.Align();
        next = bits.Bit / 8;
        return rect;
    }

    private static string ReadZ(byte[] payload, ref int offset)
    {
        var start = offset;
        while (offset < payload.Length && payload[offset] != 0) ++offset;
        var text = Encoding.UTF8.GetString(payload, start, offset - start);
        if (offset < payload.Length) ++offset;
        return text;
    }

    public static SwfEditTextRecord Parse(int tagIndex, byte[] payload)
    {
        if (payload.Length < 4) throw new ArgumentException("the payload is too short for DefineEditText", nameof(payload));
        var id = (ushort)(payload[0] | (payload[1] << 8));
        var bounds = ReadRect(payload, out var offset);
        var flags1 = payload[offset++];
        var flags2 = payload[offset++];
        ushort? fontId = null;
        if ((flags1 & 0x01) != 0)
        {
            fontId = (ushort)(payload[offset] | (payload[offset + 1] << 8));
            offset += 2;
        }
        var fontClass = (flags2 & 0x80) != 0 ? ReadZ(payload, ref offset) : string.Empty;
        ushort? height = null;
        if ((flags1 & 0x01) != 0 || (flags2 & 0x80) != 0)
        {
            height = (ushort)(payload[offset] | (payload[offset + 1] << 8));
            offset += 2;
        }
        uint? color = null;
        if ((flags1 & 0x04) != 0)
        {
            color = ((uint)payload[offset + 3] << 24) | ((uint)payload[offset] << 16) |
                    ((uint)payload[offset + 1] << 8) | payload[offset + 2];
            offset += 4;
        }
        ushort? maxLength = null;
        if ((flags1 & 0x02) != 0)
        {
            maxLength = (ushort)(payload[offset] | (payload[offset + 1] << 8));
            offset += 2;
        }
        SwfEditTextLayoutRecord? layout = null;
        if ((flags2 & 0x20) != 0)
        {
            layout = new SwfEditTextLayoutRecord(payload[offset],
                (ushort)(payload[offset + 1] | (payload[offset + 2] << 8)),
                (ushort)(payload[offset + 3] | (payload[offset + 4] << 8)),
                (ushort)(payload[offset + 5] | (payload[offset + 6] << 8)),
                (short)(payload[offset + 7] | (payload[offset + 8] << 8)));
            offset += 9;
        }
        var variable = ReadZ(payload, ref offset);
        var text = (flags1 & 0x80) != 0 ? ReadZ(payload, ref offset) : string.Empty;
        return new SwfEditTextRecord(tagIndex, id, bounds, flags1, flags2, fontId, fontClass, height,
                                     color, maxLength, layout, variable, text);
    }

}

internal static unsafe class SwfArtReader
{
    private static readonly ushort[] ShapeCodes = { 2, 22, 32, 83 };
    private static readonly ushort[] BitmapCodes = { 20, 36 };
    private static readonly ushort[] JpegCodes = { 6, 21, 35, 90 };

    internal static IReadOnlyList<SwfShapeRecord> ReadShapes(IntPtr swf, IReadOnlyList<ushort> tagCodes)
    {
        var shapes = new List<SwfShapeRecord>();
        for (var index = 0; index < tagCodes.Count; ++index)
        {
            if (Array.IndexOf(ShapeCodes, tagCodes[index]) < 0)
            {
                continue;
            }
            SwfShape shape;
            Call.Check(RadicleNative.SwfShapeAt(swf, (nuint)index, &shape));
            shapes.Add(new SwfShapeRecord(
                index,
                shape.CharacterId,
                shape.Version,
                shape.HasEdgeBounds != 0,
                shape.Flags,
                ToRect(shape.Bounds),
                ToRect(shape.EdgeBounds),
                shape.EdgeCount,
                shape.CurvedEdgeCount,
                shape.StyleChangeCount,
                ReadShapeFills(swf, index, (int)shape.FillStyleCount),
                ReadShapeLines(swf, index, (int)shape.LineStyleCount),
                ReadShapeCommands(swf, index, (int)shape.RecordCount)));
        }
        return shapes;
    }

    internal delegate Status RecordReader(IntPtr swf, nuint tagIndex, nuint record,
                                        Native.SwfShapeRecord* outRecord);

    internal static IReadOnlyList<SwfShapeCommandRecord> ReadCommands(IntPtr swf, int tagIndex, int count,
                                                                      RecordReader reader)
    {
        var commands = new List<SwfShapeCommandRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            Native.SwfShapeRecord record;
            Call.Check(reader(swf, (nuint)tagIndex, (nuint)index, &record));
            commands.Add(new SwfShapeCommandRecord(ToCommandKind(record.Kind), record.X, record.Y, record.ControlX,
                                                   record.ControlY, record.Fill0, record.Fill1, record.Line));
        }
        return commands;
    }

    private static IReadOnlyList<SwfShapeCommandRecord> ReadShapeCommands(IntPtr swf, int tagIndex, int count) =>
        ReadCommands(swf, tagIndex, count, RadicleNative.SwfShapeRecordAt);

    private static SwfShapeCommandKind ToCommandKind(SwfRecordKind kind) => kind switch
    {
        SwfRecordKind.Move => SwfShapeCommandKind.Move,
        SwfRecordKind.StyleChange => SwfShapeCommandKind.StyleChange,
        SwfRecordKind.StraightEdge => SwfShapeCommandKind.StraightEdge,
        SwfRecordKind.CurvedEdge => SwfShapeCommandKind.CurvedEdge,
        _ => throw new ArgumentOutOfRangeException(nameof(kind), kind, "unknown shape record kind"),
    };

    private static IReadOnlyList<SwfFillStyleRecord> ReadShapeFills(IntPtr swf, int tagIndex, int count)
    {
        var fills = new List<SwfFillStyleRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfFillStyle fill;
            Call.Check(RadicleNative.SwfShapeFillAt(swf, (nuint)tagIndex, (nuint)index, &fill));
            fills.Add(ToFillStyle(fill, ReadShapeFillStops(swf, tagIndex, index, (int)fill.StopCount)));
        }
        return fills;
    }

    private static IReadOnlyList<SwfGradientStopRecord> ReadShapeFillStops(IntPtr swf, int tagIndex, int fillIndex,
                                                                          int count)
    {
        var stops = new List<SwfGradientStopRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfGradientStop stop;
            Call.Check(RadicleNative.SwfShapeFillStopAt(swf, (nuint)tagIndex, (nuint)fillIndex, (nuint)index, &stop));
            stops.Add(new SwfGradientStopRecord(stop.Ratio, stop.Color));
        }
        return stops;
    }

    private static IReadOnlyList<SwfGradientStopRecord> ReadShapeLineFillStops(IntPtr swf, int tagIndex, int lineIndex,
                                                                              int count)
    {
        var stops = new List<SwfGradientStopRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfGradientStop stop;
            Call.Check(RadicleNative.SwfShapeLineFillStopAt(swf, (nuint)tagIndex, (nuint)lineIndex, (nuint)index,
                                                           &stop));
            stops.Add(new SwfGradientStopRecord(stop.Ratio, stop.Color));
        }
        return stops;
    }

    private static SwfFillStyleRecord ToFillStyle(SwfFillStyle fill, IReadOnlyList<SwfGradientStopRecord> stops) =>
        new(fill.Kind,
            fill.Color,
            fill.BitmapId,
            fill.Spread,
            fill.Interpolation,
            fill.Kind == 0x13 ? fill.FocalPoint : null,
            ToMatrix(fill.HasMatrix, fill.Matrix),
            stops);

    private static IReadOnlyList<SwfLineStyleRecord> ReadShapeLines(IntPtr swf, int tagIndex, int count)
    {
        var lines = new List<SwfLineStyleRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfLineStyle line;
            Call.Check(RadicleNative.SwfShapeLineAt(swf, (nuint)tagIndex, (nuint)index, &line));
            SwfFillStyleRecord? fill = null;
            if (line.HasFill != 0)
            {
                SwfFillStyle nativeFill;
                Call.Check(RadicleNative.SwfShapeLineFillAt(swf, (nuint)tagIndex, (nuint)index, &nativeFill));
                fill = ToFillStyle(nativeFill,
                                   ReadShapeLineFillStops(swf, tagIndex, index, (int)nativeFill.StopCount));
            }
            lines.Add(new SwfLineStyleRecord(
                line.Width,
                line.Flags,
                line.Color,
                line.HasMiterLimit != 0 ? line.MiterLimit : null,
                fill));
        }
        return lines;
    }

    internal static IReadOnlyList<SwfBitmapRecord> ReadBitmaps(IntPtr swf, IReadOnlyList<ushort> tagCodes)
    {
        var bitmaps = new List<SwfBitmapRecord>();
        for (var index = 0; index < tagCodes.Count; ++index)
        {
            if (Array.IndexOf(BitmapCodes, tagCodes[index]) < 0)
            {
                continue;
            }
            SwfBitmapInfo bitmap;
            Call.Check(RadicleNative.SwfBitmapAt(swf, (nuint)index, &bitmap));
            bitmaps.Add(new SwfBitmapRecord(
                index,
                bitmap.CharacterId,
                bitmap.Format,
                bitmap.Width,
                bitmap.Height,
                bitmap.HasColorTable != 0 ? bitmap.ColorTableSize : null,
                (long)bitmap.DataSize));
        }
        return bitmaps;
    }

    internal static IReadOnlyList<SwfJpegRecord> ReadJpegs(IntPtr swf, IReadOnlyList<ushort> tagCodes)
    {
        var jpegs = new List<SwfJpegRecord>();
        for (var index = 0; index < tagCodes.Count; ++index)
        {
            if (Array.IndexOf(JpegCodes, tagCodes[index]) < 0)
            {
                continue;
            }
            SwfJpegInfo jpeg;
            Call.Check(RadicleNative.SwfJpegAt(swf, (nuint)index, &jpeg));
            jpegs.Add(new SwfJpegRecord(
                index,
                jpeg.CharacterId,
                jpeg.Deblock,
                (long)jpeg.ImageSize,
                jpeg.HasAlpha != 0 ? (long)jpeg.AlphaSize : null));
        }
        return jpegs;
    }

    internal static IReadOnlyList<SwfJpegTablesRecord> ReadJpegTables(IntPtr swf, IReadOnlyList<ushort> tagCodes)
    {
        var tables = new List<SwfJpegTablesRecord>();
        for (var index = 0; index < tagCodes.Count; ++index)
        {
            if (tagCodes[index] != 8)
            {
                continue;
            }
            SwfJpegTablesInfo info;
            Call.Check(RadicleNative.SwfJpegTablesAt(swf, (nuint)index, &info));
            tables.Add(new SwfJpegTablesRecord(index, (long)info.Size));
        }
        return tables;
    }

    private const ushort DefineMorphShapeCode = 46;
    private const ushort DefineMorphShape2Code = 84;

    internal static IReadOnlyList<SwfShapeCommandRecord> MorphCommandsAt(IntPtr swf, int tagIndex, double ratio)
    {
        nuint count = 0;
        Call.Check(RadicleNative.SwfMorphFrameCount(swf, (nuint)tagIndex, ratio, &count));
        var commands = new List<SwfShapeCommandRecord>((int)count);
        for (var index = 0; index < (int)count; ++index)
        {
            Native.SwfShapeRecord record;
            Call.Check(RadicleNative.SwfMorphFrameRecordAt(swf, (nuint)tagIndex, ratio, (nuint)index,
                                                          &record));
            commands.Add(new SwfShapeCommandRecord(ToCommandKind(record.Kind), record.X, record.Y, record.ControlX,
                                                   record.ControlY, record.Fill0, record.Fill1, record.Line));
        }
        return commands;
    }

    internal static IReadOnlyList<SwfMorphShapeRecord> ReadMorphs(IntPtr swf, IReadOnlyList<ushort> tagCodes)
    {
        var morphs = new List<SwfMorphShapeRecord>();
        for (var index = 0; index < tagCodes.Count; ++index)
        {
            if (tagCodes[index] != DefineMorphShapeCode && tagCodes[index] != DefineMorphShape2Code)
            {
                continue;
            }
            SwfMorphShape morph;
            Call.Check(RadicleNative.SwfMorphAt(swf, (nuint)index, &morph));
            morphs.Add(new SwfMorphShapeRecord(
                index,
                morph.CharacterId,
                morph.Version,
                morph.HasEdgeBounds != 0,
                morph.Flags,
                ToRect(morph.StartBounds),
                ToRect(morph.EndBounds),
                ToRect(morph.StartEdgeBounds),
                ToRect(morph.EndEdgeBounds),
                morph.StartEdgeCount,
                morph.EndEdgeCount,
                ReadFillStyles(swf, index, morph.FillStyleCount),
                ReadLineStyles(swf, index, morph.LineStyleCount),
                ReadCommands(swf, index, (int)morph.StartRecordCount,
                             RadicleNative.SwfMorphStartRecordAt),
                ReadCommands(swf, index, (int)morph.EndRecordCount,
                             RadicleNative.SwfMorphEndRecordAt)));
        }
        return morphs;
    }

    private static IReadOnlyList<SwfMorphFillStyleRecord> ReadFillStyles(IntPtr swf, int tagIndex, uint count)
    {
        var fills = new List<SwfMorphFillStyleRecord>((int)count);
        for (var index = 0; index < (int)count; ++index)
        {
            SwfMorphFillStyle fill;
            Call.Check(RadicleNative.SwfMorphFillAt(swf, (nuint)tagIndex, (nuint)index, &fill));
            fills.Add(ToFillStyle(fill, ReadFillStops(swf, tagIndex, index, (int)fill.StopCount)));
        }
        return fills;
    }

    private static IReadOnlyList<SwfMorphLineStyleRecord> ReadLineStyles(IntPtr swf, int tagIndex, uint count)
    {
        var lines = new List<SwfMorphLineStyleRecord>((int)count);
        for (var index = 0; index < (int)count; ++index)
        {
            SwfMorphLineStyle line;
            Call.Check(RadicleNative.SwfMorphLineAt(swf, (nuint)tagIndex, (nuint)index, &line));
            SwfMorphFillStyleRecord? fill = null;
            if (line.HasFill != 0)
            {
                SwfMorphFillStyle nativeFill;
                Call.Check(RadicleNative.SwfMorphLineFillAt(swf, (nuint)tagIndex, (nuint)index, &nativeFill));
                fill = ToFillStyle(nativeFill,
                                   ReadLineFillStops(swf, tagIndex, index, (int)nativeFill.StopCount));
            }
            lines.Add(new SwfMorphLineStyleRecord(
                line.StartWidth,
                line.EndWidth,
                line.Flags,
                line.StartColor,
                line.EndColor,
                line.HasStartMiter != 0 ? line.StartMiter : null,
                line.HasEndMiter != 0 ? line.EndMiter : null,
                fill));
        }
        return lines;
    }

    private static IReadOnlyList<SwfMorphGradientStopRecord> ReadFillStops(IntPtr swf, int tagIndex, int fillIndex,
                                                                          int count)
    {
        var stops = new List<SwfMorphGradientStopRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfMorphGradientStop stop;
            Call.Check(RadicleNative.SwfMorphFillStopAt(swf, (nuint)tagIndex, (nuint)fillIndex, (nuint)index, &stop));
            stops.Add(ToStop(stop));
        }
        return stops;
    }

    private static IReadOnlyList<SwfMorphGradientStopRecord> ReadLineFillStops(IntPtr swf, int tagIndex, int lineIndex,
                                                                              int count)
    {
        var stops = new List<SwfMorphGradientStopRecord>(count);
        for (var index = 0; index < count; ++index)
        {
            SwfMorphGradientStop stop;
            Call.Check(RadicleNative.SwfMorphLineFillStopAt(swf, (nuint)tagIndex, (nuint)lineIndex, (nuint)index,
                                                           &stop));
            stops.Add(ToStop(stop));
        }
        return stops;
    }

    private static SwfMorphFillStyleRecord ToFillStyle(SwfMorphFillStyle fill,
                                                       IReadOnlyList<SwfMorphGradientStopRecord> stops) =>
        new(fill.Kind,
            fill.StartColor,
            fill.EndColor,
            fill.BitmapId,
            fill.Spread,
            fill.Interpolation,
            fill.HasStartFocal != 0 ? fill.StartFocal : null,
            fill.HasEndFocal != 0 ? fill.EndFocal : null,
            ToMatrix(fill.HasStartMatrix, fill.StartMatrix),
            ToMatrix(fill.HasEndMatrix, fill.EndMatrix),
            stops);

    private static SwfMatrixRecord? ToMatrix(int present, int* values) =>
        present == 0
            ? null
            : new SwfMatrixRecord(values[0], values[1], values[2], values[3], values[4], values[5]);

    private static SwfRectRecord ToRect(in SwfRect rect) => new(rect.XMin, rect.XMax, rect.YMin, rect.YMax);

    private static SwfMorphGradientStopRecord ToStop(in SwfMorphGradientStop stop) =>
        new(stop.StartRatio, stop.EndRatio, stop.StartColor, stop.EndColor);
}
