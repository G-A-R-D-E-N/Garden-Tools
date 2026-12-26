using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public sealed class NativeArtifactFactAttribute : FactAttribute
{
    public NativeArtifactFactAttribute(string variable)
    {
        if (string.IsNullOrEmpty(Environment.GetEnvironmentVariable(variable)))
        {
            Skip = $"{variable} is not set; build the radicle_abi_* targets and run via ctest radicle_csharp_bindings or tools/run_managed_tests.py --build-dir <build>";
        }
    }
}

public class AbiGuardTests
{
    private const string MismatchType = "Radicle.Interop.RadicleAbiMismatchException: ";

    private static string Env(string variable)
    {
        var value = Environment.GetEnvironmentVariable(variable);
        Assert.False(string.IsNullOrEmpty(value), $"set {variable}");
        return value!;
    }

    private static string SystemLibrary() => OperatingSystem.IsWindows() ? "kernel32.dll" : "libc.so.6";

    private static string FirstCallThroughAFreshCopyOfTheBindings(string library)
    {
        var context = new AssemblyLoadContext("abi-guard", isCollectible: true);
        try
        {
            var bindings = context.LoadFromAssemblyPath(typeof(RadicleNative).Assembly.Location);
            bindings.GetType("Radicle.Interop.RadicleLibrary")!.GetMethod("SetPath")!.Invoke(null, new object[] { library });
            return bindings.GetType("Radicle.Interop.Native.RadicleNative")!.GetMethod("AbiMinor")!.Invoke(null, null)!.ToString()!;
        }
        catch (TargetInvocationException e) when (e.InnerException is { } inner)
        {
            return inner.GetType().FullName + ": " + inner.Message;
        }
        finally
        {
            context.Unload();
        }
    }

    [NativeArtifactFact("RADICLE_NATIVE_PATH")]
    public void TheFirstCallThroughMatchingBindingsSucceeds()
    {
        Assert.Equal(RadicleNative.CompiledAbiMinor.ToString(), FirstCallThroughAFreshCopyOfTheBindings(Env("RADICLE_NATIVE_PATH")));
    }

    // Constraint: detects the managed ABI accessors drifting from the generated constant or loading below it.
    [NativeArtifactFact("RADICLE_NATIVE_PATH")]
    public void TheManagedAbiAccessorsReportTheCompiledAndLoadedVersions()
    {
        Assert.Equal(RadicleNative.CompiledAbiMajor * 100000u + RadicleNative.CompiledAbiMinor, RadicleLibrary.AbiVersion);
        Assert.True(RadicleLibrary.LoadedAbiVersion >= RadicleLibrary.AbiVersion);
        Assert.Equal(RadicleLibrary.AbiVersion / 100000u, RadicleLibrary.LoadedAbiVersion / 100000u);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB")]
    public void TheFirstCallIntoALibraryWithAnotherAbiIsRejected()
    {
        var stub = Env("RADICLE_ABI_STUB");
        var result = FirstCallThroughAFreshCopyOfTheBindings(stub);
        Assert.StartsWith(MismatchType, result);
        Assert.Contains($"reports Radicle ABI {RadicleNative.CompiledAbiMajor + 1}.{RadicleNative.CompiledAbiMinor}", result);
        Assert.Contains($"generated for ABI {RadicleNative.CompiledAbiMajor}.{RadicleNative.CompiledAbiMinor}", result);
        Assert.Contains(stub, result);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB_NEWER_MINOR")]
    public void ALibraryWithTheSameMajorAndAHigherMinorIsAccepted()
    {
        var result = FirstCallThroughAFreshCopyOfTheBindings(Env("RADICLE_ABI_STUB_NEWER_MINOR"));
        Assert.Equal((RadicleNative.CompiledAbiMinor + 1).ToString(), result);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB_OLDER_MINOR")]
    public void ALibraryWithTheSameMajorAndALowerMinorIsRejected()
    {
        var result = FirstCallThroughAFreshCopyOfTheBindings(Env("RADICLE_ABI_STUB_OLDER_MINOR"));
        Assert.StartsWith(MismatchType, result);
        Assert.Contains($"reports Radicle ABI {RadicleNative.CompiledAbiMajor}.{RadicleNative.CompiledAbiMinor - 1}", result);
        Assert.Contains($"generated for ABI {RadicleNative.CompiledAbiMajor}.{RadicleNative.CompiledAbiMinor}", result);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB_V1")]
    public void ALibraryFromBeforeTheMaterialSwapExportsIsRejected()
    {
        var stub = Env("RADICLE_ABI_STUB_V1");
        var result = FirstCallThroughAFreshCopyOfTheBindings(stub);
        Assert.StartsWith(MismatchType, result);
        Assert.Contains("reports Radicle ABI 0.1,", result);
        Assert.Contains($"generated for ABI {RadicleNative.CompiledAbiMajor}.{RadicleNative.CompiledAbiMinor}", result);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB_LEGACY")]
    public void ALibraryWithOnlyTheLegacyIntegerVersionIsRejected()
    {
        var result = FirstCallThroughAFreshCopyOfTheBindings(Env("RADICLE_ABI_STUB_LEGACY"));
        Assert.StartsWith(MismatchType, result);
        Assert.Contains("reports legacy Radicle ABI 516, which predates MAJOR.MINOR", result);
    }

    [NativeArtifactFact("RADICLE_ABI_STUB")]
    public void ARejectedLibraryIsUnloaded()
    {
        var stub = Env("RADICLE_ABI_STUB");
        var copy = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N") + Path.GetExtension(stub));
        File.Copy(stub, copy);
        try
        {
            Assert.StartsWith(MismatchType, FirstCallThroughAFreshCopyOfTheBindings(copy));
            File.Delete(copy);
            Assert.False(File.Exists(copy));
        }
        finally
        {
            try { File.Delete(copy); } catch (IOException) { }
        }
    }

    [Fact]
    public void TheFirstCallIntoALibraryThatIsNotRadicleIsRejected()
    {
        var result = FirstCallThroughAFreshCopyOfTheBindings(SystemLibrary());
        Assert.StartsWith(MismatchType, result);
        Assert.Contains("not a Radicle library", result);
    }
}

/* source:Radicle/bindings/csharp/tests/abi_layout_probe.cpp; managed layouts must match its output. */
public class AbiLayoutTests
{
    [NativeArtifactFact("RADICLE_ABI_PROBE")]
    public void EveryStructMatchesTheCLayout()
    {
        var probe = Environment.GetEnvironmentVariable("RADICLE_ABI_PROBE");
        Assert.False(string.IsNullOrEmpty(probe), "set RADICLE_ABI_PROBE to the abi_layout_probe executable");
        var start = new ProcessStartInfo(probe!) { RedirectStandardOutput = true };
        using var process = Process.Start(start)!;
        var lines = process.StandardOutput.ReadToEnd().Split('\n', StringSplitOptions.RemoveEmptyEntries);
        process.WaitForExit();
        Assert.Equal(0, process.ExitCode);

        var assembly = typeof(RadicleNative).Assembly;
        var checkedTypes = 0;
        foreach (var line in lines)
        {
            var parts = line.Split(' ');
            var expected = long.Parse(parts[1]);
            var name = parts[0].Split('.');
            var type = assembly.GetType("Radicle.Interop.Native." + name[0], throwOnError: true)!;
            if (name.Length == 1)
            {
                Assert.True(expected == Marshal.SizeOf(type), $"sizeof {name[0]}: C {expected}, C# {Marshal.SizeOf(type)}");
                ++checkedTypes;
            }
            else
            {
                var actual = (long)Marshal.OffsetOf(type, name[1]);
                Assert.True(expected == actual, $"offsetof {parts[0]}: C {expected}, C# {actual}");
            }
        }
        var structs = assembly.GetTypes().Count(t => t.Namespace == "Radicle.Interop.Native" && t.IsValueType && !t.IsEnum &&
                                                     !t.IsNested);
        Assert.Equal(structs, checkedTypes);
    }
}

public class OwnershipTests : IClassFixture<WorldFixture>
{
    private readonly WorldFixture _world;

    public OwnershipTests(WorldFixture world) => _world = world;

    private static FormKey M(uint id) => new("Master.esm", id);

    [Fact]
    public void ARecordFromAnotherLiveEnvironmentIsAnArgumentError()
    {
        using var owner = RadicleEnvironment.Load(new[] { _world.Master });
        using var other = RadicleEnvironment.Load(new[] { _world.Master });
        using var plugin = PluginFile.Create("Foreign.esp");
        var record = owner.Winner(M(0x803))!.Value;

        Assert.Throws<ArgumentException>(() => other.Info(record));
        Assert.Throws<ArgumentException>(() => other.Container(record));
        Assert.Throws<ArgumentException>(() => plugin.CopyPlacedOverride(other, record));
        Assert.Throws<ArgumentException>(() => plugin.CopyPlacedNew(other, record));
        Assert.Equal(M(0x803), owner.Info(record).FormKey);
    }

    [Fact]
    public void ARecordAfterItsEnvironmentIsDisposedIsAnObjectDisposedError()
    {
        var env = RadicleEnvironment.Load(new[] { _world.Master });
        var record = env.Winner(M(0x803))!.Value;
        env.Dispose();

        Assert.Throws<ObjectDisposedException>(() => env.Info(record));
        Assert.Throws<ObjectDisposedException>(() => env.Container(record));
    }

    [Fact]
    public void DefaultRecordIsRejected()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });

        Assert.Throws<ArgumentException>(() => env.Info(default));
        Assert.Throws<ArgumentException>(() => env.Container(default));
    }

    [Fact]
    public void DisposeDefersTheNativeFreeUntilAnInFlightCallReturns()
    {
        var env = RadicleEnvironment.Load(new[] { _world.Master });
        AssertDisposeDefersNativeFree(env, () => _ = env.Plugins);
    }

    [Fact]
    public void PexDisposeDefersTheNativeFreeUntilAnInFlightCallReturns()
    {
        var pex = PexFile.FromBytes(PexModelTests.SyntheticPex());
        AssertDisposeDefersNativeFree(pex, () => pex.ToBytes());
    }

    [Fact]
    public void Ba2ArchiveDisposeDefersTheNativeFreeUntilAnInFlightCallReturns()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("Base - Main.ba2", Ba2Writer.General(("Meshes\\A.nif", Encoding.ASCII.GetBytes("a"))));
        var archive = Ba2Archive.Open(path);
        AssertDisposeDefersNativeFree(archive, () => _ = archive.Count);
    }

    [Fact]
    public void AssetResolverDisposeDefersTheNativeFreeUntilAnInFlightCallReturns()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(("Meshes\\A.nif", Encoding.ASCII.GetBytes("a"))));
        var assets = AssetResolver.Open(null, new[] { archive });
        AssertDisposeDefersNativeFree(assets, () => _ = assets.ArchiveCount);
    }

    [Fact]
    public void StringTablesDisposeDefersTheNativeFreeUntilAnInFlightCallReturns()
    {
        using var temp = new TempDirectory();
        var plugin = temp.Write("Data/Base.esm", Build(0x81, Array.Empty<string>(),
            Top("WRLD", new Rec("WRLD", 0x800, new[] { ("FULL", U32(0x10)) }))));
        temp.Write("Data/Strings/Base_en.STRINGS", StringsWriter.Table((0x10, "World")));
        var env = RadicleEnvironment.Load(new[] { plugin });
        var strings = StringTables.Load(env, System.IO.Path.Combine(temp.Path, "Data", "Strings"));
        var record = env.Winner(new FormKey("Base.esm", 0x800))!.Value;
        AssertDisposeDefersNativeFree(strings, () => strings.ResolveName(record));
    }

    private static void AssertDisposeDefersNativeFree(IDisposable owner, Action useAfterDispose)
    {
        var handle = (SafeHandle)owner.GetType()
            .GetFields(BindingFlags.Instance | BindingFlags.NonPublic)
            .Single(f => typeof(SafeHandle).IsAssignableFrom(f.FieldType))
            .GetValue(owner)!;
        var added = false;
        handle.DangerousAddRef(ref added);

        owner.Dispose();

        Assert.True(added);
        Assert.False(handle.IsClosed);
        handle.DangerousRelease();
        Assert.True(handle.IsClosed);
        Assert.Throws<ObjectDisposedException>(useAfterDispose);
    }

    [Fact]
    public void DisposeIsIdempotentAndLaterCallsThrow()
    {
        var env = RadicleEnvironment.Load(new[] { _world.Master });
        var record = env.Winner(M(0x803))!.Value;
        env.Dispose();
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => env.Info(record));

        var plugin = PluginFile.Create("Twice.esp");
        plugin.Dispose();
        plugin.Dispose();
        Assert.Throws<ObjectDisposedException>(() => plugin.ToBytes());
    }

    [Fact]
    public void NegativeActivateParentIndexIsAnArgumentOutOfRangeError()
    {
        using var plugin = PluginFile.Create("Delay.esp");
        Assert.Throws<ArgumentOutOfRangeException>(() => plugin.SetActivateParentDelay(M(0x803), -1, 4.0f));
    }

    [Fact]
    public void EmbeddedNulIsRejectedAndLeavesThePluginUnchanged()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });
        using var plugin = PluginFile.Create("Nul.esp");
        Assert.Equal(PlacedCopyStatus.Inserted, plugin.CopyPlacedOverride(env, env.Winner(M(0x803))!.Value));
        var before = plugin.ToBytes();

        Assert.Throws<ArgumentException>(() => plugin.SetEditorId(M(0x803), "a\0b"));
        Assert.Throws<ArgumentException>(() => plugin.SetComments(M(0x803), "a\0b"));
        Assert.Throws<ArgumentException>(() => plugin.SetScalar(M(0x803), "REFR\\HealthPercent", "a\0b"));
        Assert.Equal(before, plugin.ToBytes());
    }
}

public class LifetimeTests
{
    [Fact]
    public void ABorrowedArchiveFailsOnceItsResolverIsDisposed()
    {
        using var temp = new TempDirectory();
        var archive = temp.Write("Data/Base - Main.ba2", Ba2Writer.General(("Meshes\\A.nif", Encoding.ASCII.GetBytes("a"))));
        var assets = AssetResolver.Open(null, new[] { archive });
        var borrowed = assets.Archive(0);
        Assert.Equal(1, borrowed.Count);
        assets.Dispose();
        Assert.Throws<ObjectDisposedException>(() => borrowed.Count);
    }

    [Fact]
    public void StringTablesFailOnceTheirEnvironmentIsDisposed()
    {
        using var temp = new TempDirectory();
        var plugin = temp.Write("Data/Base.esm", Build(0x81, Array.Empty<string>(),
            Top("WRLD", new Rec("WRLD", 0x800, new[] { ("FULL", U32(0x10)) }))));
        temp.Write("Data/Strings/Base_en.STRINGS", StringsWriter.Table((0x10, "World")));
        var env = RadicleEnvironment.Load(new[] { plugin });
        using var strings = StringTables.Load(env, System.IO.Path.Combine(temp.Path, "Data", "Strings"));
        var record = env.Winner(new FormKey("Base.esm", 0x800))!.Value;
        Assert.NotNull(strings.ResolveName(record));
        env.Dispose();
        Assert.Throws<ObjectDisposedException>(() => strings.ResolveName(record));
    }

    [Fact]
    public void TheLibraryPathCannotChangeOnceTheLibraryIsLoaded()
    {
        RadicleNative.AbiVersion();
        Assert.Throws<InvalidOperationException>(() => RadicleLibrary.SetPath("another-radicle-library"));
    }
}

public sealed class SpanApiTests : IClassFixture<WorldFixture>
{
    private readonly WorldFixture _world;

    public SpanApiTests(WorldFixture world) => _world = world;

    [Fact]
    public void WinnersAndResolveWinnersMatchSingleWinnerLookups()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master, _world.Patch });
        var idArray = new uint[] { 0x803u, 0x810u, 0x9999u, 0x805u };
        ReadOnlySpan<uint> ids = idArray;

        var batch = env.Winners("Master.esm", ids);
        Assert.Equal(4, batch.Length);
        Assert.NotNull(batch[0]);
        Assert.Equal(1, env.Info(batch[0]!.Value).PluginIndex);
        Assert.NotNull(batch[1]);
        Assert.Equal("STAT", env.Info(batch[1]!.Value).Signature);
        Assert.Null(batch[2]);
        Assert.NotNull(batch[3]);
        Assert.Equal("LAND", env.Info(batch[3]!.Value).Signature);

        var dest = new Record?[4];
        var found = env.ResolveWinners("Master.esm", ids, dest);
        Assert.Equal(3, found);
        Assert.Equal(batch, dest);
        Assert.Equal(0, env.ResolveWinners("Master.esm", ReadOnlySpan<uint>.Empty, dest));
        Assert.Throws<ArgumentException>(() => env.ResolveWinners("Master.esm", idArray, new Record?[2]));
        Assert.Throws<ArgumentNullException>(() => env.Winners(null!, idArray));
    }

    [Fact]
    public void LandMutationsAcceptReadOnlySpanBuffers()
    {
        using var temp = new TempDirectory();
        var landRecord = new Rec("LAND", 0x805, new[]
        {
            ("DATA", U32(1)),
            ("VNML", new byte[1089 * 3]),
            ("VHGT", F32(0).Concat(new byte[1089 + 3]).ToArray()),
            ("VCLR", new byte[1089 * 3]),
            ("BTXT", U32(0x810).Concat(new byte[] { 0, 0, 0xFF, 0xFF }).ToArray()),
        });
        var ltex = new Rec("LTEX", 0x810, new[] { ("EDID", Z("SpanTexture")) });
        var path = temp.Write("Land.esp", Build(0, Array.Empty<string>(), Top("LTEX", ltex), Top("LAND", landRecord)));
        using var plugin = PluginFile.Read(path);
        var land = new Radicle.Interop.FormKey("Land.esp", 0x805);
        var texture = new Radicle.Interop.FormKey("Land.esp", 0x810);

        var heights = new float[1089];
        heights[5] = 16.0f;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandHeights(land, heights.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandHeights(land, heights.AsSpan()));
        Assert.Equal(LandMutationStatus.SizeMismatch, plugin.SetLandHeights(land, heights.AsSpan(0, 1088)));

        var normals = new byte[1089 * 3];
        normals[2] = 127;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandNormals(land, normals.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandNormals(land, normals.AsSpan()));

        var colors = new byte[1089 * 3];
        colors[0] = 200;
        Assert.Equal(LandMutationStatus.Updated, plugin.SetLandVertexColors(land, colors.AsSpan()));
        Assert.Equal(LandMutationStatus.Unchanged, plugin.SetLandVertexColors(land, colors.AsSpan()));

        var alpha = new float[289];
        alpha[17 * 2 + 5] = 1.0f;
        var layer = plugin.AddLandAlphaLayer(land, 1, texture, 3, alpha.AsSpan());
        Assert.Equal(LandMutationStatus.Updated, layer.Status);
    }

    [Fact]
    public void SetWeatherFogAcceptsReadOnlySpan()
    {
        using var temp = new TempDirectory();
        var wthr = new Rec("WTHR", 0x801, new[]
        {
            ("EDID", Z("SpanWeather")),
            ("NAM0", new byte[608]),
            ("FNAM", new byte[72]),
            ("DATA", new byte[20]),
        });
        var path = temp.Write("Weather.esp", Build(0, Array.Empty<string>(), Top("WTHR", wthr)));
        using var plugin = PluginFile.Read(path);

        Span<float> fog = stackalloc float[18];
        for (var i = 0; i < fog.Length; ++i) fog[i] = (i + 1) * 0.5f;
        var key = new Radicle.Interop.FormKey("Weather.esp", 0x801);
        Assert.True(plugin.SetWeatherFog(key, (ReadOnlySpan<float>)fog));
        Assert.True(plugin.SetWeatherFog(key, fog.ToArray()));
        plugin.Write(path);

        using var env = RadicleEnvironment.Load(new[] { path });
        Assert.Equal(fog.ToArray(), env.Weather(env.Winner(key)!.Value).FogDistances);
    }

    [Fact]
    public void NativeArrayByteCountRejectsOverflowBeforeAllocation()
    {
        Assert.Equal(16, NativeStrings.ArrayByteCount<int>(4));
        Assert.Throws<OverflowException>(() => NativeStrings.ArrayByteCount<int>(int.MaxValue));
    }

    [Fact]
    public void LibraryImportCustomMarshallerRejectsEmbeddedNul()
    {
        using var env = RadicleEnvironment.Load(new[] { _world.Master });
        Assert.Throws<ArgumentException>(() => env.FindPlugin("Master\0.esm"));
    }
}
