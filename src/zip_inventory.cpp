#include "zip_inventory.hpp"
#include "snapshot_files.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <miniz/miniz.h>
#include <share.h>
#include <windows.h>

#include <wincrypt.h>

namespace mbf::save {
namespace {
namespace fs = std::filesystem;
constexpr auto inventoryName = "ModularFramework.inventory";
constexpr auto markerName = "ModularFramework.snapshot";
constexpr uint64_t maxMember = 0xffffffffULL;
constexpr uint64_t maxTotal = 8ULL * 1024 * 1024 * 1024;
void check(bool valid, const char* message) {
    if (!valid)
        throw std::invalid_argument(message);
}
std::string lower(std::string value) {
    for (auto& ch : value)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    return value;
}
class Reader {
    FILE* file{};
    mz_zip_archive zip{};
    bool ready{};

  public:
    explicit Reader(const fs::path& path) {
        const auto flags = GetFileAttributesW(path.c_str());
        check(flags != INVALID_FILE_ATTRIBUTES &&
                  !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)),
              "Invalid ZIP file");
        file = _wfsopen(path.c_str(), L"rb", _SH_DENYWR);
        check(file != nullptr, "Cannot open ZIP save");
        ready = mz_zip_reader_init_cfile(&zip, file, 0, 0) != 0;
        if (!ready) {
            fclose(file);
            file = nullptr;
            throw std::invalid_argument("Invalid ZIP save");
        }
    }
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader() {
        if (ready)
            mz_zip_reader_end(&zip);
        if (file)
            fclose(file);
    }
    mz_zip_archive* get() {
        return &zip;
    }
};
// CryptoAPI computes SHA-256 as the ZIP reader emits each block.
class Hash {
    HCRYPTPROV provider{};
    HCRYPTHASH hash{};

  public:
    Hash() {
        check(CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) != 0,
              "Cannot create native hash provider");
        if (!CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash)) {
            CryptReleaseContext(provider, 0);
            throw std::invalid_argument("Cannot create native hash");
        }
    }
    Hash(const Hash&) = delete;
    Hash& operator=(const Hash&) = delete;
    ~Hash() {
        if (hash)
            CryptDestroyHash(hash);
        if (provider)
            CryptReleaseContext(provider, 0);
    }
    bool add(const void* data, size_t size) {
        return size <= MAXDWORD &&
               CryptHashData(hash, static_cast<const BYTE*>(data), static_cast<DWORD>(size), 0);
    }
    std::string finish() {
        std::array<BYTE, 32> bytes{};
        DWORD size = static_cast<DWORD>(bytes.size());
        check(CryptGetHashParam(hash, HP_HASHVAL, bytes.data(), &size, 0) && size == bytes.size(),
              "Cannot finish native hash");
        constexpr char hex[] = "0123456789abcdef";
        std::string result;
        for (auto b : bytes) {
            result += hex[b >> 4];
            result += hex[b & 15];
        }
        return result;
    }
};
struct Output {
    Hash* hash{};
    std::string* bytes{};
    uint64_t offset{};
    uint64_t limit{};
};
size_t consume(void* opaque, mz_uint64 offset, const void* data, size_t size) noexcept {
    auto& out = *static_cast<Output*>(opaque);
    if (offset != out.offset || out.offset > out.limit || size > out.limit - out.offset ||
        (out.hash && !out.hash->add(data, size)))
        return 0;
    try {
        if (out.bytes)
            out.bytes->append(static_cast<const char*>(data), size);
    } catch (...) {
        return 0;
    }
    out.offset += size;
    return size;
}
struct Member {
    mz_uint index;
    uint64_t size;
};
InventoryPair scan(const fs::path& path) {
    Reader reader(path);
    auto* zip = reader.get();
    const auto count = mz_zip_reader_get_num_files(zip);
    check(count && count <= 4096, "Invalid ZIP entry count");
    std::map<std::string, Member> members;
    std::set<std::string> names;
    uint64_t total = 0;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat{};
        check(mz_zip_reader_file_stat(zip, i, &stat) && !stat.m_is_directory && stat.m_is_supported &&
                  !stat.m_is_encrypted,
              "Invalid ZIP member");
        const auto length = mz_zip_reader_get_filename(zip, i, nullptr, 0);
        check(length > 1 && length <= 256, "Invalid ZIP name length");
        std::vector<char> buffer(length);
        check(mz_zip_reader_get_filename(zip, i, buffer.data(), length) == length, "Cannot read ZIP name");
        std::string name(buffer.data(), length - 1);
        check(name.find('\0') == std::string::npos &&
                  name.find_first_of("/\\:<>\"|?*") == std::string::npos && name != "." && name != ".." &&
                  name.back() != '.' && name.back() != ' ' &&
                  std::ranges::none_of(name, [](unsigned char ch) { return ch < 32 || ch == 127; }),
              "Unsafe ZIP name");
        const auto folded = lower(name);
        check(names.insert(folded).second, "Duplicate ZIP name");
        check(folded != "modularframework.saving" && !folded.ends_with(".tmp"), "Interrupted ZIP save");
        // Reject Unix symlinks and other special files when their mode is present.
        const auto type = (stat.m_external_attr >> 16) & 0170000;
        check(!type || type == 0100000, "Invalid ZIP file type");
        check(stat.m_uncomp_size <= maxMember && stat.m_uncomp_size <= maxTotal - total,
              "ZIP size limit exceeded");
        total += stat.m_uncomp_size;
        members.emplace(name, Member{i, stat.m_uncomp_size});
    }
    std::set<mz_uint> checked;
    auto extract = [&](const Member& member, Hash* hash, std::string* bytes) {
        Output out{hash, bytes, 0, member.size};
        check(mz_zip_reader_extract_to_callback(zip, member.index, consume, &out, 0) &&
                  out.offset == member.size,
              "Cannot verify ZIP member");
        checked.insert(member.index);
    };
    auto required = [&](const std::string& name) -> const Member& {
        const auto it = members.find(name);
        check(it != members.end() && it->second.size, "Missing ZIP member");
        return it->second;
    };
    auto record = [&](const char* name) {
        const auto& member = required(name);
        check(member.size <= maximum_bytes, "ZIP record size limit exceeded");
        std::string bytes;
        bytes.reserve(static_cast<size_t>(member.size));
        extract(member, nullptr, &bytes);
        return bytes;
    };
    auto pair = validate_inventory_pair(record(inventoryName), record(markerName), true);
    std::string native, additional;

    for (const auto* name : originalFiles) {
        Hash hash;
        extract(required(fs::path(name).string()), &hash, nullptr);
        native += hash.finish();
    }
    for (size_t i = 0; i < additionalFiles.size(); ++i) {
        // These names are fixed ASCII literals in snapshot_files.hpp.
        const auto name = fs::path(additionalFiles[i]).string();
        const auto it = members.find(name);
        if (it == members.end()) {
            check(i >= requiredAdditional, "Missing native ZIP member");
            check(!names.contains(name), "Unexpected network file name");
            additional += "-/";
            continue;
        }
        check(it->second.size != 0, "Empty native ZIP member");
        Hash hash;
        extract(it->second, &hash, nullptr);
        additional += hash.finish() + "/";
    }
    // Check the CRC of other native or mod files without storing them.
    for (const auto& entry : members)
        if (!checked.contains(entry.second.index))
            extract(entry.second, nullptr, nullptr);
    if (pair.record.snapshot.native != native || pair.proof.snapshot.native != additional)
        throw SnapshotMismatch{};
    return pair;
}
} // namespace

void verify_zip_inventory(const fs::path& archive, const std::string& id) {
    const auto pair = scan(archive);
    check(pair.record.snapshot.generation == id, "ZIP save ID mismatch");
    (void)decode_image(pair.record.payload);
}

InventoryLoad read_zip_inventory(const fs::path& archive, const fs::path& extracted) {
    const auto flags = GetFileAttributesW(extracted.c_str());
    check(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
              !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
          "Invalid extracted save folder");
    const auto pair = scan(archive);
    const auto native = fingerprint(extracted);
    const auto extra = additional_evidence(extracted, native.generation);
    if (native.native != pair.record.snapshot.native || extra.native != pair.proof.snapshot.native)
        throw SnapshotMismatch{};
    return {decode_image(pair.record.payload), pair.record.snapshot.generation};
}
} // namespace mbf::save
