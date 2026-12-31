#include "save_codec.hpp"
#include "building_identity.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace mbf::save {
namespace {
constexpr std::uint32_t record_magic = 0x3146424d;    // MBF1
constexpr std::uint32_t inventory_magic = 0x31564e49; // INV1
constexpr std::size_t max_key = 4096;
constexpr std::uint32_t max_records = 1'000'000;

void require(bool valid, const char* message) {
    if (!valid) {
        throw std::invalid_argument(message);
    }
}

bool valid_key(std::string_view value) {
    return !value.empty() && value.size() <= max_key && value.find('\0') == std::string_view::npos;
}

// CRC-32 detects accidental damage. Native identity and save generation require separate checks.
constexpr auto table = [] {
    std::array<std::uint32_t, 256> entries{};
    for (std::uint32_t i = 0; i < entries.size(); ++i) {
        auto value = i;
        for (int bit = 0; bit < 8; ++bit) {
            value = (value >> 1) ^ ((value & 1u) ? 0xedb88320u : 0u);
        }
        entries[i] = value;
    }
    return entries;
}();

std::uint32_t checksum(std::string_view bytes) {
    std::uint32_t crc = 0xffffffffu;
    for (const char c : bytes) {
        crc = (crc >> 8) ^ table[(crc ^ static_cast<unsigned char>(c)) & 255u];
    }
    return ~crc;
}

class Writer {
  public:
    void number(std::uint32_t value) {
        require(data_.size() <= maximum_bytes - 4, "Companion data too large");
        for (unsigned shift = 0; shift < 32; shift += 8) {
            data_.push_back(static_cast<char>((value >> shift) & 255u));
        }
    }
    void wide(std::uint64_t value) {
        number(static_cast<std::uint32_t>(value));
        number(static_cast<std::uint32_t>(value >> 32));
    }
    void text(std::string_view value) {
        require(value.size() <= maximum_bytes, "Field too large");
        number(static_cast<std::uint32_t>(value.size()));
        require(value.size() <= maximum_bytes - data_.size(), "Companion data too large");
        data_.append(value);
    }
    void key(std::string_view value) {
        require(valid_key(value), "Missing or invalid key");
        text(value);
    }
    std::string finish() {
        number(checksum(data_));
        return std::move(data_);
    }

  private:
    std::string data_;
};

class Reader {
  public:
    explicit Reader(std::string_view input) : bytes_(input) {
        require(input.size() >= 4 && input.size() <= maximum_bytes, "Invalid companion size");
        bytes_ = input.substr(input.size() - 4);
        const auto expected = number();
        bytes_ = input.substr(0, input.size() - 4);
        require(checksum(bytes_) == expected, "Companion checksum mismatch");
    }
    std::uint32_t number() {
        require(bytes_.size() >= 4, "Truncated number");
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes_[i])) << (8 * i);
        }
        bytes_.remove_prefix(4);
        return value;
    }
    std::uint64_t wide() {
        const auto low = number();
        return low | (static_cast<std::uint64_t>(number()) << 32);
    }
    std::string text(std::size_t limit = maximum_bytes) {
        const auto length = number();
        require(length <= bytes_.size() && length <= limit, "Invalid field length");
        const auto value = bytes_.substr(0, length);
        bytes_.remove_prefix(length);
        return std::string(value);
    }
    std::string key() {
        auto value = text(max_key);
        require(valid_key(value), "Invalid key");
        return value;
    }
    void finish() const {
        require(bytes_.empty(), "Unexpected trailing data");
    }

  private:
    std::string_view bytes_;
};
} // namespace

std::string encode(const Record& record) {
    Writer writer;
    writer.number(record_magic);
    writer.key(record.snapshot.slot);
    writer.key(record.snapshot.native);
    writer.key(record.snapshot.generation);
    writer.key(record.owner);
    require(record.version > 0, "Invalid data version");
    writer.number(record.version);
    writer.text(record.payload);
    return writer.finish();
}

Record decode(std::string_view bytes) {
    Reader reader(bytes);
    require(reader.number() == record_magic, "Unsupported companion format");
    Record result{{reader.key(), reader.key(), reader.key()}, reader.key(), reader.number(), reader.text()};
    require(result.version > 0, "Invalid data version");
    reader.finish();
    return result;
}

namespace {
constexpr std::uint32_t image_magic = 0x3146574d; // MWF1
constexpr std::uint32_t max_sections = 1024;
struct Section {
    std::string_view name;
    std::uint32_t version;
    bool required;
    std::string GridImage::*field;
    std::string_view prefix;
};
constexpr Section sections[] = {
    {"instances", 1, true, &GridImage::instances, "MBFA1 "},
    {"ports", 1, true, &GridImage::ports, "MBFP1\n"},
    {"equipment", 1, true, &GridImage::equipment, "INV1"},
    {"connections", 1, true, &GridImage::connections, "MBFL1 "},
    {"maintenance", 1, true, &GridImage::maintenance, "MBFM1 "},
    {"orders", 1, true, &GridImage::orders, "MBFO1 "},
};
const Section* find_section(std::string_view name) {
    for (const auto& section : sections)
        if (section.name == name)
            return &section;
    return nullptr;
}
void check_image(const GridImage& image) {
    require(!image.instances.empty() && !image.ports.empty() && !image.equipment.empty(),
            "Missing framework section");
}
} // namespace

std::string encode_image(const GridImage& image) {
    check_image(image);
    require(image.extensions.size() <= max_sections - std::size(sections), "Too many sections");
    Writer writer;
    writer.number(image_magic);
    writer.number(static_cast<std::uint32_t>(std::size(sections) + image.extensions.size()));
    const auto write = [&](std::string_view name, std::uint32_t version, bool required,
                           std::string_view data) {
        writer.key(name);
        writer.number(version);
        writer.number(required ? 1u : 0u);
        writer.text(data);
    };
    for (const auto& section : sections)
        write(section.name, section.version, section.required, image.*section.field);
    for (const auto& [name, extension] : image.extensions) {
        require(!find_section(name) && extension.version, "Invalid optional section");
        write(name, extension.version, false, extension.payload);
    }
    return writer.finish();
}

GridImage decode_image(std::string_view bytes) {
    Reader reader(bytes);
    if (reader.number() != image_magic)
        throw UnsupportedFormat{};
    const auto count = reader.number();
    require(count <= max_sections, "Too many sections");
    GridImage image;
    Names seen;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto name = reader.key();
        const auto version = reader.number();
        const auto flags = reader.number();
        require(seen.insert(name).second && version && flags <= 1, "Invalid inventory section header");
        const auto* section = find_section(name);
        if (!section) {
            if (flags)
                throw UnsupportedFormat{};
            image.extensions.emplace(std::move(name), OptionalSection{version, reader.text()});
            continue;
        }
        if (version != section->version)
            throw UnsupportedFormat{};
        require(flags == static_cast<std::uint32_t>(section->required), "Incorrect section requirement");
        auto& payload = image.*section->field;
        payload = reader.text();
        if (!payload.empty() && !payload.starts_with(section->prefix))
            throw UnsupportedFormat{};
    }
    reader.finish();
    for (const auto& section : sections)
        require(!section.required || seen.contains(section.name), "Missing required inventory section");
    check_image(image);
    return image;
}

std::string encode_segmented(const Record& record, std::size_t required) {
    require(required > 0 && required <= record.payload.size() && record.payload.size() <= maximum_bytes,
            "Invalid required prefix");
    const auto body = std::string_view(record.payload);
    const auto optional = body.substr(required);
    Writer descriptor;
    descriptor.number(0x31474553); // SEG1
    descriptor.number(static_cast<std::uint32_t>(optional.size()));
    descriptor.number(checksum(optional));
    descriptor.text(body.substr(0, required));
    auto header = encode({record.snapshot, record.owner, record.version, descriptor.finish()});
    // The first four bytes give the encoded header size. Decode checks its exact checksum and length.
    Writer prefix;
    prefix.number(static_cast<std::uint32_t>(header.size()));
    auto size = prefix.finish();
    require(header.size() + size.size() + optional.size() <= maximum_bytes, "Segmented record too large");
    size.append(header);
    size.append(optional);
    return size;
}

Segmented decode_segmented(std::string_view bytes) {
    require(bytes.size() <= maximum_bytes && bytes.size() >= 8, "Invalid segmented size");
    Reader length(bytes.substr(0, 8));
    const auto n = length.number();
    bytes.remove_prefix(8);
    require(n <= bytes.size(), "Missing segmented header");
    auto record = decode(bytes.substr(0, n));
    bytes.remove_prefix(n);
    Reader descriptor(record.payload);
    require(descriptor.number() == 0x31474553, "Missing segment descriptor");
    const auto expected = descriptor.number();
    const auto crc = descriptor.number();
    auto prefix = descriptor.text();
    descriptor.finish();
    require(!prefix.empty() && bytes.size() <= expected && expected <= maximum_bytes - 8 - n,
            "Invalid segmented length");
    const bool damaged = bytes.size() != expected || checksum(bytes) != crc;
    const auto required = prefix.size();
    prefix.append(bytes);
    record.payload = std::move(prefix);
    return {std::move(record), required, damaged};
}

Files validate_bundle(const Files& files, const Snapshot& expected, const Versions& required, bool pending) {
    require(!pending, "Incomplete save transaction");
    require(!required.empty() && files.size() == required.size(), "Incomplete companion set");
    Files data;
    for (const auto& [owner, version] : required) {
        const auto it = files.find(owner);
        require(it != files.end(), "Missing companion");
        auto record = decode(it->second);
        require(record.owner == owner && record.version == version, "Companion owner or version mismatch");
        require(record.snapshot == expected, "Save identity mismatch");
        data.emplace(owner, std::move(record.payload));
    }
    return data;
}

std::string encode_equipment(const Inventories& inventories) {
    require(inventories.size() <= max_records, "Too many buildings");
    Writer writer;
    writer.number(inventory_magic);
    writer.number(static_cast<std::uint32_t>(inventories.size()));
    std::size_t remaining = max_records;
    for (const auto& [key, inventory] : inventories) {
        writer.key(key);
        writer.wide(inventory.last_serial());
        const auto& records = inventory.records();
        require(records.size() <= remaining, "Too many modules");
        remaining -= records.size();
        writer.number(static_cast<std::uint32_t>(records.size()));
        for (const auto& item : records) {
            writer.wide(item.serial);
            writer.key(item.id);
            writer.key(item.category);
            writer.number(item.slots);
            writer.text(item.display_name);
            writer.wide(std::bit_cast<std::uint64_t>(item.condition));
            writer.text(item.settings);
            writer.text(item.state);
            if (item.stateVersion != 1)
                throw UnsupportedFormat{};
            writer.number(item.stateVersion);
        }
    }
    return writer.finish();
}

Inventories decode_equipment(std::string_view bytes) {
    Reader reader(bytes);
    require(reader.number() == inventory_magic, "Unsupported equipment format");
    const auto count = reader.number();
    require(count <= max_records, "Too many buildings");
    Inventories inventories;
    std::uint32_t remaining = max_records;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto key = reader.key();
        const auto serial = reader.wide();
        const auto items = reader.number();
        require(items <= remaining, "Too many modules");
        remaining -= items;
        std::vector<Installed> records;
        for (std::uint32_t j = 0; j < items; ++j) {
            records.push_back({reader.wide(), reader.key(), reader.key(), reader.number(), reader.text(),
                               std::bit_cast<double>(reader.wide()), reader.text(), reader.text(),
                               reader.number()});
            if (records.back().stateVersion != 1)
                throw UnsupportedFormat{};
        }
        const auto added = inventories.try_emplace(std::move(key), std::move(records), serial).second;
        require(added, "Duplicate building");
    }
    reader.finish();
    return inventories;
}
namespace {
constexpr std::uint32_t building_magic = 0x33444c42; // BLD3

void write_count(Writer& out, std::size_t n) {
    require(n <= max_records, "Too many work items");
    out.number(static_cast<std::uint32_t>(n));
}
std::uint32_t read_count(Reader& in) {
    const auto n = in.number();
    require(n <= max_records, "Too many work items");
    return n;
}
void write_amounts(Writer& out, const Properties& amounts) {
    write_count(out, amounts.size());
    for (const auto& entry : amounts) {
        out.key(entry.first);
        out.wide(std::bit_cast<std::uint64_t>(entry.second));
    }
}
Properties read_amounts(Reader& in) {
    Properties result;
    for (auto count = read_count(in); count != 0; --count) {
        auto key = in.key();
        const auto value = std::bit_cast<double>(in.wide());
        require(result.emplace(std::move(key), value).second, "Duplicate material");
    }
    return result;
}
void write_cost(Writer& out, const WorkCost& cost) {
    write_amounts(out, cost.materials);
    out.wide(std::bit_cast<std::uint64_t>(cost.workdays));
    out.wide(std::bit_cast<std::uint64_t>(cost.money));
}
WorkCost read_cost(Reader& in) {
    return {read_amounts(in), std::bit_cast<double>(in.wide()), std::bit_cast<double>(in.wide())};
}
void write_order(Writer& out, const WorkOrder& job) {
    out.number(static_cast<std::uint32_t>(job.kind));
    out.key(job.category);
    out.wide(job.serial);
    if (job.kind != ChangeKind::remove) {
        out.key(job.equipment);
    }
    write_cost(out, job.quote);
    const auto& policy = job.policy;
    out.number((job.placeholder ? 1u : 0u) | (policy.wait_for_approval ? 2u : 0u) |
               (policy.paid_construction_allowed ? 4u : 0u) | (policy.waste_enabled ? 8u : 0u));
    write_count(out, policy.stages.size());
    for (const auto& step : policy.stages) {
        out.key(step.name);
        write_cost(out, step.cost);
        out.number(step.workers);
        write_count(out, step.machines.size());
        for (const auto& machine : step.machines) {
            out.key(machine);
        }
        out.number(static_cast<std::uint32_t>(step.shutdown));
    }
    out.number(static_cast<std::uint32_t>(job.phase));
    write_amounts(out, job.delivered);
    out.wide(std::bit_cast<std::uint64_t>(job.paid));
    write_count(out, job.index);
    out.wide(std::bit_cast<std::uint64_t>(job.days));
}
WorkOrder read_order(Reader& in) {
    WorkOrder job{};
    const auto kind = in.number();
    require(kind <= static_cast<std::uint32_t>(ChangeKind::remove), "Invalid construction action");
    job.kind = static_cast<ChangeKind>(kind);
    job.category = in.key();
    job.serial = in.wide();
    if (job.kind != ChangeKind::remove) {
        job.equipment = in.key();
    }
    job.quote = read_cost(in);
    const auto flags = in.number();
    require(flags <= 15, "Unknown construction policy");
    job.placeholder = (flags & 1u) != 0;
    auto& policy = job.policy;
    policy.wait_for_approval = (flags & 2u) != 0;
    policy.paid_construction_allowed = (flags & 4u) != 0;
    policy.waste_enabled = (flags & 8u) != 0;
    for (auto count = read_count(in); count != 0; --count) {
        WorkStage step{in.key(), read_cost(in), in.number()};
        for (auto n = read_count(in); n != 0; --n) {
            require(step.machines.emplace(in.key()).second, "Duplicate machinery");
        }
        const auto shutdown = in.number();
        require(shutdown <= static_cast<std::uint32_t>(Shutdown::building), "Invalid shutdown scope");
        step.shutdown = static_cast<Shutdown>(shutdown);
        policy.stages.push_back(std::move(step));
    }
    const auto phase = in.number();
    require(phase <= static_cast<std::uint32_t>(WorkPhase::activation), "Unknown construction phase");
    job.phase = static_cast<WorkPhase>(phase);
    job.delivered = read_amounts(in);
    job.paid = std::bit_cast<double>(in.wide());
    job.index = read_count(in);
    job.days = std::bit_cast<double>(in.wide());
    return job;
}
} // namespace
void validate_buildings(const BuildingState& state) {
    require(state.identities.size() <= max_records, "Too many buildings");
    require(state.equipment.size() == state.identities.size(), "Incomplete equipment identities");
    for (const auto& [key, identity] : state.identities) {
        require(state.equipment.contains(key), "Missing building inventory");
    }
    validate_saved_identities(state.identities);
    for (const auto& entry : state.orders) {
        require(state.work.contains(entry.first) &&
                    state.work.at(entry.first) == entry.second.validated_status(),
                "Inconsistent work order");
    }
    for (const auto& item : state.work) {
        const auto& job = item.second;
        require(state.equipment.contains(item.first) && valid_key(job.stage) && std::isfinite(job.fraction) &&
                    job.fraction >= 0 && job.fraction <= 1,
                "Invalid work progress");
        const auto& records = state.equipment.at(item.first).records();
        require(!job.serial ||
                    std::any_of(records.begin(), records.end(),
                                [&](const Installed& installed) { return installed.serial == job.serial; }),
                "Work refers to missing equipment");
    }
}

std::string encode_buildings(const BuildingState& state) {
    validate_buildings(state);
    Writer writer;
    writer.number(building_magic);
    writer.number(static_cast<std::uint32_t>(state.identities.size()));
    for (const auto& entry : state.identities) {
        const auto& key = entry.first;
        const auto& id = entry.second;
        writer.key(key);
        writer.key(id.location);
        writer.key(id.type);
        writer.number((id.day ? 1u : 0u) | (!id.permanent.empty() ? 2u : 0u) | (id.site_sequence ? 4u : 0u));
        if (id.day) {
            writer.number(*id.day);
        }
        if (!id.permanent.empty()) {
            writer.key(id.permanent);
        }
        if (id.site_sequence) {
            writer.wide(*id.site_sequence);
        }
    }
    writer.text(encode_equipment(state.equipment));
    writer.number(static_cast<std::uint32_t>(state.work.size()));
    for (const auto& entry : state.work) {
        const auto& job = entry.second;
        writer.key(entry.first);
        writer.key(job.stage);
        writer.wide(std::bit_cast<std::uint64_t>(job.fraction));
        writer.wide(job.serial);
        const auto found = state.orders.find(entry.first);
        writer.number(found == state.orders.end() ? 0u : 1u);
        if (found != state.orders.end()) {
            write_order(writer, found->second);
        }
    }
    return writer.finish();
}

BuildingState decode_buildings(std::string_view bytes) {
    Reader reader(bytes);
    require(reader.number() == building_magic, "Unsupported building format");
    const auto count = reader.number();
    require(count <= max_records, "Too many building identities");
    BuildingState state;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto key = reader.key();
        BuildingIdentity identity;
        identity.location = reader.key();
        identity.type = reader.key();
        const auto flags = reader.number();
        require(flags <= 7, "Invalid building flags");
        if (flags & 1u) {
            identity.day = reader.number();
        }
        if (flags & 2u) {
            identity.permanent = reader.key();
        }
        if (flags & 4u) {
            identity.site_sequence = reader.wide();
        }
        require(state.identities.emplace(std::move(key), std::move(identity)).second,
                "Duplicate building key");
    }
    state.equipment = decode_equipment(reader.text());
    const auto jobs = reader.number();
    require(jobs <= count, "Too many work records");
    for (std::uint32_t i = 0; i < jobs; ++i) {
        auto id = reader.key();
        WorkStatus work{reader.key(), std::bit_cast<double>(reader.wide()), reader.wide()};
        const auto detailed = reader.number();
        require(detailed <= 1, "Invalid work record");
        if (detailed) {
            state.orders.emplace(id, read_order(reader));
        }
        require(state.work.emplace(std::move(id), std::move(work)).second, "Duplicate work record");
    }
    reader.finish();
    validate_buildings(state);
    return state;
}

} // namespace mbf::save
