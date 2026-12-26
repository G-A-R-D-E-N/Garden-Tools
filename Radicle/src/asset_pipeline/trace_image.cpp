#include "fo4/asset_pipeline/trace_image.hpp"

#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#endif

namespace fo4::asset_pipeline {
namespace {

bool starts_with(std::span<const std::byte> bytes, std::initializer_list<unsigned> magic) {
  if (bytes.size() < magic.size()) return false;
  std::size_t at = 0;
  for (const auto value : magic) {
    if (std::to_integer<unsigned>(bytes[at++]) != value) return false;
  }
  return true;
}

bool decode_dds(std::span<const std::byte> bytes, swf::RgbaImage& out, std::string& message) {
  const std::span<const std::uint8_t> data{reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
  try {
    const auto info = texture::read_dds(data);
    int mip = 0;
    while (mip + 1 < info.mip_count &&
           static_cast<std::uint32_t>(std::max(info.width >> mip, info.height >> mip)) > swf::kTraceMaxSide) {
      ++mip;
    }
    if (static_cast<std::uint32_t>(std::max(info.width >> mip, info.height >> mip)) > swf::kTraceMaxSide) {
      message = "the DDS has no mip within 2048 pixels a side";
      return false;
    }
    swf::RgbaImage image;
    image.rgba = texture::decode_dds_rgba(data, static_cast<std::uint32_t>(mip), false, image.width, image.height);
    out = std::move(image);
    return true;
  } catch (const std::exception& error) {
    message = std::string("the DDS could not be decoded: ") + error.what();
    return false;
  }
}

#ifdef _WIN32
struct ComScope {
  HRESULT status{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};
  ~ComScope() {
    if (SUCCEEDED(status)) CoUninitialize();
  }
};

bool decode_jpeg(std::span<const std::byte> bytes, swf::RgbaImage& out, std::string& message) {
  using Microsoft::WRL::ComPtr;
  message = "the JPEG could not be decoded";
  if (bytes.size() > 0x7FFFFFFFu) return false;
  // Constraint: declared before the COM pointers so they are released while COM is still initialised.
  const ComScope com;
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
    message = "the Windows imaging component is not available";
    return false;
  }
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  auto* memory = reinterpret_cast<BYTE*>(const_cast<std::byte*>(bytes.data()));
  if (FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(memory, static_cast<DWORD>(bytes.size()))) ||
      FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
      FAILED(decoder->GetFrame(0, &frame))) {
    return false;
  }
  UINT width = 0;
  UINT height = 0;
  if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0) return false;
  if (width > swf::kTraceMaxSide || height > swf::kTraceMaxSide) {
    message = "the image is larger than 2048 pixels a side";
    return false;
  }
  if (FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom))) {
    return false;
  }
  swf::RgbaImage image{width, height, {}};
  image.rgba.resize(std::size_t{width} * height * 4);
  if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(image.rgba.size()), image.rgba.data()))) {
    return false;
  }
  out = std::move(image);
  message.clear();
  return true;
}
#else
bool decode_jpeg(std::span<const std::byte>, swf::RgbaImage&, std::string& message) {
  message = "JPEG input needs Windows";
  return false;
}
#endif

}  // namespace

bool decode_trace_image(std::span<const std::byte> bytes, swf::RgbaImage& out, std::string& message) {
  if (starts_with(bytes, {'D', 'D', 'S', ' '})) return decode_dds(bytes, out, message);
  if (starts_with(bytes, {0xFF, 0xD8, 0xFF})) return decode_jpeg(bytes, out, message);
  if (starts_with(bytes, {0x89, 'P', 'N', 'G'})) return swf::decode_png_rgba(bytes, out, message);
  message = "the file is not a PNG, JPEG or DDS image";
  return false;
}

}  // namespace fo4::asset_pipeline
