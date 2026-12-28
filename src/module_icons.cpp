#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "module_icons.hpp"
#include "connection_spots.hpp"
#include "identifier.hpp"
#include "local_input.hpp"
#include <algorithm>
#include <d3d11.h>
#include <map>
#include <set>
#include <tesmio_api.h>
#include <tuple>
#include <vanilla_ui_extender_api.h>
#include <vector>
#include <wincodec.h>
#include <wrl/client.h>

namespace mbf::native::icons {
namespace {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
struct Image {
    UINT width{}, height{};
    int handle{};
    std::vector<BYTE> rgba;
    ComPtr<ID3D11ShaderResourceView> texture;
    void fit(Bounds& box) const {
        const float k =
            std::min(box.width / static_cast<float>(width), box.height / static_cast<float>(height));
        const float w = k * static_cast<float>(width), h = k * static_cast<float>(height);
        box = {box.x + (box.width - w) / 2, box.y + (box.height - h) / 2, w, h};
    }
};
// Immutable after startup, except for the views used by the overlay thread.
std::map<std::string, Image, std::less<>> images;
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() {
        if (SUCCEEDED(result))
            CoUninitialize();
    }
};

bool decode(IWICImagingFactory& factory, const fs::path& file, Image& image) {
    auto bytes = local::read_input(local::local_path(file));
    if (bytes.size() < 8 || bytes.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0)
        return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory.CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()),
                                            static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory.CreateDecoder(GUID_ContainerFormatPng, nullptr, &decoder)) ||
        FAILED(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&image.width, &image.height)) ||
        !image.width || !image.height || image.width > 1024 || image.height > 1024)
        return false;
    // Keep at most 128 x 128 RGBA pixels per overlay icon. The native canvas uses the original.
    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* source = frame.Get();
    const auto longest = std::max(image.width, image.height);
    if (longest > 128) {
        image.width = std::max(1u, (image.width * 128 + longest / 2) / longest);
        image.height = std::max(1u, (image.height * 128 + longest / 2) / longest);
        if (FAILED(factory.CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source, image.width, image.height, WICBitmapInterpolationModeFant)))
            return false;
        source = scaler.Get();
    }
    const auto stride = image.width * 4;
    image.rgba.resize(static_cast<size_t>(stride) * image.height);
    if (FAILED(factory.CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr,
                                     0, WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->CopyPixels(nullptr, stride, stride * image.height, image.rgba.data())))
        return false;
    for (size_t i = 3; i < image.rgba.size(); i += 4)
        if (image.rgba[i])
            return true;
    return false;
}

// Use the same item order as Vanilla UI Extender. Numeric folders come first.
auto order(const fs::path& path) {
    const auto leaf = path.filename().wstring();
    const bool number = leaf.find_first_not_of(L"0123456789") == leaf.npos;
    const auto first = number ? leaf.find_first_not_of(L'0') : 0;
    const auto value = first == leaf.npos ? std::wstring{} : leaf.substr(first);
    return std::tuple{!number, number ? value.size() : size_t{}, value, leaf};
}
bool directory(const fs::path& folder) {
    const auto flags = GetFileAttributesW(folder.c_str());
    return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
           !(flags & FILE_ATTRIBUTE_REPARSE_POINT);
}
std::vector<fs::path> entries(const fs::path& folder, bool directories) {
    std::vector<fs::path> paths;
    if (!directory(folder))
        return paths;
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        const auto attributes = GetFileAttributesW(it->path().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == directories)
            paths.push_back(it->path());
    }
    if (directories)
        std::ranges::sort(paths, {}, order);
    else
        std::ranges::sort(paths);
    return paths;
}
std::string lower(const fs::path& path) {
    auto name = local::utf8(path);
    for (auto& c : name)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return name;
}
std::string module_id(const fs::path& file, bool connection) {
    if (lower(file.extension()) != ".png")
        return {};
    const auto stem = lower(file.stem());
    if (!connection) {
        const auto id = lower(file.parent_path().filename()) + ":" + stem;
        return identifier(id.c_str()) == id ? id : std::string{};
    }
    for (const auto& type : transformer::types)
        if (stem == lower(type.name))
            return type.id;
    return {};
}
} // namespace

void load(std::span<const fs::path> roots, RegisterTexture registerTexture, const TsmHost* host,
          const fs::path& pointer) {
    images.clear();
    Apartment com;
    ComPtr<IWICImagingFactory> factory;
    if ((FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory)))) {
        if (host)
            host->log("ModularFramework PNG decoder unavailable. Using pixel icons.");
        return;
    }
    const auto read = [&](const fs::path& file, Image& image) {
        try {
            return decode(*factory.Get(), file, image);
        } catch (const std::exception&) {
            return false;
        }
    };
    // The native renderer always opens the first matching path, even if its PNG is invalid.
    std::set<std::string> seen;
    const auto scan = [&](const fs::path& folder, const fs::path& media, bool connection) {
        for (const auto& file : entries(folder, false)) {
            const auto id = module_id(file, connection);
            const auto path = lower(file.lexically_relative(media));
            if (id.empty() || path.size() > 127 || path.find("..") != path.npos || !seen.insert(id).second)
                continue;
            Image image;
            if (!read(file, image)) {
                if (host)
                    host->log("ModularFramework cannot read %s. Using pixel icon.", path.c_str());
                continue;
            }
            if (registerTexture)
                image.handle = registerTexture(path.c_str());
            if (!image.handle && host)
                host->log("ModularFramework native icon unavailable for %s. Using pixel icon in grid.",
                          id.c_str());
            images.emplace(id, std::move(image));
            if (images.size() >= 256)
                return;
        }
    };
    for (const auto& root : roots) {
        const auto drive = GetDriveTypeW(root.root_path().c_str());
        if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK)
            continue;
        for (const auto& item : entries(root, true)) {
            const auto media = item / "media_soviet";
            const auto base = media / "gui" / "mbf";
            if (images.size() >= 256)
                break;
            if (!directory(media) || !directory(media / "gui") || !directory(base))
                continue;
            scan(base / "connections", media, true);
            for (const auto& folder : entries(base / "modules", true)) {
                if (images.size() >= 256)
                    break;
                scan(folder, media, false);
            }
        }
    }
    if (host)
        host->log("ModularFramework loaded %zu module PNG icons", images.size());
    // The private overlay uses the installed game pointer. It needs no extender texture slot.
    if (!pointer.empty()) {
        Image image;
        if (read(pointer, image))
            images.emplace(pointerId, std::move(image));
        else if (host)
            host->log("ModularFramework cannot read the game pointer. Using the window pointer.");
    }
}
void start(const TsmHost& host, RegisterTexture registerTexture) noexcept {
    try {
        auto roots = local::item_roots();
        // The extender checks subscribed icons before development icons.
        std::swap(roots[0], roots[1]);
        const auto game = roots[1].parent_path().parent_path();
        wchar_t setting[MAX_PATH]{};
        if (GetPrivateProfileStringW(L"tesmioloader", L"workshop_path", L"", setting, MAX_PATH,
                                     (game / "tesmioloader" / "tesmioloader.ini").c_str()))
            roots[0] = (game / setting).lexically_normal();
        load(roots, registerTexture, &host, game / "media_soviet/editor/cursor.png");
    } catch (...) {
        host.log("ModularFramework module icon scan failed. Using pixel icons for missing images.");
    }
}
void upload(ID3D11Device* device) noexcept {
    for (auto& [id, image] : images) {
        image.texture.Reset();
        if (!device)
            continue;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = image.width;
        desc.Height = image.height;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const D3D11_SUBRESOURCE_DATA data{image.rgba.data(), image.width * 4, 0};
        ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)))
            device->CreateShaderResourceView(texture.Get(), nullptr, &image.texture);
    }
}
ID3D11ShaderResourceView* view(std::string_view id, Bounds& box) {
    const auto it = images.find(id);
    if (it == images.end() || !it->second.texture)
        return nullptr;
    it->second.fit(box);
    return it->second.texture.Get();
}
bool draw(const TsmCanvas* canvas, std::string_view id, Bounds box) {
    if (!canvas || canvas->structSize < offsetof(TsmCanvas, image) + sizeof(canvas->image) || !canvas->image)
        return false;
    const auto it = images.find(id);
    if (it == images.end() || it->second.handle <= 0)
        return false;
    it->second.fit(box);
    canvas->image(canvas, it->second.handle, box.x, box.y, box.width, box.height, 0xffffffff);
    return true;
}
} // namespace mbf::native::icons
