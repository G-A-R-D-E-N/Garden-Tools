using System.Collections.Generic;
using System.Linq;
using System.Text;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record Ba2RewriteResult(uint FromVersion, int EntryCount, long BytesWritten);

public static class ArchiveOps
{
    static ArchiveOps() => RadicleLibrary.Register();

    public static unsafe Ba2RewriteResult RewriteVersion(string sourcePath, string outputPath, uint version, bool overwrite = false)
    {
        if (string.IsNullOrEmpty(sourcePath)) throw new ArgumentException("a source archive path is required", nameof(sourcePath));
        if (string.IsNullOrEmpty(outputPath)) throw new ArgumentException("an output archive path is required", nameof(outputPath));
        uint fromVersion = 0;
        nuint entryCount = 0;
        nuint bytesWritten = 0;
        Call.Check(RadicleNative.Ba2RewriteVersion(
            sourcePath, outputPath, version, overwrite ? 1 : 0,
            &fromVersion, &entryCount, &bytesWritten));
        return new Ba2RewriteResult(fromVersion, checked((int)entryCount), checked((long)bytesWritten));
    }

    public static void ExtractFile(string archivePath, string innerPath, string outputPath, bool overwrite = false)
    {
        if (string.IsNullOrEmpty(archivePath)) throw new ArgumentException("an archive path is required", nameof(archivePath));
        if (string.IsNullOrEmpty(innerPath)) throw new ArgumentException("an inner archive path is required", nameof(innerPath));
        if (string.IsNullOrEmpty(outputPath)) throw new ArgumentException("an output path is required", nameof(outputPath));
        Call.Check(RadicleNative.Ba2ExtractFile(archivePath, innerPath, outputPath, overwrite ? 1 : 0));
    }

    public static unsafe string SanitizeRelativePath(string rawPath)
    {
        ArgumentNullException.ThrowIfNull(rawPath);
        byte* outUtf8 = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2SanitizeRelativePath(rawPath, &outUtf8, &outSize));
        return Call.TakeText(outUtf8, outSize);
    }

    public static unsafe (Ba2PackOptions Options, Ba2Compression FileCompression) ResolvePackOptions(
        Ba2Kind kind, uint version, string? compressionMode, bool compress, bool shareData, ulong splitMb)
    {
        using var strings = new NativeStrings();
        var settings = new Ba2PackSettings
        {
            Kind = kind,
            Version = version,
            CompressionMode = strings.Add(compressionMode),
            Compress = compress ? 1 : 0,
            ShareData = shareData ? 1 : 0,
            SplitMb = splitMb,
        };
        Ba2PackOptions options;
        Ba2Compression fileCompression;
        Call.Check(RadicleNative.Ba2ResolvePackOptions(&settings, &options, &fileCompression));
        return (options, fileCompression);
    }

    public static unsafe string SplitPath(string basePath, int partIndex)
    {
        ArgumentNullException.ThrowIfNull(basePath);
        byte* outUtf8 = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2SplitPath(basePath, checked((nuint)partIndex), &outUtf8, &outSize));
        return Call.TakeText(outUtf8, outSize);
    }

    public static unsafe bool PathMatches(string path, string? filter, string? mode)
    {
        ArgumentNullException.ThrowIfNull(path);
        int matches = 0;
        Call.Check(RadicleNative.Ba2PathMatches(path, filter, mode, &matches));
        return matches != 0;
    }

    public static unsafe string CollectPackSources(string sourcesJson, string? root)
    {
        ArgumentNullException.ThrowIfNull(sourcesJson);
        byte* outJson = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2CollectPackSources(sourcesJson, root, &outJson, &outSize));
        return Call.TakeText(outJson, outSize);
    }

    public static unsafe string PlanModExport(string requestJson)
    {
        ArgumentNullException.ThrowIfNull(requestJson);
        byte* outJson = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2PlanModExport(requestJson, &outJson, &outSize));
        return Call.TakeText(outJson, outSize);
    }

    public static unsafe string RunModExport(string requestJson)
    {
        ArgumentNullException.ThrowIfNull(requestJson);
        byte* outJson = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.Ba2RunModExport(requestJson, &outJson, &outSize));
        return Call.TakeText(outJson, outSize);
    }

    public static unsafe string AssetCategories()
    {
        byte* outJson = null;
        nuint outSize = 0;
        Call.Check(RadicleNative.AssetCategories(&outJson, &outSize));
        return Call.TakeText(outJson, outSize);
    }

    public static unsafe string AssetClassifyPath(string relativePath)
    {
        ArgumentNullException.ThrowIfNull(relativePath);
        IntPtr category;
        Call.Check(RadicleNative.AssetClassifyPath(relativePath, &category));
        return Utf8.Read(category) ?? string.Empty;
    }
}

public sealed record FuzUnpackResult(byte[] LipBytes, byte[] XwmBytes);

public sealed record LipGenerationResult(byte[] LipBytes, uint FrameCount);

public sealed record AudioChunkSlice(byte[] Wav, double StartSeconds, double Seconds, double TotalSeconds,
                                     bool EndOfStream, uint SampleRate, ushort Channels);

public static class AudioOps
{
    static AudioOps() => RadicleLibrary.Register();

    public static unsafe bool IsPcmWav(ReadOnlySpan<byte> bytes)
    {
        int isPcm = 0;
        fixed (byte* ptr = bytes)
        {
            Call.Check(RadicleNative.AudioIsPcmWav(bytes.IsEmpty ? null : ptr, (nuint)bytes.Length, &isPcm));
        }
        return isPcm != 0;
    }

    public static unsafe byte[] PackFuz(ReadOnlySpan<byte> lipBytes, ReadOnlySpan<byte> xwmBytes)
    {
        byte* outFuz = null;
        nuint outSize = 0;
        fixed (byte* lipPtr = lipBytes)
        fixed (byte* xwmPtr = xwmBytes)
        {
            Call.Check(RadicleNative.AudioPackFuz(
                lipBytes.IsEmpty ? null : lipPtr, (nuint)lipBytes.Length,
                xwmBytes.IsEmpty ? null : xwmPtr, (nuint)xwmBytes.Length,
                &outFuz, &outSize));
        }
        return Call.TakeBytes(outFuz, outSize);
    }

    public static unsafe FuzUnpackResult UnpackFuz(ReadOnlySpan<byte> fuzBytes)
    {
        byte* outLip = null;
        nuint outLipSize = 0;
        byte* outXwm = null;
        nuint outXwmSize = 0;
        fixed (byte* fuzPtr = fuzBytes)
        {
            Call.Check(RadicleNative.AudioUnpackFuz(
                fuzBytes.IsEmpty ? null : fuzPtr, (nuint)fuzBytes.Length,
                &outLip, &outLipSize, &outXwm, &outXwmSize));
        }
        try
        {
            var lipPtr = outLip;
            outLip = null;
            var lip = Call.TakeBytes(lipPtr, outLipSize);
            var xwmPtr = outXwm;
            outXwm = null;
            var xwm = Call.TakeBytes(xwmPtr, outXwmSize);
            return new FuzUnpackResult(lip, xwm);
        }
        finally
        {
            if (outLip != null) RadicleNative.FreeBytes(outLip);
            if (outXwm != null) RadicleNative.FreeBytes(outXwm);
        }
    }

    public static unsafe LipGenerationResult GenerateLip(ReadOnlySpan<byte> wavBytes, string text)
    {
        ArgumentNullException.ThrowIfNull(text);
        byte* outLip = null;
        nuint outLipSize = 0;
        uint frameCount = 0;
        fixed (byte* wavPtr = wavBytes)
        {
            Call.Check(RadicleNative.AudioGenerateLip(
                wavBytes.IsEmpty ? null : wavPtr, (nuint)wavBytes.Length,
                text, &outLip, &outLipSize, &frameCount));
        }
        return new LipGenerationResult(Call.TakeBytes(outLip, outLipSize), frameCount);
    }

    public static unsafe byte[] PcmToWav(ReadOnlySpan<byte> pcm, uint sampleRate, ushort channels, ushort bitsPerSample)
    {
        byte* outWav = null;
        nuint outSize = 0;
        fixed (byte* pcmPtr = pcm)
        {
            Call.Check(RadicleNative.AudioPcmToWav(
                pcm.IsEmpty ? null : pcmPtr, (nuint)pcm.Length, sampleRate, channels, bitsPerSample, &outWav, &outSize));
        }
        return Call.TakeBytes(outWav, outSize);
    }

    public static unsafe AudioChunkSlice DecodeChunk(ReadOnlySpan<byte> bytes, double startSeconds, double lengthSeconds)
    {
        AudioChunk chunk = default;
        fixed (byte* bytesPtr = bytes)
        {
            Call.Check(RadicleNative.AudioDecodeChunk(
                bytes.IsEmpty ? null : bytesPtr, (nuint)bytes.Length, startSeconds, lengthSeconds, &chunk));
        }
        var wav = Call.TakeBytes((byte*)chunk.Wav, chunk.WavSize);
        return new AudioChunkSlice(wav, chunk.StartSeconds, chunk.Seconds, chunk.TotalSeconds,
                                   chunk.EndOfStream != 0, chunk.SampleRate, chunk.Channels);
    }
}

public static class MaterialOps
{
    static MaterialOps() => RadicleLibrary.Register();

    public static unsafe byte[] MaterialFromJson(string json)
    {
        ArgumentNullException.ThrowIfNull(json);
        var utf8 = Encoding.UTF8.GetBytes(json);
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = utf8)
        {
            Call.Check(RadicleNative.MaterialFileFromJson(utf8.Length == 0 ? null : pointer, (nuint)utf8.Length, &handle));
        }
        try
        {
            byte* outBytes = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.MaterialFileWrite(handle, &outBytes, &outSize));
            return Call.TakeBytes(outBytes, outSize);
        }
        finally
        {
            RadicleNative.MaterialFileDestroy(handle);
        }
    }

    public static unsafe string MaterialToJson(ReadOnlySpan<byte> materialBytes)
    {
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = materialBytes)
        {
            Call.Check(RadicleNative.MaterialFileRead(materialBytes.IsEmpty ? null : pointer, (nuint)materialBytes.Length, &handle));
        }
        try
        {
            byte* outUtf8 = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.MaterialFileToJson(handle, &outUtf8, &outSize));
            return Call.TakeText(outUtf8, outSize);
        }
        finally
        {
            RadicleNative.MaterialFileDestroy(handle);
        }
    }

    public static unsafe byte[] MaterialApplyField(ReadOnlySpan<byte> materialBytes, string name, string value)
    {
        ArgumentNullException.ThrowIfNull(name);
        ArgumentNullException.ThrowIfNull(value);
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = materialBytes)
        {
            Call.Check(RadicleNative.MaterialFileRead(materialBytes.IsEmpty ? null : pointer, (nuint)materialBytes.Length, &handle));
        }
        try
        {
            Call.Check(RadicleNative.MaterialFileApplyField(handle, name, value));
            byte* outBytes = null;
            nuint outSize = 0;
            Call.Check(RadicleNative.MaterialFileWrite(handle, &outBytes, &outSize));
            return Call.TakeBytes(outBytes, outSize);
        }
        finally
        {
            RadicleNative.MaterialFileDestroy(handle);
        }
    }
}

public sealed record HkxFileSummary(string? SkeletonName, int SkeletonBoneCount);

public static class HkxFileOps
{
    public static unsafe string StatusName(int status)
    {
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.HkxStatusName(status, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static unsafe HkxFileSummary ReadFile(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("an HKX path is required", nameof(path));
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.HkxReadFile(path, &handle));
        try
        {
            string? skeletonName = null;
            byte* nameBytes = null;
            nuint nameSize = 0;
            var nameStatus = RadicleNative.HkxSkeletonName(handle, &nameBytes, &nameSize);
            if (nameStatus == Status.Ok)
                skeletonName = Call.TakeText(nameBytes, nameSize);
            else if (nameStatus != Status.NotFound)
                Call.Check(nameStatus);

            nuint boneCount = 0;
            var countStatus = RadicleNative.HkxSkeletonBoneCount(handle, &boneCount);
            if (countStatus != Status.Ok && countStatus != Status.NotFound)
                Call.Check(countStatus);

            return new HkxFileSummary(skeletonName, countStatus == Status.Ok ? checked((int)boneCount) : 0);
        }
        finally
        {
            RadicleNative.HkxDestroy(handle);
        }
    }

    public static unsafe string FileSha256(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("an HKX path is required", nameof(path));
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.HkxFileSha256(path, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static unsafe string[] ReadSkeletonBoneNamesFile(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("an HKX skeleton path is required", nameof(path));
        IntPtr* names = null;
        nuint count = 0;
        Call.Check(RadicleNative.HkxSkeletonBoneNamesFile(path, &names, &count));
        return Call.TakeStrings(names, count);
    }
}

public readonly record struct NifVerifyReportText(string Text, int FailedCount);

public sealed record NifFileSummary(
    int NodeCount,
    int ShapeCount,
    int CollisionCount,
    int LightCount,
    IReadOnlyList<string> ShapeNames);

public static class NifFileOps
{
    public static unsafe NifFileSummary ReadFile(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("a NIF path is required", nameof(path));
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.NifReadFile(path, &handle));
        try
        {
            nuint nodeCount = 0;
            nuint shapeCount = 0;
            nuint collisionCount = 0;
            nuint lightCount = 0;
            Call.Check(RadicleNative.NifNodeCount(handle, &nodeCount));
            Call.Check(RadicleNative.NifShapeCount(handle, &shapeCount));
            Call.Check(RadicleNative.NifCollisionCount(handle, &collisionCount));
            Call.Check(RadicleNative.NifLightCount(handle, &lightCount));

            var shapeNames = new string[checked((int)shapeCount)];
            for (var index = 0; index < shapeNames.Length; ++index)
            {
                byte* bytes = null;
                nuint size = 0;
                Call.Check(RadicleNative.NifShapeName(handle, (nuint)index, &bytes, &size));
                shapeNames[index] = Call.TakeLatin1(bytes, size);
            }

            return new NifFileSummary(
                checked((int)nodeCount),
                checked((int)shapeCount),
                checked((int)collisionCount),
                checked((int)lightCount),
                shapeNames);
        }
        finally
        {
            RadicleNative.NifDestroy(handle);
        }
    }

    public static unsafe string FileSha256(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("a NIF path is required", nameof(path));
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifFileSha256(path, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static unsafe NifVerifyReportText VerifyFileText(string path)
    {
        if (string.IsNullOrEmpty(path)) throw new ArgumentException("a NIF path is required", nameof(path));
        byte* bytes = null;
        nuint size = 0;
        nuint failedCount = 0;
        Call.Check(RadicleNative.NifVerifyFileText(path, &bytes, &size, &failedCount));
        return new NifVerifyReportText(Call.TakeText(bytes, size), checked((int)failedCount));
    }

    public static unsafe byte[] ImportObjFile(string objPath, string? material = null, bool fromBlender = false)
    {
        if (string.IsNullOrEmpty(objPath)) throw new ArgumentException("an OBJ path is required", nameof(objPath));
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.NifImportObjFile(objPath, material, fromBlender ? 1 : 0, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }
}

public sealed record ArmorRaces(IReadOnlyList<FormKey> Races, FormKey? DefaultRace);

public static class PluginCoreOps
{
    public static unsafe PluginFile CreateEmpty(string filename)
    {
        ArgumentException.ThrowIfNullOrEmpty(filename);
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.PluginMakeEmpty(filename, &handle));
        return PluginFile.FromHandle(handle);
    }

    public static unsafe IReadOnlyList<string> CollectCollisionLayers(PluginFile plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = plugin.Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.PluginCollectCollisionLayers(use.Pointer, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public static unsafe int CountChangedSubrecords(PluginFile? previous, PluginFile? current, FormKey record)
    {
        using var prevUse = previous?.Use();
        using var currUse = current?.Use();
        using var strings = new NativeStrings();
        nuint count = 0;
        Call.Check(RadicleNative.RecordChangedSubrecordCount(
            prevUse?.Pointer ?? IntPtr.Zero,
            currUse?.Pointer ?? IntPtr.Zero,
            strings.Key(record),
            &count));
        return checked((int)count);
    }

    public static unsafe ArmorRaces DecodeArmorRaces(RadicleEnvironment env, Record armor)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use(armor);
        Native.ArmorRaces* races = null;
        Call.Check(RadicleNative.ArmorRacesDecode(use.Pointer, armor.Handle, &races));
        try
        {
            var list = Call.Copy<Native.FormKey>(races->Races, races->RaceCount)
                .Select(k => FormKey.FromNative(k)!.Value).ToArray();
            var defaultRace = races->HasDefaultRace == 0 ? (FormKey?)null : FormKey.FromNative(races->DefaultRace);
            return new ArmorRaces(list, defaultRace);
        }
        finally
        {
            RadicleNative.ArmorRacesFree(races);
        }
    }
}
