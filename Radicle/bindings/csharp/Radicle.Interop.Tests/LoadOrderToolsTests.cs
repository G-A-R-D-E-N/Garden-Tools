using System;
using System.Linq;
using System.Text.Json;
using System.Threading;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public sealed class LoadOrderToolsTests
{
    private static JsonElement Json(string text) => JsonDocument.Parse(text).RootElement.Clone();

    private static string WriteBase(TempDirectory temp) => temp.Write("Base.esm", Build(1, Array.Empty<string>(),
        Top("STAT", new Rec("STAT", 0x810, new[] { ("EDID", Z("Rock")), ("OBND", new byte[12]), ("MODL", Z("Rocks\\Rock01.nif")) }))));

    [Fact]
    public void LoadOrderAndAssetReadsReturnJson()
    {
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.LoadCancellable(new[] { WriteBase(temp) }, CancellationToken.None);
        Assert.Equal(1, Json(env.LoadOrderHealthJson()).GetProperty("Totals").GetProperty("Plugins").GetInt32());
        Assert.False(Json(env.LoadOrderHealthJson(new[] { false })).GetProperty("Plugins")[0].GetProperty("Writable").GetBoolean());
        Assert.Throws<ArgumentException>(() => env.LoadOrderHealthJson(new[] { true, true }));
        var worklist = Json(env.PluginWorklistJson(0, "added", "stat"));
        Assert.Equal(1, worklist.GetProperty("Total").GetInt32());
        Assert.Equal("Rock", worklist.GetProperty("Rows")[0].GetProperty("EditorID").GetString());
        Assert.Equal(1, Json(env.BrowseAssetCategoriesJson()).GetProperty("total").GetInt32());
        Assert.Equal("Rocks", Json(env.BrowseAssetFolderJson()).GetProperty("folders")[0].GetProperty("name").GetString());
        var found = Json(env.SearchAssetsJson(new AssetSearchRequest(Text: "rock", Match: "startsWith", Sort: "name")));
        Assert.Equal(1, found.GetProperty("total").GetInt32());
        var export = Json(env.ExportDialogueJson(0));
        Assert.Equal("Base.esm", export.GetProperty("plugin").GetString());
    }

    [Fact]
    public void CancelledTokenStopsTheLoad()
    {
        using var temp = new TempDirectory();
        var path = WriteBase(temp);
        Assert.Throws<OperationCanceledException>(() =>
            RadicleEnvironment.LoadCancellable(new[] { path }, new CancellationToken(canceled: true)));
    }

    [Fact]
    public void ModGroupsImportStoreDescribeAndPinCrcs()
    {
        var imported = RadicleEnvironment.ImportModGroups("[Mine]\nBase.esm\n", replace: true);
        Assert.Equal(1, imported.Imported);
        using var temp = new TempDirectory();
        using var env = RadicleEnvironment.Load(new[] { WriteBase(temp) });
        var described = Json(env.DescribeModGroupsJson(imported.StoredJson));
        var rows = described.GetProperty("groups").GetRawText();
        Assert.Equal("Mine", Json(RadicleEnvironment.ModGroupsStoredFromRows(rows))[0].GetProperty("name").GetString());
        var pinned = env.UpdateModGroupCrcs(imported.StoredJson, ModGroupCrcMode.Add, "Mine");
        Assert.Equal(1, pinned.Changed);
        Assert.Single(Json(pinned.StoredJson)[0].GetProperty("items")[0].GetProperty("crcs").EnumerateArray());
    }

    [Fact]
    public void PapyrusTextSearchReturnsHitsAndHonoursCancellation()
    {
        using var temp = new TempDirectory();
        temp.Write("A.psc", Z("needle"));
        var hits = Json(PapyrusSourceSearch.FindTextJson(new[] { temp.Path }, "needle"));
        Assert.Equal("A", hits.GetProperty("Hits")[0].GetProperty("Script").GetString());
        var cancelled = Json(PapyrusSourceSearch.FindTextJson(new[] { temp.Path }, "needle", 0, new CancellationToken(canceled: true)));
        Assert.True(cancelled.GetProperty("Cancelled").GetBoolean());
    }

    [Fact]
    public void SceneMovesBulkTopicAndDialogueImportEditThePlugin()
    {
        using var temp = new TempDirectory();
        var phase = new[] { ("HNAM", Array.Empty<byte>()), ("NAM0", Z("first")), ("NEXT", Array.Empty<byte>()),
            ("NEXT", Array.Empty<byte>()), ("HNAM", Array.Empty<byte>()) };
        var path = temp.Write("Dialogue.esm", Build(1, Array.Empty<string>(),
            Top("QUST", new Rec("QUST", 0x810, new[] { ("EDID", Z("Quest")) })),
            Top("SCEN", new Rec("SCEN", 0x800, phase.Concat(phase).ToArray()))));
        using var plugin = PluginFile.Read(path);
        var scene = new FormKey("Dialogue.esm", 0x800);
        Assert.True(plugin.MoveScenePhase(scene, 0, 1));
        Assert.False(plugin.MoveSceneAction(new FormKey("Dialogue.esm", 0x8FF), 0, 1));
        var created = Json(plugin.CreateDialogueTopicBulkJson(new FormKey("Dialogue.esm", 0x810),
            new DialogueTopicDraft("Topic", "Topic", 50), new[] { "Hello there." }));
        Assert.Equal(1, created.GetProperty("infos").GetArrayLength());
        var report = Json(plugin.ImportDialogueJson("not an export", apply: true));
        Assert.NotEqual(0, report.GetProperty("errors").GetArrayLength());
        Assert.False(report.GetProperty("staged").GetBoolean());
    }
}
