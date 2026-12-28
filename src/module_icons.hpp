#pragma once
#include <filesystem>
#include <span>
#include <string_view>

struct TsmCanvas;
struct TsmHost;
struct ID3D11Device;
struct ID3D11ShaderResourceView;

namespace mbf::native::icons {
using RegisterTexture = int (*)(const char*);
// The extender needs the paths at startup, before the game loads UI textures.
void start(const TsmHost& host, RegisterTexture registerTexture) noexcept;
void load(std::span<const std::filesystem::path> roots, RegisterTexture registerTexture, const TsmHost* host,
          const std::filesystem::path& pointer = {});
// This private key cannot be a module ID.
inline constexpr char pointerId[] = "#pointer";
// The renderer owns the device. Refresh the views when it changes.
void upload(ID3D11Device* device) noexcept;
struct Bounds {
    float x, y, width, height;
};
bool draw(const TsmCanvas*, std::string_view id, Bounds box);
ID3D11ShaderResourceView* view(std::string_view id, Bounds& box);
} // namespace mbf::native::icons
