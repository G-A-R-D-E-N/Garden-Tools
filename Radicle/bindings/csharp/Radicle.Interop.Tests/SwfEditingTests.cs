using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class SwfEditingTests
{
    [Fact]
    public void ReadsCharactersThroughTheTypedSurface()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var characters = movie.Characters();
        Assert.Equal(2, characters.Count);
        Assert.Equal(SwfCharacterKind.EditText, characters[0].Kind);
        Assert.Equal(11, characters[0].CharacterId);
        Assert.True(characters[0].HasBounds);
        Assert.Equal(SwfCharacterKind.Sprite, characters[1].Kind);
        Assert.Equal(14, characters[1].CharacterId);
        Assert.Equal((ushort)0, characters[1].BitmapWidth);
    }

    [Fact]
    public void ReadsFrameLabelsAndPerFrameDisplayList()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        Assert.Equal(new[] { "start", "inner" }, movie.FrameLabels.Select(label => label.Name));
        using var frames = movie.OpenFrames();
        Assert.Equal(2, frames.TimelineCount);
        Assert.Equal((ushort)0, frames.TimelineAt(0).CharacterId);
        Assert.Equal((ushort)14, frames.TimelineAt(1).CharacterId);
        var instances = frames.Instances(0, 0);
        Assert.Single(instances);
        Assert.Equal((ushort)11, instances[0].CharacterId);
        Assert.Equal((ushort)1, instances[0].Depth);
        Assert.Equal(0u, instances[0].TimelineFrame);
        Assert.Equal(2u, instances[0].CreateTagIndex);
        Assert.Equal(string.IsNullOrEmpty(instances[0].Name) ? "#11" : instances[0].Name, instances[0].Path);
    }

    [Fact]
    public void AnUnfilteredPlacementReportsDefaultEffectsAndRefusesBadIndexes()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        using var frames = movie.OpenFrames();
        var effects = frames.InstanceEffects(0, 0, 0);
        Assert.False(effects.HasColorTransform);
        Assert.True(effects.WorldVisible);
        Assert.Equal(0, effects.FilterCount);
        Assert.Equal(new[] { 256, 256, 256, 256 }, effects.ColorMultiply);
        Assert.Equal(new[] { 0, 0, 0, 0 }, effects.ColorAdd);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => frames.InstanceFilter(0, 0, 0, 0)).Status);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => frames.InstanceEffects(0, 0, 5)).Status);
    }

    [Fact]
    public void FilteredPlacementExposesShadowAndBlurValues()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie(withFilters: true));
        using var frames = movie.OpenFrames();
        Assert.Equal(2, frames.InstanceEffects(0, 0, 0).FilterCount);
        var shadow = frames.InstanceFilter(0, 0, 0, 0);
        Assert.Equal((byte)0, shadow.Id);
        Assert.Equal(0x40102030u, shadow.Color);
        Assert.Equal((2.0, 3.0, 4.0, 1.5), (shadow.BlurX, shadow.BlurY, shadow.Distance, shadow.Strength));
        Assert.Equal(1.0, shadow.Angle);
        Assert.False(shadow.Inner);
        Assert.False(shadow.Knockout);
        Assert.Equal((byte)1, shadow.Passes);
        var blur = frames.InstanceFilter(0, 0, 0, 1);
        Assert.Equal((byte)1, blur.Id);
        Assert.Equal((5.0, 6.0), (blur.BlurX, blur.BlurY));
        Assert.Equal((byte)2, blur.Passes);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => frames.InstanceFilter(0, 0, 0, 2)).Status);
    }

    [Fact]
    public void APlanEditBecomesACommandThatUndoesAndRedoes()
    {
        var original = SwfFixtures.Movie();
        using var movie = SwfFile.FromBytes(original);
        var showFrame = movie.Tags.First(tag => tag.Code == 1 && !tag.InsideSprite);
        var plan = new SwfPlanSpec().Replace(showFrame.Index, new byte[] { 0x00 });

        var applied = movie.ApplyPlan(plan);
        Assert.True(applied.Changed);
        Assert.Equal(1ul, applied.Revision);
        var edited = movie.WriteBytes();
        Assert.NotEqual(original, edited);

        using var historyMovie = SwfFile.FromBytes(original);
        using var history = historyMovie.OpenHistory();
        var appliedByHistory = history.Apply(new SwfPlanSpec().Replace(showFrame.Index, new byte[] { 0x00 }));
        Assert.True(appliedByHistory.Changed);
        Assert.Equal(1ul, appliedByHistory.Revision);
        Assert.Equal(edited, history.WriteBytes());
        Assert.Equal(1, history.UndoCount);

        history.Undo();
        Assert.Equal(original, history.WriteBytes());
        Assert.Equal(1, history.RedoCount);
        history.Redo();
        Assert.Equal(edited, history.WriteBytes());
        Assert.Equal(0, history.RedoCount);
    }

    [Fact]
    public void ARefusalCarriesTheRadicleMessage()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var error = Assert.Throws<RadicleException>(() =>
            movie.ApplyPlan(new SwfPlanSpec().Replace(99, new byte[] { 0x00 })));
        Assert.Equal(Status.InvalidArgument, error.Status);
        Assert.False(string.IsNullOrWhiteSpace(error.Message));
    }
}

public class SwfEditTextTests
{
    [Fact]
    public void ReadsEveryDeclaredFieldOfTheFixture()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var text = movie.EditText(0);
        Assert.Equal((ushort)11, text.CharacterId);
        Assert.Equal(new SwfRectRecord(0, 400, 0, 200), text.Bounds);
        Assert.Equal(0, text.Flags1);
        Assert.Equal(0, text.Flags2);
        Assert.Null(text.FontId);
        Assert.Null(text.Color);
        Assert.Null(text.Layout);
        Assert.Equal("variable", text.Variable);
        Assert.Equal(string.Empty, text.Text);
    }

    [Fact]
    public void RefusesATagThatIsNotAnEditText()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var label = movie.Tags.First(tag => tag.Code == 43 && !tag.InsideSprite);
        Assert.ThrowsAny<Exception>(() => movie.EditText(label.Index));
    }
}

public class SwfPlacementTests
{
    [Fact]
    public void ReadsTheRootPlacementAndItsDepth()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var placements = movie.Placements();
        var root = Assert.Single(placements, placement => !placement.InsideSprite);
        Assert.Equal(26, root.TagCode);
        Assert.Equal((ushort)1, root.Depth);
        Assert.Equal((ushort)11, root.CharacterId);
    }

    [Fact]
    public void ChangingDepthKeepsEveryOtherPlacementByteAndUndoesCleanly()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var placement = movie.Placements().First(item => !item.InsideSprite);
        var original = movie.Payload(placement.TagIndex);
        var result = movie.SetDepth(placement.TagIndex, 7);
        Assert.True(result.Changed);
        var edited = movie.Payload(placement.TagIndex);
        Assert.Equal(original.Length, edited.Length);
        Assert.Equal((byte)7, edited[1]);
        Assert.Equal((byte)0, edited[2]);
        for (var index = 0; index < original.Length; ++index)
        {
            if (index is 1 or 2) continue;
            Assert.Equal(original[index], edited[index]);
        }
        Assert.Equal((ushort)7, movie.Placements().First(item => !item.InsideSprite).Depth);
        using var historyMovie = SwfFile.FromBytes(SwfFixtures.Movie());
        using var history = historyMovie.OpenHistory();
        history.Apply(new SwfPlanSpec().Replace(placement.TagIndex, edited));
        history.Undo();
        Assert.Equal(original, historyMovie.Payload(placement.TagIndex));
    }

    [Fact]
    public void RefusesATagThatIsNotAPlacement()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var label = movie.Tags.First(tag => tag.Code == 43);
        Assert.ThrowsAny<Exception>(() => movie.SetDepth(label.Index, 2));
    }

    [Fact]
    public void ReadsAPlaceObject3CharacterAfterItsClassName()
    {
        var payload = new byte[] { 0x06, 0x08, 0x03, 0x00, (byte)'C', (byte)'l', (byte)'s', 0x00, 0x0B, 0x00, 0x00 };
        var record = SwfPlacementCodec.Parse(new SwfTagRecord(0, 70, "PlaceObject3", (uint)payload.Length, 0, -1, 0, false, false, payload.Length), payload);
        Assert.Equal((ushort)3, record.Depth);
        Assert.Equal((ushort)11, record.CharacterId);
        SwfPlacementMatrixCodec.Read(70, payload, out var matrixStart, out var matrixEnd);
        Assert.Equal(10, matrixStart);
        Assert.Equal(11, matrixEnd);
    }

    [Fact]
    public void IgnoresThePlaceObject3VisibleAndOpaqueFlagsWhenFindingTheCharacter()
    {
        var payload = new byte[] { 0x06, 0x60, 0x03, 0x00, 0x0B, 0x00, 0x00 };
        var record = SwfPlacementCodec.Parse(new SwfTagRecord(0, 70, "PlaceObject3", (uint)payload.Length, 0, -1, 0, false, false, payload.Length), payload);
        Assert.Equal((ushort)11, record.CharacterId);
    }
}

public class SwfPlacementMatrixTests
{
    private static int RootPlacement(SwfFile movie) =>
        movie.Placements().First(item => !item.InsideSprite).TagIndex;

    [Fact]
    public void ReadsTheIdentityMatrix()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var matrix = movie.PlacementMatrix(RootPlacement(movie));
        Assert.False(matrix.HasScale);
        Assert.False(matrix.HasRotate);
        Assert.Equal(0, matrix.TranslateX);
        Assert.Equal(0, matrix.TranslateY);
    }

    [Fact]
    public void MovesThePlacementAndKeepsTheOtherBytes()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var tagIndex = RootPlacement(movie);
        var original = movie.Payload(tagIndex);
        var result = movie.SetPlacementTransform(tagIndex, new SwfPlacementTransformEdit(TranslateX: 100, TranslateY: -50));
        Assert.True(result.Changed);
        var matrix = movie.PlacementMatrix(tagIndex);
        Assert.Equal(100, matrix.TranslateX);
        Assert.Equal(-50, matrix.TranslateY);
        var edited = movie.Payload(tagIndex);
        for (var index = 0; index < 3; ++index) Assert.Equal(original[index], edited[index]);
        Assert.Equal((ushort)1, movie.Placements().First(item => !item.InsideSprite).Depth);
    }

    [Fact]
    public void AddsAScaleWhenTheOriginalMatrixHadNone()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie(withMatrix: false));
        var tagIndex = RootPlacement(movie);
        movie.SetPlacementTransform(tagIndex, new SwfPlacementTransformEdit(ScaleX: 0x10000, ScaleY: 0x8000));
        var matrix = movie.PlacementMatrix(tagIndex);
        Assert.True(matrix.HasScale);
        Assert.Equal(0x10000, matrix.ScaleX);
        Assert.Equal(0x8000, matrix.ScaleY);
    }

    [Fact]
    public void RefusesATagThatIsNotAPlacement()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var label = movie.Tags.First(tag => tag.Code == 43);
        Assert.ThrowsAny<Exception>(() => movie.SetPlacementTransform(label.Index, new SwfPlacementTransformEdit(TranslateX: 1)));
    }

    [Fact]
    public void PlacementEditsFollowLiveTagIndicesAfterInsertion()
    {
        using var movie = SwfFile.FromBytes(SwfFixtures.Movie());
        var originalIndex = RootPlacement(movie);
        movie.ApplyPlan(new SwfPlanSpec().Insert(originalIndex, 43, new byte[] { (byte)'A', 0x00 }));
        var shiftedIndex = originalIndex + 1;
        Assert.Contains(movie.Placements(), item => item.TagIndex == shiftedIndex && !item.InsideSprite);
        Assert.True(movie.SetDepth(shiftedIndex, 9).Changed);
        Assert.Equal((ushort)9, movie.Placements().First(item => item.TagIndex == shiftedIndex).Depth);
        Assert.True(movie.SetPlacementTransform(shiftedIndex, new SwfPlacementTransformEdit(TranslateX: 40, TranslateY: -20)).Changed);
        var matrix = movie.PlacementMatrix(shiftedIndex);
        Assert.Equal(40, matrix.TranslateX);
        Assert.Equal(-20, matrix.TranslateY);
    }
}

public class SwfLayoutTests
{
    private static byte[] Matrix(int scale, int x, int y)
    {
        var bits = new SwfBitWriter();
        bits.Push(1, 1);
        bits.Push(19, 5);
        bits.Push((uint)scale, 19);
        bits.Push((uint)scale, 19);
        bits.Push(0, 1);
        bits.Push(16, 5);
        bits.Push((uint)x & 0xFFFFu, 16);
        bits.Push((uint)y & 0xFFFFu, 16);
        return bits.ToArray();
    }

    private static byte[] Place(int depth, int character, byte[] matrix, string? name = null)
    {
        var bytes = new List<byte> { (byte)(0x02 | 0x04 | (name is null ? 0 : 0x20)) };
        bytes.AddRange(SwfFixtures.U16(depth));
        bytes.AddRange(SwfFixtures.U16(character));
        bytes.AddRange(matrix);
        if (name is not null) bytes.AddRange(SwfFixtures.Z(name));
        return bytes.ToArray();
    }

    private static byte[] EditText()
    {
        var bytes = new List<byte>();
        bytes.AddRange(SwfFixtures.U16(11));
        var bits = new SwfBitWriter();
        bits.Rect(0, 400, 0, 200, 12);
        bytes.AddRange(bits.ToArray());
        bytes.Add(0xE5);
        bytes.Add(0x60);
        bytes.AddRange(SwfFixtures.U16(3));
        bytes.AddRange(SwfFixtures.U16(240));
        bytes.AddRange(new byte[] { 0x11, 0x22, 0x33, 0xFF });
        bytes.Add(2);
        bytes.AddRange(new byte[8]);
        bytes.AddRange(SwfFixtures.Z("v"));
        bytes.AddRange(SwfFixtures.Z("Hi"));
        return bytes.ToArray();
    }

    private static byte[] Sprite(int id, int frames, params byte[][] children)
    {
        var bytes = new List<byte>();
        bytes.AddRange(SwfFixtures.U16(id));
        bytes.AddRange(SwfFixtures.U16(frames));
        foreach (var child in children) bytes.AddRange(child);
        bytes.AddRange(SwfFixtures.Tag(0, Array.Empty<byte>()));
        return bytes.ToArray();
    }

    private static byte[] Font3(int id, string name)
    {
        var bytes = new List<byte>();
        bytes.AddRange(SwfFixtures.U16(id));
        bytes.Add(0x81);
        bytes.Add(1);
        bytes.Add((byte)name.Length);
        bytes.AddRange(Encoding.ASCII.GetBytes(name));
        bytes.AddRange(SwfFixtures.U16(1));
        bytes.AddRange(SwfFixtures.U16(4));
        bytes.AddRange(SwfFixtures.U16(6));
        bytes.AddRange(new byte[] { 0x10, 0x00 });
        bytes.AddRange(SwfFixtures.U16(0x41));
        bytes.AddRange(SwfFixtures.U16(800));
        bytes.AddRange(SwfFixtures.U16(200));
        bytes.AddRange(SwfFixtures.U16(40));
        bytes.AddRange(SwfFixtures.U16(500));
        var bits = new SwfBitWriter();
        bits.Rect(0, 100, 0, 100, 9);
        bytes.AddRange(bits.ToArray());
        bytes.AddRange(SwfFixtures.U16(0));
        return bytes.ToArray();
    }

    private static byte[] Movie(params byte[][] tags)
    {
        var body = new List<byte>();
        foreach (var tag in tags) body.AddRange(tag);
        var header = new List<byte>();
        header.AddRange(Encoding.ASCII.GetBytes("FWS"));
        header.Add(10);
        header.AddRange(BitConverter.GetBytes((uint)(8 + 9 + 4 + body.Count)));
        var rect = new SwfBitWriter();
        rect.Rect(0, 11000, 0, 8000, 15);
        header.AddRange(rect.ToArray());
        header.AddRange(SwfFixtures.U16(0x0C00));
        header.AddRange(SwfFixtures.U16(1));
        header.AddRange(body);
        return header.ToArray();
    }

    private static byte[] NamedMovie() => Movie(
        SwfFixtures.Tag(37, EditText()),
        SwfFixtures.Tag(43, SwfFixtures.Z("Open")),
        SwfFixtures.Tag(39, Sprite(14, 1,
            SwfFixtures.Tag(26, Place(1, 11, Matrix(0x20000, 200, 100), "Cell")),
            SwfFixtures.Tag(1, Array.Empty<byte>()))),
        SwfFixtures.Tag(26, Place(2, 14, Matrix(0x10000, 0, 0), "Art")),
        SwfFixtures.Tag(1, Array.Empty<byte>()));

    [Fact]
    public void ReadsTheStageStateAndNamedRowsWithComposedRectsAndText()
    {
        using var movie = SwfFile.FromBytes(NamedMovie());
        var layout = movie.Layout();
        Assert.Equal(new SwfBoundsRecord(0, 0, 550, 400), layout.Stage);
        Assert.Equal(12.0, layout.FrameRate);
        Assert.False(layout.Scripted);
        var state = Assert.Single(layout.States);
        Assert.Equal("Open", state.Label);
        Assert.Equal((ushort)0, state.TimelineId);
        Assert.Equal(2, state.Rows.Count);

        var art = state.Rows[0];
        Assert.Equal("Art", art.Path);
        Assert.Equal(string.Empty, art.ParentPath);
        Assert.Equal(SwfCharacterKind.Sprite, art.Kind);
        Assert.True(art.HasRect);
        Assert.Equal(new SwfBoundsRecord(10, 5, 40, 20), art.Rect);

        var field = state.Rows[1];
        Assert.Equal("Art/Cell", field.Path);
        Assert.Equal("Art", field.ParentPath);
        Assert.Equal(SwfCharacterKind.EditText, field.Kind);
        Assert.Equal(2.0, field.WorldTransform.ScaleX);
        Assert.Equal(10.0, field.WorldTransform.TranslateX);
        Assert.Equal(new SwfBoundsRecord(10, 5, 40, 20), field.Rect);
        Assert.NotNull(field.Text);
        Assert.Equal((ushort?)3, field.Text!.FontId);
        Assert.Equal((double?)12.0, field.Text.FontHeight);
        Assert.Equal((uint?)0xFF112233u, field.Text.Color);
        Assert.Equal((byte?)2, field.Text.Align);
        Assert.True(field.Text.Multiline);
        Assert.True(field.Text.WordWrap);
        Assert.True(field.Text.AutoSize);
        Assert.Equal("v", field.Text.Variable);
        Assert.Equal("Hi", field.Text.Text);
    }

    [Fact]
    public void ReadsTheFontTableAndTheFrameSpanOfASpriteRow()
    {
        var fontName = new List<byte>();
        fontName.AddRange(SwfFixtures.U16(3));
        fontName.AddRange(SwfFixtures.Z("Display"));
        fontName.AddRange(SwfFixtures.Z("(c) Maker"));
        var symbols = new List<byte>();
        symbols.AddRange(SwfFixtures.U16(1));
        symbols.AddRange(SwfFixtures.U16(3));
        symbols.AddRange(SwfFixtures.Z("FaceClass"));
        using var movie = SwfFile.FromBytes(Movie(
            SwfFixtures.Tag(75, Font3(3, "Face")),
            SwfFixtures.Tag(88, fontName.ToArray()),
            SwfFixtures.Tag(76, symbols.ToArray()),
            SwfFixtures.Tag(39, Sprite(14, 3,
                SwfFixtures.Tag(1, Array.Empty<byte>()),
                SwfFixtures.Tag(1, Array.Empty<byte>()),
                SwfFixtures.Tag(1, Array.Empty<byte>()))),
            SwfFixtures.Tag(26, Place(2, 14, Matrix(0x10000, 0, 0), "Art")),
            SwfFixtures.Tag(1, Array.Empty<byte>())));
        var layout = movie.Layout();
        var font = Assert.Single(layout.Fonts);
        Assert.Equal((ushort)3, font.FontId);
        Assert.Equal((byte)3, font.Version);
        Assert.Equal("Face", font.Name);
        Assert.Equal((bool?)true, font.Bold);
        Assert.Equal((bool?)false, font.Italic);
        Assert.Equal((byte?)1, font.Language);
        Assert.Equal((uint?)1, font.GlyphCount);
        Assert.True(font.HasOutlines);
        Assert.Equal((ushort?)800, font.Ascent);
        Assert.Equal((ushort?)200, font.Descent);
        Assert.Equal((short?)40, font.Leading);
        Assert.Equal((uint?)20480, font.UnitsPerEm);
        Assert.NotNull(font.Codes);
        Assert.Equal(new ushort[] { 0x41 }, font.Codes!);
        Assert.Equal("Display", font.FontName);
        Assert.Equal("(c) Maker", font.FontCopyright);
        Assert.Equal("FaceClass", font.FontClass);
        var art = Assert.Single(Assert.Single(layout.States).Rows);
        Assert.Equal(3u, art.ClipFrameCount);
        Assert.Equal(0u, art.ClipFirstFrame);
        Assert.Equal(2u, art.ClipLastFrame);
    }

    [Fact]
    public void ReadsAFontInfoNameStyleAndLanguageAndATextFieldFontClass()
    {
        var font = new byte[] { 0x07, 0x00, 0x02, 0x00, 0x10, 0x14, 0x88, 0x9C, 0xC4, 0x66, 0xA3, 0x2C, 0x40, 0x00 };
        var info = new List<byte>();
        info.AddRange(SwfFixtures.U16(7));
        info.Add(3);
        info.AddRange(Encoding.ASCII.GetBytes("Old"));
        info.Add(0x07);
        info.Add(2);
        info.AddRange(SwfFixtures.U16(0x263A));
        var field = new List<byte>();
        field.AddRange(SwfFixtures.U16(12));
        var bits = new SwfBitWriter();
        bits.Rect(0, 400, 0, 200, 12);
        field.AddRange(bits.ToArray());
        field.Add(0x80);
        field.Add(0x80);
        field.AddRange(SwfFixtures.Z("TextFont"));
        field.AddRange(SwfFixtures.U16(240));
        field.AddRange(SwfFixtures.Z("v"));
        field.AddRange(SwfFixtures.Z("Hi"));
        using var movie = SwfFile.FromBytes(Movie(
            SwfFixtures.Tag(10, font),
            SwfFixtures.Tag(62, info.ToArray()),
            SwfFixtures.Tag(37, field.ToArray()),
            SwfFixtures.Tag(26, Place(1, 12, Matrix(0x10000, 0, 0), "Field")),
            SwfFixtures.Tag(1, Array.Empty<byte>())));
        var layout = movie.Layout();
        var legacy = Assert.Single(layout.Fonts);
        Assert.Equal((byte)1, legacy.Version);
        Assert.Equal("Old", legacy.Name);
        Assert.Equal((bool?)true, legacy.Bold);
        Assert.Equal((bool?)true, legacy.Italic);
        Assert.Equal((byte?)2, legacy.Language);
        Assert.Equal(new ushort[] { 0x263A }, legacy.Codes!);
        var text = Assert.Single(Assert.Single(layout.States).Rows).Text;
        Assert.NotNull(text);
        Assert.Null(text!.FontId);
        Assert.Equal("TextFont", text.FontClass);
        Assert.Equal((double?)12.0, text.FontHeight);
        Assert.Equal("Hi", text.Text);
    }

    [Fact]
    public void TwoOpensOfTheSameBytesGiveTheSameJsonAndHash()
    {
        var bytes = NamedMovie();
        using var first = SwfFile.FromBytes(bytes);
        using var second = SwfFile.FromBytes(bytes);
        var a = first.Layout();
        var b = second.Layout();
        Assert.Equal(a.ToJson(), b.ToJson());
        Assert.Equal(a.Sha256(), b.Sha256());
        Assert.Contains("\"parentPath\":\"Art\"", a.ToJson());
    }

    [Fact]
    public void AScriptThatJumpsMarksEveryRowAsScripted()
    {
        var jump = Movie(
            SwfFixtures.Tag(37, EditText()),
            SwfFixtures.Tag(43, SwfFixtures.Z("Open")),
            SwfFixtures.Tag(12, new byte[] { 0x81, 0x02, 0x00, 0x00, 0x00, 0x00 }),
            SwfFixtures.Tag(26, Place(1, 11, Matrix(0x10000, 0, 0), "Field")),
            SwfFixtures.Tag(1, Array.Empty<byte>()));
        using var movie = SwfFile.FromBytes(jump);
        var layout = movie.Layout();
        Assert.True(layout.Scripted);
        Assert.False(layout.HasAs3);
        Assert.True(layout.LegacyTimelineScript);
        Assert.All(layout.States[0].Rows, row => Assert.True(row.Scripted));
        Assert.All(layout.States[0].Rows, row => Assert.True(row.LegacyTimelineScript));
        Assert.All(layout.States[0].Rows, row => Assert.False(row.HasAs3));
    }

    [Fact]
    public void AnAs3MovieIsFlaggedAs3OnlyAndALegacyJumpIsNot()
    {
        var as3 = Movie(
            SwfFixtures.Tag(37, EditText()),
            SwfFixtures.Tag(43, SwfFixtures.Z("Open")),
            SwfFixtures.Tag(72, new byte[] { 0x00 }),
            SwfFixtures.Tag(26, Place(1, 11, Matrix(0x10000, 0, 0), "Field")),
            SwfFixtures.Tag(1, Array.Empty<byte>()));
        using var movie = SwfFile.FromBytes(as3);
        var layout = movie.Layout();
        Assert.True(layout.Scripted);
        Assert.True(layout.HasAs3);
        Assert.False(layout.LegacyTimelineScript);
        Assert.All(layout.States[0].Rows, row => Assert.True(row.Scripted && row.HasAs3 && !row.LegacyTimelineScript));
    }

    [Fact]
    public void RefusesAMovieWhoseDisplayListDoesNotBuild()
    {
        var move = new List<byte> { 0x05 };
        move.AddRange(SwfFixtures.U16(3));
        move.AddRange(Matrix(0x10000, 0, 0));
        using var movie = SwfFile.FromBytes(Movie(
            SwfFixtures.Tag(26, move.ToArray()),
            SwfFixtures.Tag(1, Array.Empty<byte>())));
        Assert.ThrowsAny<Exception>(() => movie.Layout());
    }

    [Fact]
    public void ToJsonPinsItsBytesAndHashSoAPlatformOrOptionChangeIsDetected()
    {
        var row = new SwfLayoutRowRecord("Art", string.Empty, 2, 14, SwfCharacterKind.Sprite, true, true,
            new SwfBoundsRecord(10, 5, 40, 20), new SwfTransformRecord(1, 0, 0, 1, 10, 5), null, 3, 0, 2, false, false, false, false, null);
        var field = new SwfLayoutRowRecord("Art/Field", "Art", 1, 11, SwfCharacterKind.EditText, true, false,
            new SwfBoundsRecord(0, 0, 0, 0), new SwfTransformRecord(1, 0, 0, 1, 0, 0), null, 0, 0, 0, false, false, false, false,
            new SwfLayoutTextRecord(null, 12, null, null, null, null, null, null, false, false, false, false, false, string.Empty, string.Empty, "TextFont"));
        var state = new SwfLayoutStateRecord("Open", 0, 0, new[] { row, field });
        var fonts = new[]
        {
            new SwfLayoutFontRecord(3, 3, "Face", true, false, 1, 1, true, 800, 200, 40, 20480, new ushort[] { 65 }, "Display", "Maker", "FaceClass"),
            new SwfLayoutFontRecord(7, 1, string.Empty, null, null, null, 1, true, null, null, null, null, null, null, null, null),
        };
        var layout = new SwfLayoutRecord(new SwfBoundsRecord(0, 0, 550, 400), 12, false, false, false, fonts, new[] { state });
        const string expected = "{\"stage\":{\"x\":0,\"y\":0,\"width\":550,\"height\":400},\"frameRate\":12,\"scripted\":false,\"hasAs3\":false,\"legacyTimelineScript\":false,\"fonts\":[{\"fontId\":3,\"version\":3,\"name\":\"Face\",\"bold\":true,\"italic\":false,\"language\":1,\"glyphCount\":1,\"hasOutlines\":true,\"ascent\":800,\"descent\":200,\"leading\":40,\"unitsPerEm\":20480,\"codes\":[65],\"fontName\":\"Display\",\"fontCopyright\":\"Maker\",\"fontClass\":\"FaceClass\"},{\"fontId\":7,\"version\":1,\"name\":\"\",\"bold\":null,\"italic\":null,\"language\":null,\"glyphCount\":1,\"hasOutlines\":true,\"ascent\":null,\"descent\":null,\"leading\":null,\"unitsPerEm\":null,\"codes\":null,\"fontName\":null,\"fontCopyright\":null,\"fontClass\":null}],\"states\":[{\"label\":\"Open\",\"timelineId\":0,\"frame\":0,\"rows\":[{\"path\":\"Art\",\"parentPath\":\"\",\"depth\":2,\"characterId\":14,\"kind\":6,\"visible\":true,\"hasRect\":true,\"rect\":{\"x\":10,\"y\":5,\"width\":40,\"height\":20},\"worldTransform\":{\"scaleX\":1,\"rotateSkew0\":0,\"rotateSkew1\":0,\"scaleY\":1,\"translateX\":10,\"translateY\":5},\"clipDepth\":null,\"clipFrameCount\":3,\"clipFirstFrame\":0,\"clipLastFrame\":2,\"scripted\":false,\"hasAs3\":false,\"legacyTimelineScript\":false,\"duplicatePath\":false,\"text\":null},{\"path\":\"Art/Field\",\"parentPath\":\"Art\",\"depth\":1,\"characterId\":11,\"kind\":4,\"visible\":true,\"hasRect\":false,\"rect\":{\"x\":0,\"y\":0,\"width\":0,\"height\":0},\"worldTransform\":{\"scaleX\":1,\"rotateSkew0\":0,\"rotateSkew1\":0,\"scaleY\":1,\"translateX\":0,\"translateY\":0},\"clipDepth\":null,\"clipFrameCount\":0,\"clipFirstFrame\":0,\"clipLastFrame\":0,\"scripted\":false,\"hasAs3\":false,\"legacyTimelineScript\":false,\"duplicatePath\":false,\"text\":{\"fontId\":null,\"fontHeight\":12,\"color\":null,\"align\":null,\"leftMargin\":null,\"rightMargin\":null,\"indent\":null,\"leading\":null,\"multiline\":false,\"wordWrap\":false,\"autoSize\":false,\"html\":false,\"border\":false,\"variable\":\"\",\"text\":\"\",\"fontClass\":\"TextFont\"}}]}]}";
        Assert.Equal(expected, layout.ToJson());
        Assert.Equal("E6DB56ACE230A8918D904C9280F6F6B60A7F95E87A93FD1CEB19661DFCB6D327", layout.Sha256());
    }
}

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

    [Fact]
    public void VanillaSpinnerMorphsExportAtBothEndsAndCarryRatios()
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR");
        if (string.IsNullOrEmpty(dataDir)) return;
        var archivePath = Path.Combine(dataDir, "Fallout4 - Interface.ba2");
        if (!File.Exists(archivePath)) return;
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
