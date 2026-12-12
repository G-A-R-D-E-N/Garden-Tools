#include <fo4ide/app/AudioTarget.hpp>
#include <fo4ide/core/Base64.hpp>
#include <fo4ide/core/JsonInt.hpp>

#include <fo4/audio/sound_pcm.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <exception>
#include <functional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {
namespace {

bool boolArgument(const nlohmann::json& args, std::size_t index) {
    return args.is_array() && index < args.size() && args[index].is_boolean() && args[index].get<bool>();
}

int intArgument(const nlohmann::json& args, std::size_t index) {
    return args.is_array() && index < args.size() ? core::jsonInt(args[index]).value_or(0) : 0;
}

nlohmann::json serviceText(Result<std::string> result) {
    if (!result) return "Error: " + result.error().message;
    return std::move(*result);
}

nlohmann::json pathResult(Result<std::filesystem::path> result) {
    if (!result) return std::string{};
    return result->string();
}

constexpr std::uintmax_t kMaxPreviewSourceBytes = 8ull * 1024ull * 1024ull;
constexpr std::size_t kMaxPreviewWavBytes = 12 * 1024 * 1024;

nlohmann::json errorJson(const std::string& message) {
    return nlohmann::json{{"error", message}}.dump();
}

std::filesystem::path uniqueStageDirectory() {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    return std::filesystem::temp_directory_path() /
        ("FO4RE_Audio_" + std::to_string(ticks) + "_" + std::to_string(thread));
}

}

AudioTarget::AudioTarget(audio::AudioService& service, platform::Services& platform)
    : service_(service), platform_(platform) {}

Result<nlohmann::json> AudioTarget::invoke(std::string_view method,
                                            const nlohmann::json& args) {
    if (method == "BrowseForFile") {
        return pathResult(platform_.pickFile({support::stringArgument(args, 0), support::stringArgument(args, 1), {}}));
    }
    if (method == "BrowseForFolder") {
        return pathResult(platform_.pickFolder({support::stringArgument(args, 0), {}, {}}));
    }
    if (method == "BrowseForSave") {
        return pathResult(platform_.pickSavePath({support::stringArgument(args, 0), support::stringArgument(args, 1), {}}));
    }
    if (method == "ConvertToXwm") {
        const auto bitrate = intArgument(args, 2);
        return serviceText(service_.convertToXwm(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            bitrate > 0 ? std::optional<int>(bitrate) : std::nullopt));
    }
    if (method == "ConvertFromXwm") {
        return serviceText(service_.convertFromXwm(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            support::stringArgument(args, 2)));
    }
    if (method == "MakeFuz") {
        return serviceText(service_.makeFuz(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            support::stringArgument(args, 2), boolArgument(args, 3)));
    }
    if (method == "ExtractFuz") {
        return serviceText(service_.extractFuz(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            support::stringArgument(args, 2), boolArgument(args, 3)));
    }
    if (method == "GenerateLip") {
        return serviceText(service_.generateLip(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            support::stringArgument(args, 2)));
    }
    if (method == "OpenFolder") {
        auto opened = platform_.openFolder(support::stringArgument(args, 0));
        return nlohmann::json(opened ? std::string{} : "Error: " + opened.error().message);
    }
    if (method == "PreviewSound") return previewSound(args);
    if (method == "StageDroppedFile") return stageDroppedFile(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown audio RPC method: " + std::string(method)});
}

Result<nlohmann::json> AudioTarget::previewSound(const nlohmann::json& args) const {
    const std::filesystem::path path = support::stringArgument(args, 0);
    try {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) return errorJson("Could not read " + path.string() + ": " + ec.message());
        if (size > kMaxPreviewSourceBytes) return errorJson("The sound file is too large to preview");
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return errorJson("Could not open " + path.string());
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!stream) return errorJson("Could not read " + path.string());
        const auto sound = fo4::audio::decode_sound(bytes);
        const auto wav = fo4::audio::encode_wav(sound);
        if (wav.size() > kMaxPreviewWavBytes) return errorJson("The decoded sound is too long to preview");
        const std::size_t frameBytes = static_cast<std::size_t>(sound.channels) * (sound.bits_per_sample / 8U);
        const double seconds = static_cast<double>(wav.size() - 44U) / static_cast<double>(frameBytes * sound.sample_rate);
        return nlohmann::json(nlohmann::json{
            {"dataUrl", "data:audio/wav;base64," + core::encodeBase64(wav)},
            {"seconds", seconds},
            {"sampleRate", sound.sample_rate},
            {"channels", sound.channels},
            {"badPackets", sound.bad_packets}}.dump());
    } catch (const std::exception& ex) {
        return errorJson(std::string("The sound could not be decoded: ") + ex.what());
    }
}

Result<nlohmann::json> AudioTarget::stageDroppedFile(const nlohmann::json& args) const {
    try {
        auto name = std::filesystem::path(support::stringArgument(args, 0)).filename();
        if (name.empty()) name = "dropped.audio";
        auto decoded = support::decodeBase64(support::stringArgument(args, 1));
        if (!decoded) return nlohmann::json("ERR:" + decoded.error().message);

        const auto directory = uniqueStageDirectory();
        std::filesystem::create_directories(directory);
        const auto path = directory / name;
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) return nlohmann::json("ERR:Could not create staged audio file");
        stream.write(reinterpret_cast<const char*>(decoded->data()), static_cast<std::streamsize>(decoded->size()));
        stream.close();
        if (!stream) return nlohmann::json("ERR:Could not write staged audio file");
        return nlohmann::json(path.string());
    } catch (const std::exception& ex) {
        return nlohmann::json("ERR:" + std::string(ex.what()));
    }
}

}
