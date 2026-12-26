using System.Buffers.Binary;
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

public sealed class AssetOpsTests
{
    [Fact]
    public void AudioOpsPackUnpackFuzAndCheckWav()
    {
        Assert.False(AudioOps.IsPcmWav(Encoding.ASCII.GetBytes("NOTWAV")));

        var lip = new byte[] { 0x01, 0x02, 0x03, 0x04 };
        var xwm = Encoding.ASCII.GetBytes("RIFFxxxxXWMAfmt ");
        var fuz = AudioOps.PackFuz(lip, xwm);
        Assert.NotEmpty(fuz);

        var unpacked = AudioOps.UnpackFuz(fuz);
        Assert.Equal(lip, unpacked.LipBytes);
        Assert.Equal(xwm, unpacked.XwmBytes);
    }

    [Fact]
    public void ArchiveOpsSanitizeExtractAndRewriteVersion()
    {
        var sanitized = ArchiveOps.SanitizeRelativePath("/textures/actors/test.dds");
        Assert.Equal(@"textures\actors\test.dds", sanitized);

        var tempDir = Path.Combine(Path.GetTempPath(), "radicle_asset_ops_" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(tempDir);
        try
        {
            var payload = Encoding.UTF8.GetBytes("hello-radicle-ba2");
            var archiveBytes = Ba2Writer.General(("misc/hello.txt", payload));
            var srcBa2 = Path.Combine(tempDir, "src.ba2");
            var dstBa2 = Path.Combine(tempDir, "dst.ba2");
            var extracted = Path.Combine(tempDir, "hello.txt");
            File.WriteAllBytes(srcBa2, archiveBytes);

            ArchiveOps.ExtractFile(srcBa2, "misc/hello.txt", extracted, overwrite: true);
            Assert.Equal(payload, File.ReadAllBytes(extracted));

            var rewrite = ArchiveOps.RewriteVersion(srcBa2, dstBa2, version: 8, overwrite: true);
            Assert.Equal(1u, rewrite.FromVersion);
            Assert.Equal(1, rewrite.EntryCount);
            Assert.True(rewrite.BytesWritten > 0);
            Assert.True(File.Exists(dstBa2));
        }
        finally
        {
            if (Directory.Exists(tempDir))
                Directory.Delete(tempDir, recursive: true);
        }
    }

    private static byte[] MakeBgemV2(string baseTexture)
    {
        using var stream = new MemoryStream();
        using (var writer = new BinaryWriter(stream, Encoding.ASCII, leaveOpen: true))
        {
            void Text(string text)
            {
                var bytes = Encoding.ASCII.GetBytes(text + "\0");
                writer.Write((uint)bytes.Length);
                writer.Write(bytes);
            }

            writer.Write(0x4D454742u);
            writer.Write(2u);
            writer.Write(0u);
            for (var i = 0; i < 4; ++i) writer.Write(0f);
            writer.Write(1f);
            writer.Write((byte)0);
            writer.Write(0u);
            writer.Write(0u);
            writer.Write((byte)0);
            for (var i = 0; i < 11; ++i) writer.Write(false);
            writer.Write(0f);
            writer.Write(false);
            writer.Write(0f);
            writer.Write(false);

            Text(baseTexture);
            Text("Textures\\grey.dds");
            Text("Textures\\env.dds");
            Text("Textures\\normal.dds");
            writer.Write(0u);

            for (var i = 0; i < 6; ++i) writer.Write(false);
            for (var i = 0; i < 3; ++i) writer.Write(1f);
            writer.Write(1f);
            for (var i = 0; i < 4; ++i) writer.Write(0f);
            writer.Write(0.5f);
            writer.Write((byte)7);
            writer.Write(0.25f);
        }
        return stream.ToArray();
    }

    [Fact]
    public void MaterialOpsJsonRoundTripAndApplyField()
    {
        var initial = MakeBgemV2("Textures\\old.dds");
        var updated = MaterialOps.MaterialApplyField(initial, "TileU", "true");
        var serialized = MaterialOps.MaterialToJson(updated);
        Assert.Contains("bgem", serialized, StringComparison.OrdinalIgnoreCase);

        var roundTrippedBytes = MaterialOps.MaterialFromJson(serialized);
        using var roundTripped = MaterialFile.FromBytes(roundTrippedBytes);
        Assert.Equal(MaterialFormat.Bgem, roundTripped.Format);
        Assert.Equal(2u, roundTripped.Version);
        Assert.True((roundTripped.GetU32("TileFlags") & 2u) != 0);
        Assert.Equal("Textures\\old.dds", roundTripped.GetText("BaseTexture"));
    }
}

public class DdsImageTests
{
    private static void PutU32(byte[] bytes, int offset, uint value) =>
        BinaryPrimitives.WriteUInt32LittleEndian(bytes.AsSpan(offset, 4), value);

    private static byte[] Dx10Dds(byte dxgi, byte[] surface, int mipCount = 1, int width = 4, int height = 4)
    {
        var bytes = new byte[148];
        PutU32(bytes, 0, 0x20534444U);
        PutU32(bytes, 4, 124);
        PutU32(bytes, 12, (uint)height);
        PutU32(bytes, 16, (uint)width);
        PutU32(bytes, 28, (uint)mipCount);
        PutU32(bytes, 76, 32);
        PutU32(bytes, 80, 0x4U);
        PutU32(bytes, 84, 0x30315844U);
        PutU32(bytes, 108, 0x1000);
        PutU32(bytes, 128, dxgi);
        PutU32(bytes, 132, 3);
        PutU32(bytes, 140, 1);
        var result = new List<byte>(bytes);
        result.AddRange(surface);
        return result.ToArray();
    }

    private static byte[] SolidBgra(byte red, byte green, byte blue)
    {
        var pixels = new byte[16 * 4];
        for (var i = 0; i < 16; ++i)
        {
            pixels[i * 4] = blue;
            pixels[i * 4 + 1] = green;
            pixels[i * 4 + 2] = red;
            pixels[i * 4 + 3] = 255;
        }
        return pixels;
    }

    private static byte[] Dx10CubeDds(byte dxgi, params byte[][] faces)
    {
        var bytes = new byte[148];
        PutU32(bytes, 0, 0x20534444U);
        PutU32(bytes, 4, 124);
        PutU32(bytes, 12, 4);
        PutU32(bytes, 16, 4);
        PutU32(bytes, 28, 1);
        PutU32(bytes, 76, 32);
        PutU32(bytes, 80, 0x4U);
        PutU32(bytes, 84, 0x30315844U);
        PutU32(bytes, 108, 0x1000);
        PutU32(bytes, 112, 0x200U | 0xFC00U);
        PutU32(bytes, 128, dxgi);
        PutU32(bytes, 132, 3);
        PutU32(bytes, 136, 0x4U);
        PutU32(bytes, 140, 1);
        var result = new List<byte>(bytes);
        foreach (var face in faces) result.AddRange(face);
        return result.ToArray();
    }

    private static byte[] Bc1White() => new byte[] { 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

    private static byte[] Bc5RedGreen()
    {
        var block = new byte[] { 255, 0, 0, 0, 0, 0, 0, 0 };
        var surface = new List<byte>(block);
        surface.AddRange(block);
        return surface.ToArray();
    }

    [Fact]
    public void ReportsTheHeader()
    {
        var image = DdsImage.FromBytes(Dx10Dds(71, Bc1White()));
        Assert.Equal(71U, image.Format);
        Assert.Equal(1, image.MipCount);
        Assert.Equal(4, image.Width);
        Assert.Equal(4, image.Height);
        Assert.Equal(8, image.PayloadSize);
        Assert.False(image.IsBc5);
        Assert.Equal(148, image.DataOffset);
        Assert.Equal(1, image.FaceCount);
        Assert.False(image.IsCubeMap);
    }

    [Fact]
    public void ReportsTheContainerLayoutAndDecodesEachCubeFace()
    {
        var image = DdsImage.FromBytes(Dx10CubeDds(87, SolidBgra(255, 0, 0), SolidBgra(0, 255, 0),
            SolidBgra(0, 0, 255), SolidBgra(255, 255, 0), SolidBgra(0, 255, 255), SolidBgra(255, 0, 255)));
        Assert.Equal(148, image.DataOffset);
        Assert.Equal(6, image.FaceCount);
        Assert.True(image.IsCubeMap);
        Assert.Equal(new byte[] { 255, 0, 0, 255 }, image.Decode(face: 0)[..4]);
        Assert.Equal(new byte[] { 0, 255, 0, 255 }, image.Decode(face: 1)[..4]);
        Assert.Equal(new byte[] { 0, 0, 255, 255 }, image.Decode(face: 2)[..4]);
        Assert.Equal(new byte[] { 255, 255, 0, 255 }, image.Decode(face: 3)[..4]);
        Assert.Equal(new byte[] { 0, 255, 255, 255 }, image.Decode(face: 4)[..4]);
        Assert.Equal(new byte[] { 255, 0, 255, 255 }, image.Decode(face: 5)[..4]);
    }

    [Fact]
    public void RejectsAFacePastTheFaceCount()
    {
        var image = DdsImage.FromBytes(Dx10CubeDds(87, SolidBgra(255, 0, 0), SolidBgra(0, 255, 0),
            SolidBgra(0, 0, 255), SolidBgra(255, 255, 0), SolidBgra(0, 255, 255), SolidBgra(255, 0, 255)));
        Assert.Throws<ArgumentOutOfRangeException>(() => image.Decode(face: 6));
        Assert.Throws<ArgumentOutOfRangeException>(() => image.Decode(face: -1));
    }

    [Fact]
    public void DecodesBc1Pixels()
    {
        var image = DdsImage.FromBytes(Dx10Dds(71, Bc1White()));
        var pixels = image.DecodePixels();
        Assert.Equal(4, pixels.Width);
        Assert.Equal(4, pixels.Height);
        Assert.Equal(64, pixels.Rgba.Length);
        Assert.Equal(new byte[] { 255, 255, 255, 255 }, pixels.Rgba[..4]);
    }

    [Fact]
    public void StaticDecodeRgbaMatchesTheInstanceDecodeAndRefusesEmptyBytes()
    {
        var bytes = Dx10Dds(83, Bc5RedGreen());
        var image = DdsImage.FromBytes(bytes);
        var pixels = DdsImage.DecodeRgba(bytes);
        Assert.Equal(4, pixels.Width);
        Assert.Equal(4, pixels.Height);
        Assert.Equal(image.Decode(), pixels.Rgba);
        Assert.Equal(image.Decode(reconstructZ: true), DdsImage.DecodeRgba(bytes, 0, true).Rgba);
        Assert.Throws<ArgumentException>(() => DdsImage.DecodeRgba(ReadOnlySpan<byte>.Empty));
    }

    [Fact]
    public void DecodesBc5WithReconstructedZ()
    {
        var image = DdsImage.FromBytes(Dx10Dds(83, Bc5RedGreen()));
        Assert.True(image.IsBc5);
        Assert.Equal(new byte[] { 255, 255, 0, 255 }, image.DecodePixels().Rgba[..4]);
        Assert.Equal(new byte[] { 255, 255, 128, 255 }, image.DecodePixels(reconstructZ: true).Rgba[..4]);
    }

    [Fact]
    public void RefusesReconstructZOnFormatsOtherThanUnsignedBc5()
    {
        var bc1 = DdsImage.FromBytes(Dx10Dds(71, Bc1White()));
        var bc1Error = Assert.Throws<RadicleException>(() => bc1.DecodePixels(reconstructZ: true));
        Assert.Equal(Native.Status.InvalidArgument, bc1Error.Status);

        var snorm = DdsImage.FromBytes(Dx10Dds(84, Bc5RedGreen()));
        var snormError = Assert.Throws<RadicleException>(() => snorm.DecodePixels(reconstructZ: true));
        Assert.Equal(Native.Status.InvalidArgument, snormError.Status);
    }

    [Fact]
    public void DecodesUncompressedRgba8()
    {
        var surface = new byte[64];
        for (var i = 0; i < 16; ++i)
        {
            surface[i * 4] = (byte)i;
            surface[i * 4 + 1] = (byte)(i + 16);
            surface[i * 4 + 2] = (byte)(i + 32);
            surface[i * 4 + 3] = (byte)(i + 48);
        }
        var image = DdsImage.FromBytes(Dx10Dds(28, surface));
        Assert.Equal(28U, image.Format);
        Assert.Equal(new byte[] { 0, 16, 32, 48 }, image.Decode()[..4]);
    }

    [Fact]
    public void RejectsAnArraySizeAboveTheSixteenBitCount()
    {
        var bytes = Dx10Dds(71, Bc1White());
        PutU32(bytes, 140, 0x10000U);
        var error = Assert.Throws<RadicleException>(() => DdsImage.FromBytes(bytes));
        Assert.Equal(Native.Status.ParseError, error.Status);
    }

    [Fact]
    public void RejectsAPayloadThatOverflowsASixtyFourBitByteCount()
    {
        var bytes = Dx10Dds(28, new byte[64], mipCount: 255, width: 65535, height: 65535);
        PutU32(bytes, 24, 0xFFFFU);
        PutU32(bytes, 112, 0x200000U);
        PutU32(bytes, 140, 0xFFFFU);
        var error = Assert.Throws<RadicleException>(() => DdsImage.FromBytes(bytes));
        Assert.Equal(Native.Status.ParseError, error.Status);
    }

    [Fact]
    public void DecodesTheRequestedMip()
    {
        var surface = Bc1White();
        var second = new byte[] { 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
        var both = new List<byte>(surface);
        both.AddRange(second);
        var image = DdsImage.FromBytes(Dx10Dds(71, both.ToArray(), mipCount: 2));
        Assert.Equal(2, image.MipCount);
        Assert.Equal(new byte[] { 255, 255, 255, 255 }, image.Decode(0)[..4]);
        Assert.Equal(new byte[] { 0, 0, 0, 0 }, image.Decode(1)[..4]);
        Assert.Throws<ArgumentOutOfRangeException>(() => image.Decode(2));
    }

    private static void ReadEmpty() => DdsImage.FromBytes(ReadOnlySpan<byte>.Empty);

    [Fact]
    public void BlockChainReturnsTheStoredMipRunAndFlipsSignedRgtcOnRequest()
    {
        var surface = new byte[40];
        for (var i = 0; i < surface.Length; ++i) surface[i] = (byte)i;
        surface[0] = 0x80;
        surface[1] = 0x7F;
        surface[32] = 0x00;
        surface[33] = 0x82;
        var file = Dx10Dds(81, surface, mipCount: 2, width: 8, height: 8);

        Assert.Equal(surface[32..], DdsImage.BlockChain(file, 1, 1));
        var flipped = DdsImage.BlockChain(file, 0, 2, unsignedRgtc: true);
        Assert.Equal(40, flipped.Length);
        Assert.Equal(new byte[] { 0x01, 0xFF, surface[2] }, flipped[..3]);
        Assert.Equal(new byte[] { 0x80, 0x02 }, flipped[32..34]);
        Assert.Equal(Native.Status.ParseError,
            Assert.Throws<RadicleException>(() => DdsImage.BlockChain(file, 1, 2)).Status);
        Assert.Throws<ArgumentOutOfRangeException>(() => DdsImage.BlockChain(file, 0, 0));
    }

    private static byte[] Filled(int length, byte value)
    {
        var bytes = new byte[length];
        Array.Fill(bytes, value);
        return bytes;
    }

    [Fact]
    public void FaceBlocksSliceAnUnflaggedCubeAndRejectBadRequests()
    {
        var all = new byte[6 * 56];
        for (var face = 0; face < 6; ++face) Array.Fill(all, (byte)(0x10 + face), face * 56, 56);
        var file = Dx10Dds(71, all, mipCount: 5, width: 8, height: 8);

        Assert.Equal(1, DdsImage.FromBytes(file).FaceCount);
        Assert.Equal(Filled(56, 0x15), DdsImage.FaceBlocks(file, 5, 4, 4));
        Assert.Equal(Filled(32, 0x13), DdsImage.FaceBlocks(file, 3, 4, 1));
        Assert.Equal(Native.Status.ParseError,
            Assert.Throws<RadicleException>(() => DdsImage.FaceBlocks(file, 6, 4, 1)).Status);
        Assert.Equal(Native.Status.ParseError,
            Assert.Throws<RadicleException>(() => DdsImage.FaceBlocks(file, 0, 5, 1)).Status);
        Assert.Throws<ArgumentOutOfRangeException>(() => DdsImage.FaceBlocks(file, 0, 0, 1));
        Assert.Throws<ArgumentOutOfRangeException>(() => DdsImage.FaceBlocks(file, -1, 4, 1));
    }

    [Fact]
    public void RejectsMalformedInput()
    {
        Assert.Throws<ArgumentException>(ReadEmpty);
        var junk = new byte[64];
        var error = Assert.Throws<RadicleException>(() => DdsImage.FromBytes(junk));
        Assert.Equal(Native.Status.ParseError, error.Status);
    }

    [Fact]
    public void EncodesRgbaPixelsIntoAPngAndRejectsAMismatchedBuffer()
    {
        var png = DdsImage.EncodePng(new byte[] { 255, 0, 0, 255, 0, 255, 0, 128 }, 2, 1);
        Assert.Equal(new byte[] { 0x89, (byte)'P', (byte)'N', (byte)'G', 0x0D, 0x0A, 0x1A, 0x0A }, png[..8]);
        Assert.Equal(Native.Status.InvalidArgument,
            Assert.Throws<RadicleException>(() => DdsImage.EncodePng(new byte[8], 3, 1)).Status);
        Assert.Throws<ArgumentOutOfRangeException>(() => DdsImage.EncodePng(new byte[8], 0, 2));
    }
}

public sealed class SeqFileTests
{
    [Fact]
    public void Entries_come_back_as_stored_and_a_torn_file_throws()
    {
        Assert.Equal(new[] { 0x01000800u, 0x000A3BC1u }, SeqFile.Parse([0x00, 0x08, 0x00, 0x01, 0xC1, 0x3B, 0x0A, 0x00]));
        Assert.Empty(SeqFile.Parse([]));
        Assert.Throws<RadicleException>(() => SeqFile.Parse([1, 2, 3]));
    }
}
