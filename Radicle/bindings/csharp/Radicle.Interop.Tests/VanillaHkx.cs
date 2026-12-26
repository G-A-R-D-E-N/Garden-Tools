using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using Radicle.Interop;
using Xunit;

namespace Radicle.Interop.Tests;

internal static class VanillaHkx
{
    public const string Animations = "Fallout4 - Animations.ba2";
    public const string FarHarbor = "DLCCoast - Main.ba2";

    // Must match Radicle/testdata/hkx/vanilla/manifest.json, which the isolated managed-test copy cannot read.
    private static readonly Dictionary<string, string> Sha256 = new()
    {
        ["Meshes/Actors/Character/Behaviors/Locomotion_8wayBlend.hkx"] = "f762e6ed9728b05a2c80f23400e30b98e6faa20d5e8e487c93ff7ac1d5f4c639",
        ["Meshes/Actors/Character/Behaviors/RaiderRootBehavior.hkx"] = "0f0a5a5bddddea06a761c9d1a9199e50feb4fbdd0aea916f1f28ae02da6d412f",
        ["Meshes/Actors/Character/Behaviors/WeaponBehavior.hkx"] = "d283e6eaf612e555e23c959f7226ae9447ca93e1989e7e81aef297e31d2b3d16",
        ["Meshes/Actors/Character/CharacterAssets/skeleton.hkx"] = "c6f795a7615cfa6d9d1e3a70b886306d96d5bbfb9c5eda778e84f1424edd7ea5",
        ["Meshes/Actors/DLC03/RadChicken/Behaviors/CritterRootBehavior.hkx"] = "f1310189c26dce42f9d7d1a7fb2a7edd76fd6eb31f2e7d0086af0d5fbf11e8db",
        ["Meshes/Actors/RadRoach/Characters/RadRoachCharacter.hkx"] = "a60109bedb89c144f3a0ec396e2d322aad0dd5955be4e3986f43e39573c4a131",
        ["Meshes/Actors/Turret/Animations/Mounted/Idle_WeapReady.hkx"] = "98e20932d474a8689c864c59970c91811427395e91e73a61891e17bc74241aa6",
        ["Meshes/Actors/Turret/CharacterAssets/TurretMountedSkeleton.hkx"] = "8d17907a554ebcdfc04b9e276c2f3d2b7191460fb7a644366c10ba32d6f437e7",
    };

    // Call only from a test gated by DataFileFact on the same archive.
    public static string Extract(TempDirectory temp, string archive, string entry)
    {
        var dataDir = Environment.GetEnvironmentVariable("FO4_DATA_DIR")
            ?? throw new InvalidOperationException("FO4_DATA_DIR is not set");
        var output = Path.Combine(temp.Path, Path.GetFileName(entry));
        ArchiveOps.ExtractFile(Path.Combine(dataDir, archive), entry, output);
        Assert.Equal(Sha256[entry], Convert.ToHexStringLower(SHA256.HashData(File.ReadAllBytes(output))));
        return output;
    }

    public static byte[] Actor(string underActors, string archive = Animations)
    {
        using var temp = new TempDirectory();
        return File.ReadAllBytes(Extract(temp, archive, "Meshes/Actors/" + underActors));
    }
}
