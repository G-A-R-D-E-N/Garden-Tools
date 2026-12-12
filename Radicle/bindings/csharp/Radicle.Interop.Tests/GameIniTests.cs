using System;
using System.IO;
using Xunit;

namespace Radicle.Interop.Tests;

public class GameIniTests
{
    [Fact]
    public void LaterFilesWinAndMissingKeysAreNull()
    {
        var directory = Directory.CreateTempSubdirectory("radicle-ini");
        try
        {
            File.WriteAllText(Path.Combine(directory.FullName, "Fallout4.ini"), "[Display]\niSize W=1280\nfGamma=1.0\n");
            File.WriteAllText(Path.Combine(directory.FullName, "Fallout4Custom.ini"), "[display]\nisize w=2560\n");

            using var settings = GameIni.Load(directory.FullName);

            Assert.Equal("2560", settings.Get("Display", "iSize W"));
            Assert.Equal("1.0", settings.Get("Display", "fGamma"));
            Assert.Null(settings.Get("Display", "iSize H"));
            Assert.Null(settings.Get("Audio", "fGamma"));
        }
        finally { directory.Delete(recursive: true); }
    }

    [Fact]
    public void DisposedSettingsRefuseReads()
    {
        var directory = Directory.CreateTempSubdirectory("radicle-ini");
        try
        {
            var settings = GameIni.Load(directory.FullName);
            settings.Dispose();

            Assert.Throws<ObjectDisposedException>(() => settings.Get("Display", "fGamma"));
        }
        finally { directory.Delete(recursive: true); }
    }
}
