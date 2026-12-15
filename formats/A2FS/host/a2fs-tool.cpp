
#include "../include/a2fs/ondisk.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <vector>

class A2FS {
    std::fstream image;
    a2fs::Superblock sb{};
    std::vector<uint8_t> bitmap;

    static constexpr uint64_t BS = a2fs::kBlockSize;

    struct DirectoryEntry {
        std::string name;
        uint64_t inode_number;
        uint8_t type;
    };

    struct RemovalNode {
        uint64_t number;
        a2fs::Inode inode;
    };

    bool read_at(uint64_t off, void* p, size_t n) {
        image.clear();
        image.seekg(static_cast<std::streamoff>(off));
        image.read(static_cast<char*>(p), static_cast<std::streamsize>(n));
        return static_cast<bool>(image);
    }

    bool write_at(uint64_t off, const void* p, size_t n) {
        image.clear();
        image.seekp(static_cast<std::streamoff>(off));
        image.write(static_cast<const char*>(p), static_cast<std::streamsize>(n));
        return static_cast<bool>(image);
    }

    bool read_block(uint64_t b, void* p) {
        if (b >= sb.total_blocks) return false;
        return read_at(b * BS, p, BS);
    }

    bool write_block(uint64_t b, const void* p) {
        if (b >= sb.total_blocks) return false;
        return write_at(b * BS, p, BS);
    }

    bool save_superblock() {
        sb.checksum = 0;
        sb.checksum = a2fs::crc32c(&sb, sizeof(sb));

        std::vector<uint8_t> block(BS, 0);
        std::memcpy(block.data(), &sb, sizeof(sb));

        if (!write_block(a2fs::kPrimarySuperblockBlock, block.data()))
            return false;

        if (!write_block(sb.backup_superblock, block.data()))
            return false;

        image.flush();
        return static_cast<bool>(image);
    }

    bool save_bitmap() {
        return write_at(
            sb.bitmap_start * BS,
            bitmap.data(),
            bitmap.size()
        );
    }

    bool bit_get(uint64_t b) const {
        if (b / 8 >= bitmap.size()) return false;
        return (bitmap[b / 8] & (1u << (b % 8))) != 0;
    }

    void bit_set(uint64_t b, bool value) {
        uint8_t mask = static_cast<uint8_t>(1u << (b % 8));

        if (value)
            bitmap[b / 8] |= mask;
        else
            bitmap[b / 8] &= static_cast<uint8_t>(~mask);
    }

    bool allocate_run(uint32_t count, uint64_t& first) {
        if (!count || count > sb.free_blocks) return false;

        uint64_t start = 0;
        uint32_t run = 0;

        for (uint64_t b = sb.data_start; b < sb.backup_superblock; ++b) {
            if (!bit_get(b)) {
                if (!run) start = b;

                if (++run == count) {
                    for (uint32_t i = 0; i < count; ++i)
                        bit_set(start + i, true);

                    sb.free_blocks -= count;
                    first = start;
                    return true;
                }
            } else {
                run = 0;
            }
        }

        return false;
    }

    bool allocate_inode(uint64_t& number) {
        for (uint64_t n = 2; n <= sb.inode_count; ++n) {
            a2fs::Inode inode{};

            if (!read_inode(n, inode))
                return false;

            if (!inode.inode_number ||
                inode.object_type == a2fs::TypeFree) {
                number = n;
                return true;
            }
        }

        return false;
    }

    bool read_inode(uint64_t n, a2fs::Inode& inode) {
        if (!n || n > sb.inode_count)
            return false;

        uint64_t off = (n - 1) * sizeof(a2fs::Inode);
        uint64_t block = sb.inode_table_start + off / BS;
        uint32_t within = static_cast<uint32_t>(off % BS);

        uint8_t data[BS];

        if (within + sizeof(inode) > BS ||
            !read_block(block, data))
            return false;

        std::memcpy(&inode, data + within, sizeof(inode));
        return true;
    }

    bool write_inode(const a2fs::Inode& inode) {
        if (!inode.inode_number ||
            inode.inode_number > sb.inode_count)
            return false;

        uint64_t off = (inode.inode_number - 1) * sizeof(a2fs::Inode);
        uint64_t block = sb.inode_table_start + off / BS;
        uint32_t within = static_cast<uint32_t>(off % BS);

        uint8_t data[BS];

        if (within + sizeof(inode) > BS ||
            !read_block(block, data))
            return false;

        std::memcpy(data + within, &inode, sizeof(inode));
        return write_block(block, data);
    }

    bool directory_block(a2fs::Inode& dir, uint64_t& block) {
        if (dir.object_type != a2fs::TypeDirectory)
            return false;

        if (dir.extent_count == 0) {
            uint64_t allocated = 0;

            if (!allocate_run(1, allocated))
                return false;

            uint8_t zero[BS]{};

            if (!write_block(allocated, zero))
                return false;

            dir.extent_count = 1;
            dir.allocated_bytes = BS;
            dir.file_size = 0;
            dir.extent_tree_root = 0;
            dir.inline_extents[0] = {};
            dir.inline_extents[0].physical_start = allocated;
            dir.inline_extents[0].block_count = 1;
            dir.inline_extents[1] = {};

            if (!write_inode(dir))
                return false;
        }

        if (dir.extent_count != 1 ||
            dir.inline_extents[0].block_count != 1)
            return false;

        block = dir.inline_extents[0].physical_start;

        return block >= sb.data_start &&
               block < sb.backup_superblock;
    }

    bool read_directory(
        const a2fs::Inode& dir,
        std::vector<DirectoryEntry>& entries
    ) {
        entries.clear();

        if (dir.object_type != a2fs::TypeDirectory)
            return false;

        if (dir.extent_count != 1 ||
            dir.extent_tree_root != 0 ||
            dir.inline_extents[0].block_count != 1)
            return false;

        uint64_t block = dir.inline_extents[0].physical_start;

        if (block < sb.data_start ||
            block >= sb.backup_superblock)
            return false;

        uint8_t data[BS];

        if (!read_block(block, data))
            return false;

        uint32_t used = static_cast<uint32_t>(
            std::min<uint64_t>(dir.file_size, BS)
        );

        if (dir.file_size > BS)
            return false;

        // Compatibility with older directories whose file_size
        // was not updated correctly.
        if (!used) {
            while (used + sizeof(a2fs::DirectoryEntryHeader) <= BS) {
                auto* e =
                    reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + used);

                if (!e->record_length)
                    break;

                if (e->record_length < sizeof(*e) ||
                    e->record_length > BS - used ||
                    e->name_length > e->record_length - sizeof(*e))
                    return false;

                used += e->record_length;
            }
        }

        uint32_t offset = 0;

        while (offset < used) {
            if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
                return false;

            auto* e =
                reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + offset);

            if (e->record_length < sizeof(*e) ||
                e->record_length > used - offset ||
                e->name_length == 0 ||
                e->name_length > 255 ||
                e->name_length > e->record_length - sizeof(*e))
                return false;

            const char* name =
                reinterpret_cast<const char*>(e) + sizeof(*e);

            DirectoryEntry entry;
            entry.name.assign(name, e->name_length);
            entry.inode_number = e->inode_number;
            entry.type = e->object_type;

            entries.push_back(entry);
            offset += e->record_length;
        }

        return true;
    }

    bool find_entry(
        uint64_t parent,
        const std::string& name,
        uint64_t& child,
        uint32_t* found_offset = nullptr
    ) {
        a2fs::Inode dir{};

        if (!read_inode(parent, dir) ||
            dir.object_type != a2fs::TypeDirectory ||
            !dir.extent_count)
            return false;

        uint64_t block = dir.inline_extents[0].physical_start;

        uint8_t data[BS];

        if (!read_block(block, data))
            return false;

        uint32_t offset = 0;

        uint32_t used = static_cast<uint32_t>(
            std::min<uint64_t>(dir.file_size, BS)
        );

        if (!used) {
            while (offset + sizeof(a2fs::DirectoryEntryHeader) <= BS) {
                auto* e =
                    reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + offset);

                if (!e->record_length)
                    break;

                if (e->record_length < sizeof(*e) ||
                    e->record_length > BS - offset ||
                    e->name_length > e->record_length - sizeof(*e))
                    return false;

                offset += e->record_length;
            }

            used = offset;
        }

        offset = 0;

        while (offset < used) {
            if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
                return false;

            auto* e =
                reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + offset);

            if (e->record_length < sizeof(*e) ||
                e->record_length > used - offset ||
                e->name_length > e->record_length - sizeof(*e))
                return false;

            const char* entry_name =
                reinterpret_cast<const char*>(e) + sizeof(*e);

            if (name.size() == e->name_length &&
                std::memcmp(entry_name, name.data(), name.size()) == 0) {
                child = e->inode_number;

                if (found_offset)
                    *found_offset = offset;

                return true;
            }

            offset += e->record_length;
        }

        return false;
    }

    bool add_entry(
        uint64_t parent,
        const std::string& name,
        uint64_t child,
        uint8_t type
    ) {
        uint64_t existing = 0;

        if (find_entry(parent, name, existing)) {
            std::cerr << "Entry already exists: " << name << "\n";
            return false;
        }

        a2fs::Inode dir{};

        if (!read_inode(parent, dir) ||
            dir.object_type != a2fs::TypeDirectory)
            return false;

        uint64_t block = 0;

        if (!directory_block(dir, block))
            return false;

        uint8_t data[BS];

        if (!read_block(block, data))
            return false;

        uint32_t used = static_cast<uint32_t>(
            std::min<uint64_t>(dir.file_size, BS)
        );

        if (!dir.file_size) {
            used = 0;

            while (used + sizeof(a2fs::DirectoryEntryHeader) <= BS) {
                auto* e =
                    reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + used);

                if (!e->record_length)
                    break;

                if (e->record_length < sizeof(*e) ||
                    e->record_length > BS - used ||
                    e->name_length > e->record_length - sizeof(*e))
                    return false;

                used += e->record_length;
            }
        }

        const uint32_t name_len = static_cast<uint32_t>(name.size());

        const uint32_t record_len =
            (sizeof(a2fs::DirectoryEntryHeader) + name_len + 3u) & ~3u;

        if (used + record_len > BS) {
            std::cerr << "Directory is full (one-block directory limit).\n";
            return false;
        }

        auto* e =
            reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + used);

        std::memset(e, 0, record_len);

        e->inode_number = child;
        e->record_length = static_cast<uint16_t>(record_len);
        e->name_length = static_cast<uint16_t>(name_len);
        e->object_type = type;

        std::memcpy(
            reinterpret_cast<uint8_t*>(e) + sizeof(*e),
            name.data(),
            name_len
        );

        if (!write_block(block, data))
            return false;

        dir.file_size = used + record_len;

        return write_inode(dir);
    }

    bool split_parent(
        const std::string& path,
        uint64_t& parent,
        std::string& leaf
    ) {
        if (path.empty() || path[0] != '/')
            return false;

        size_t end = path.find_last_not_of('/');

        if (end == std::string::npos)
            return false;

        std::string trimmed = path.substr(0, end + 1);
        size_t slash = trimmed.find_last_of('/');

        leaf = trimmed.substr(slash + 1);

        if (leaf.empty() ||
            leaf == "." ||
            leaf == ".." ||
            leaf.size() > 255)
            return false;

        std::string parent_path =
            slash == 0 ? "/" : trimmed.substr(0, slash);

        return resolve(parent_path, parent);
    }

    bool remove_directory_entry(
        uint64_t parent_number,
        const std::string& name,
        uint64_t expected_inode
    ) {
        a2fs::Inode dir{};

        if (!read_inode(parent_number, dir) ||
            dir.object_type != a2fs::TypeDirectory ||
            dir.extent_count != 1 ||
            dir.inline_extents[0].block_count != 1)
            return false;

        uint64_t block = dir.inline_extents[0].physical_start;

        if (block < sb.data_start ||
            block >= sb.backup_superblock)
            return false;

        uint8_t data[BS];

        if (!read_block(block, data))
            return false;

        uint32_t used = static_cast<uint32_t>(
            std::min<uint64_t>(dir.file_size, BS)
        );

        if (!used) {
            while (used + sizeof(a2fs::DirectoryEntryHeader) <= BS) {
                auto* e =
                    reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + used);

                if (!e->record_length)
                    break;

                if (e->record_length < sizeof(*e) ||
                    e->record_length > BS - used ||
                    e->name_length > e->record_length - sizeof(*e))
                    return false;

                used += e->record_length;
            }
        }

        uint32_t offset = 0;

        while (offset < used) {
            if (offset + sizeof(a2fs::DirectoryEntryHeader) > used)
                return false;

            auto* e =
                reinterpret_cast<a2fs::DirectoryEntryHeader*>(data + offset);

            if (e->record_length < sizeof(*e) ||
                e->record_length > used - offset ||
                e->name_length > e->record_length - sizeof(*e))
                return false;

            const char* entry_name =
                reinterpret_cast<const char*>(e) + sizeof(*e);

            if (e->inode_number == expected_inode &&
                name.size() == e->name_length &&
                std::memcmp(entry_name, name.data(), name.size()) == 0) {

                uint32_t record_length = e->record_length;
                uint32_t remaining = used - offset - record_length;

                std::memmove(
                    data + offset,
                    data + offset + record_length,
                    remaining
                );

                std::memset(data + used - record_length, 0, record_length);

                if (!write_block(block, data))
                    return false;

                dir.file_size = used - record_length;

                return write_inode(dir);
            }

            offset += e->record_length;
        }

        std::cerr << "Could not find the exact directory entry to remove.\n";
        return false;
    }

    bool validate_inode_extents(
        const a2fs::Inode& inode,
        std::vector<std::pair<uint64_t, uint32_t>>& ranges
    ) {
        ranges.clear();

        if (inode.extent_tree_root != 0) {
            std::cerr << "Extent tree found. This remover only supports inline extents.\n";
            return false;
        }

        if (inode.extent_count > 2) {
            std::cerr << "Too many extents to safely process inode "
                      << inode.inode_number << ".\n";
            return false;
        }

        uint64_t total_blocks = 0;

        for (uint32_t i = 0; i < inode.extent_count; ++i) {
            const auto& extent = inode.inline_extents[i];

            if (!extent.block_count)
                return false;

            uint64_t start = extent.physical_start;
            uint64_t count = extent.block_count;

            if (start < sb.data_start ||
                start >= sb.backup_superblock ||
                count > sb.backup_superblock - start) {
                std::cerr << "Invalid extent in inode "
                          << inode.inode_number << ".\n";
                return false;
            }

            if (total_blocks >
                std::numeric_limits<uint64_t>::max() - count)
                return false;

            total_blocks += count;

            for (uint64_t b = start; b < start + count; ++b) {
                if (!bit_get(b)) {
                    std::cerr << "Inode " << inode.inode_number
                              << " references a block marked free: "
                              << b << "\n";
                    return false;
                }
            }

            ranges.emplace_back(start, extent.block_count);
        }

        if (inode.extent_count == 0 &&
            (inode.file_size != 0 || inode.allocated_bytes != 0)) {
            std::cerr << "Inode " << inode.inode_number
                      << " has data but no extents.\n";
            return false;
        }

        if (inode.file_size > total_blocks * BS) {
            std::cerr << "Inode " << inode.inode_number
                      << " has a file size larger than its allocation.\n";
            return false;
        }

        for (size_t i = 0; i < ranges.size(); ++i) {
            uint64_t a_start = ranges[i].first;
            uint64_t a_end = a_start + ranges[i].second;

            for (size_t j = i + 1; j < ranges.size(); ++j) {
                uint64_t b_start = ranges[j].first;
                uint64_t b_end = b_start + ranges[j].second;

                if (a_start < b_end && b_start < a_end) {
                    std::cerr << "Overlapping extents in inode "
                              << inode.inode_number << ".\n";
                    return false;
                }
            }
        }

        return true;
    }

    bool collect_removal_tree(
        uint64_t number,
        uint64_t expected_parent,
        std::set<uint64_t>& visited,
        std::vector<RemovalNode>& plan
    ) {
        if (!number || number > sb.inode_count)
            return false;

        if (number == sb.root_inode) {
            std::cerr << "Refusing to remove the filesystem root.\n";
            return false;
        }

        if (!visited.insert(number).second) {
            std::cerr << "Directory cycle or duplicate inode reference detected: "
                      << number << "\n";
            return false;
        }

        a2fs::Inode inode{};

        if (!read_inode(number, inode) ||
            inode.inode_number != number ||
            inode.object_type == a2fs::TypeFree) {
            std::cerr << "Invalid inode " << number << ".\n";
            return false;
        }

        if (inode.parent_inode != expected_parent) {
            std::cerr << "Parent inode mismatch for inode "
                      << number << ".\n";
            return false;
        }

        if (inode.object_type != a2fs::TypeRegular &&
            inode.object_type != a2fs::TypeDirectory &&
            inode.object_type != a2fs::TypeSymlink) {
            std::cerr << "Unsupported object type in inode "
                      << number << ".\n";
            return false;
        }

        if (inode.object_type == a2fs::TypeRegular &&
            inode.link_count > 1) {
            std::cerr << "Inode " << number
                      << " has multiple links. Refusing to remove it.\n";
            return false;
        }

        std::vector<std::pair<uint64_t, uint32_t>> ranges;

        if (!validate_inode_extents(inode, ranges))
            return false;

        if (inode.object_type == a2fs::TypeDirectory) {
            if (inode.extent_count != 1 ||
                inode.inline_extents[0].block_count != 1) {
                std::cerr << "Unsupported directory layout in inode "
                          << number << ".\n";
                return false;
            }

            std::vector<DirectoryEntry> entries;

            if (!read_directory(inode, entries)) {
                std::cerr << "Cannot safely read directory inode "
                          << number << ".\n";
                return false;
            }

            for (const auto& entry : entries) {
                if (entry.name == "." || entry.name == "..") {
                    std::cerr << "Unexpected dot entry in inode "
                              << number << ".\n";
                    return false;
                }

                a2fs::Inode child{};

                if (!read_inode(entry.inode_number, child) ||
                    child.inode_number != entry.inode_number ||
                    child.object_type == a2fs::TypeFree ||
                    child.object_type != entry.type) {
                    std::cerr << "Invalid child entry '"
                              << entry.name << "' in directory inode "
                              << number << ".\n";
                    return false;
                }

                if (!collect_removal_tree(
                        entry.inode_number,
                        number,
                        visited,
                        plan))
                    return false;
            }
        }

        RemovalNode node;
        node.number = number;
        node.inode = inode;

        plan.push_back(node);
        return true;
    }

    bool check_block_ownership(
        const std::vector<RemovalNode>& plan
    ) {
        std::set<uint64_t> removing;

        for (const auto& node : plan)
            removing.insert(node.number);

        std::vector<uint64_t> owner(sb.total_blocks, 0);

        // First mark every block that belongs to the removal plan.
        for (const auto& node : plan) {
            std::vector<std::pair<uint64_t, uint32_t>> ranges;

            if (!validate_inode_extents(node.inode, ranges))
                return false;

            for (const auto& range : ranges) {
                for (uint64_t b = range.first;
                     b < range.first + range.second;
                     ++b) {

                    if (owner[b] != 0) {
                        std::cerr << "Two removed inodes share block "
                                  << b << ". Refusing deletion.\n";
                        return false;
                    }

                    owner[b] = node.number;
                }
            }
        }

        // Now make sure no inode outside the removal plan references
        // any block that we intend to release.
        for (uint64_t n = 1; n <= sb.inode_count; ++n) {
            if (removing.count(n))
                continue;

            a2fs::Inode inode{};

            if (!read_inode(n, inode))
                return false;

            if (!inode.inode_number ||
                inode.object_type == a2fs::TypeFree)
                continue;

            if (inode.inode_number != n) {
                std::cerr << "Inconsistent inode table entry at "
                          << n << ". Refusing deletion.\n";
                return false;
            }

            std::vector<std::pair<uint64_t, uint32_t>> ranges;

            if (!validate_inode_extents(inode, ranges)) {
                std::cerr << "Cannot verify block ownership for inode "
                          << n << ". Refusing deletion.\n";
                return false;
            }

            for (const auto& range : ranges) {
                for (uint64_t b = range.first;
                     b < range.first + range.second;
                     ++b) {

                    if (owner[b] != 0) {
                        std::cerr << "Block " << b
                                  << " is shared by inode "
                                  << owner[b] << " and inode "
                                  << n << ". Refusing deletion.\n";
                        return false;
                    }
                }
            }
        }

        return true;
    }

    bool execute_removal(
        uint64_t parent,
        const std::string& leaf,
        uint64_t target,
        const std::vector<RemovalNode>& plan
    ) {
        // Unlink the target from its parent first.
        if (!remove_directory_entry(parent, leaf, target))
            return false;

        // Free every block belonging to the validated removal plan.
        for (const auto& node : plan) {
            for (uint32_t i = 0;
                 i < node.inode.extent_count;
                 ++i) {

                const auto& extent = node.inode.inline_extents[i];

                for (uint64_t b = extent.physical_start;
                     b < extent.physical_start + extent.block_count;
                     ++b) {

                    if (!bit_get(b)) {
                        std::cerr << "Unexpected free block during deletion: "
                                  << b << "\n";
                        return false;
                    }

                    bit_set(b, false);

                    if (sb.free_blocks == UINT64_MAX)
                        return false;

                    ++sb.free_blocks;
                }
            }

            // Preserve the inode number, but mark the inode as free.
            a2fs::Inode empty{};
            empty.inode_number = node.number;
            empty.object_type = a2fs::TypeFree;

            if (!write_inode(empty)) {
                std::cerr << "Failed clearing inode "
                          << node.number << ".\n";
                return false;
            }
        }

        if (!save_bitmap()) {
            std::cerr << "Failed saving allocation bitmap.\n";
            return false;
        }

        if (!save_superblock()) {
            std::cerr << "Failed saving superblock.\n";
            return false;
        }

        image.flush();

        if (!image)
            return false;

        std::cout << "Removed " << leaf
                  << ". Freed " << plan.size()
                  << " inode(s).\n";

        return true;
    }

public:
    bool open(const std::string& path) {
        image.open(path, std::ios::binary | std::ios::in | std::ios::out);

        if (!image) {
            std::cerr << "Cannot open image for read/write.\n";
            return false;
        }

        uint8_t block[BS];

        if (!read_block_raw(1, block))
            return false;

        std::memcpy(&sb, block, sizeof(sb));

        if (!a2fs::validate_superblock(&sb, sizeof(sb))) {
            std::cerr << "Invalid A2FS superblock/checksum.\n";
            return false;
        }

        if (sb.block_size != BS ||
            sb.backup_superblock >= sb.total_blocks ||
            sb.data_start >= sb.backup_superblock ||
            sb.inode_count == 0 ||
            sb.bitmap_start < 2 ||
            sb.bitmap_start + sb.bitmap_blocks > sb.inode_table_start ||
            sb.inode_table_start + sb.inode_table_blocks > sb.data_start) {
            std::cerr << "Unsupported or inconsistent A2FS layout.\n";
            return false;
        }

        bitmap.resize(sb.bitmap_blocks * BS);

        if (!read_at(
                sb.bitmap_start * BS,
                bitmap.data(),
                bitmap.size())) {
            std::cerr << "Cannot read allocation bitmap.\n";
            return false;
        }

        return true;
    }

    bool read_block_raw(uint64_t b, void* p) {
        image.clear();
        image.seekg(static_cast<std::streamoff>(b * BS));
        image.read(static_cast<char*>(p), BS);
        return static_cast<bool>(image);
    }

    bool resolve(const std::string& path, uint64_t& result) {
        if (path.empty() || path[0] != '/')
            return false;

        uint64_t current = sb.root_inode;

        size_t pos = 1;

        while (pos < path.size()) {
            size_t end = path.find('/', pos);

            if (end == std::string::npos)
                end = path.size();

            std::string component = path.substr(pos, end - pos);

            if (!component.empty() && component != ".") {
                if (component == "..") {
                    a2fs::Inode inode{};

                    if (!read_inode(current, inode))
                        return false;

                    current = inode.parent_inode
                        ? inode.parent_inode
                        : sb.root_inode;
                } else {
                    uint64_t next = 0;

                    if (!find_entry(current, component, next))
                        return false;

                    current = next;
                }
            }

            pos = end + 1;
        }

        result = current;
        return true;
    }

    bool put(const std::string& host_path, const std::string& dest) {
        std::ifstream input(host_path, std::ios::binary);

        if (!input) {
            std::cerr << "Cannot open host file.\n";
            return false;
        }

        std::vector<uint8_t> contents{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        };

        uint64_t parent = 0;
        std::string leaf;

        if (!split_parent(dest, parent, leaf)) {
            std::cerr << "Destination parent does not exist or path is invalid.\n";
            return false;
        }

        uint64_t existing = 0;

        if (find_entry(parent, leaf, existing)) {
            std::cerr << "Destination already exists. Remove it first.\n";
            return false;
        }

        uint64_t inode_number = 0;

        if (!allocate_inode(inode_number)) {
            std::cerr << "No free inodes.\n";
            return false;
        }

        uint32_t blocks = static_cast<uint32_t>(
            (contents.size() + BS - 1) / BS
        );

        uint64_t first = 0;

        if (blocks && !allocate_run(blocks, first)) {
            std::cerr << "No contiguous free block run available.\n";
            return false;
        }

        for (uint32_t i = 0; i < blocks; ++i) {
            uint8_t data[BS]{};

            size_t offset = static_cast<size_t>(i) * BS;
            size_t amount = std::min<size_t>(
                BS,
                contents.size() - offset
            );

            std::memcpy(data, contents.data() + offset, amount);

            if (!write_block(first + i, data)) {
                std::cerr << "Failed writing file data.\n";
                return false;
            }
        }

        a2fs::Inode inode{};

        inode.inode_number = inode_number;
        inode.generation = 1;
        inode.object_type = a2fs::TypeRegular;
        inode.mode = 0644;
        inode.link_count = 1;
        inode.file_size = contents.size();
        inode.allocated_bytes = static_cast<uint64_t>(blocks) * BS;
        inode.parent_inode = parent;
        inode.extent_count = blocks ? 1 : 0;

        if (blocks) {
            inode.inline_extents[0].logical_start = 0;
            inode.inline_extents[0].physical_start = first;
            inode.inline_extents[0].block_count = blocks;
        }

        if (!write_inode(inode) ||
            !add_entry(parent, leaf, inode_number, a2fs::TypeRegular)) {
            std::cerr << "Failed creating directory entry/inode.\n";
            return false;
        }

        if (!save_bitmap() || !save_superblock()) {
            std::cerr << "Failed committing filesystem metadata.\n";
            return false;
        }

        std::cout << "Copied " << contents.size()
                  << " bytes to " << dest << "\n";

        return true;
    }

    bool get(const std::string& source, const std::string& host_path) {
        uint64_t number = 0;

        if (!resolve(source, number)) {
            std::cerr << "A2FS path not found: " << source << "\n";
            return false;
        }

        a2fs::Inode inode{};

        if (!read_inode(number, inode) ||
            inode.object_type != a2fs::TypeRegular) {
            std::cerr << "Source is not a regular file.\n";
            return false;
        }

        if (inode.file_size > SIZE_MAX)
            return false;

        std::vector<uint8_t> contents(
            static_cast<size_t>(inode.file_size)
        );

        uint64_t required = (inode.file_size + BS - 1) / BS;

        if (inode.file_size &&
            (inode.extent_count != 1 ||
             inode.inline_extents[0].block_count < required)) {
            std::cerr << "Unsupported or corrupt file extent.\n";
            return false;
        }

        uint64_t physical = inode.file_size
            ? inode.inline_extents[0].physical_start
            : 0;

        for (uint64_t i = 0; i < required; ++i) {
            uint8_t data[BS];

            if (!read_block(physical + i, data))
                return false;

            size_t offset = static_cast<size_t>(i * BS);

            size_t amount = std::min<size_t>(
                BS,
                contents.size() - offset
            );

            std::memcpy(contents.data() + offset, data, amount);
        }

        std::ofstream output(
            host_path,
            std::ios::binary | std::ios::trunc
        );

        if (!output) {
            std::cerr << "Cannot create host output file.\n";
            return false;
        }

        if (!contents.empty()) {
            output.write(
                reinterpret_cast<const char*>(contents.data()),
                static_cast<std::streamsize>(contents.size())
            );
        }

        if (!output)
            return false;

        std::cout << "Extracted " << contents.size()
                  << " bytes to " << host_path << "\n";

        return true;
    }

    bool ls(const std::string& path) {
        uint64_t number = 0;

        if (!resolve(path, number)) {
            std::cerr << "Directory not found.\n";
            return false;
        }

        a2fs::Inode dir{};

        if (!read_inode(number, dir) ||
            dir.object_type != a2fs::TypeDirectory) {
            std::cerr << "Not a directory.\n";
            return false;
        }

        std::vector<DirectoryEntry> entries;

        if (!read_directory(dir, entries)) {
            std::cerr << "Directory is corrupt or unsupported.\n";
            return false;
        }

        if (entries.empty()) {
            std::cout << "(empty)\n";
            return true;
        }

        for (const auto& entry : entries) {
            std::cout << entry.name;

            if (entry.type == a2fs::TypeDirectory)
                std::cout << "/";

            std::cout << "\t" << entry.inode_number << "\n";
        }

        return true;
    }

    bool mkdir(const std::string& path) {
        uint64_t parent = 0;
        std::string leaf;

        if (!split_parent(path, parent, leaf)) {
            std::cerr << "Parent directory not found or invalid path.\n";
            return false;
        }

        uint64_t existing = 0;

        if (find_entry(parent, leaf, existing)) {
            std::cerr << "Directory already exists.\n";
            return false;
        }

        uint64_t number = 0;

        if (!allocate_inode(number)) {
            std::cerr << "No free inodes.\n";
            return false;
        }

        a2fs::Inode dir{};

        dir.inode_number = number;
        dir.generation = 1;
        dir.object_type = a2fs::TypeDirectory;
        dir.mode = 0755;
        dir.link_count = 2;
        dir.parent_inode = parent;

        if (!write_inode(dir))
            return false;

        uint64_t block = 0;

        if (!directory_block(dir, block) ||
            !add_entry(parent, leaf, number, a2fs::TypeDirectory)) {
            std::cerr << "Failed creating directory.\n";
            return false;
        }

        if (!save_bitmap() || !save_superblock())
            return false;

        std::cout << "Created directory " << path << "\n";

        return true;
    }

    bool remove(
        const std::string& path,
        bool assume_yes = false
    ) {
        uint64_t parent = 0;
        std::string leaf;

        if (!split_parent(path, parent, leaf)) {
            std::cerr << "Invalid path or parent directory not found.\n";
            return false;
        }

        uint64_t target = 0;

        if (!find_entry(parent, leaf, target)) {
            std::cerr << "Entry not found: " << path << "\n";
            return false;
        }

        if (target == sb.root_inode) {
            std::cerr << "Refusing to remove the filesystem root.\n";
            return false;
        }

        a2fs::Inode target_inode{};

        if (!read_inode(target, target_inode) ||
            target_inode.inode_number != target ||
            target_inode.object_type == a2fs::TypeFree) {
            std::cerr << "Target inode is invalid.\n";
            return false;
        }

        std::set<uint64_t> visited;
        std::vector<RemovalNode> plan;

        if (!collect_removal_tree(
                target,
                parent,
                visited,
                plan)) {
            std::cerr << "Removal aborted. Filesystem validation failed.\n";
            return false;
        }

        if (!check_block_ownership(plan)) {
            std::cerr << "Removal aborted. Block ownership is unsafe.\n";
            return false;
        }

        uint64_t blocks_to_free = 0;

        for (const auto& node : plan) {
            for (uint32_t i = 0; i < node.inode.extent_count; ++i)
                blocks_to_free += node.inode.inline_extents[i].block_count;
        }

        std::cout << "\nRemoval plan for " << path << ":\n";
        std::cout << "  Inodes: " << plan.size() << "\n";
        std::cout << "  Data blocks: " << blocks_to_free << "\n";

        if (target_inode.object_type == a2fs::TypeDirectory) {
            std::cout << "\nThis is a directory. Its contents will also be erased.\n";
        }

        if (!assume_yes) {
            std::cout << "Type YES to confirm deletion: ";

            std::string answer;
            std::getline(std::cin, answer);

            if (answer != "YES") {
                std::cout << "Deletion cancelled.\n";
                return false;
            }
        }

        return execute_removal(parent, leaf, target, plan);
    }
};

static void usage(const char* name) {
    std::cerr
        << "Usage:\n"
        << "  " << name << " put    <image> <host-file> <absolute-destination>\n"
        << "  " << name << " get    <image> <absolute-source> <host-file>\n"
        << "  " << name << " ls     <image> <absolute-directory>\n"
        << "  " << name << " mkdir  <image> <absolute-directory>\n"
        << "  " << name << " remove <image> <absolute-path> [--yes]\n";
}

int main(int argc, char** argv) {
    if (argc < 3) {
        usage(argv[0]);
        return 2;
    }

    std::string command = argv[1];

    A2FS volume;

    if (!volume.open(argv[2]))
        return 1;

    bool ok = false;

    if (command == "put" && argc == 5)
        ok = volume.put(argv[3], argv[4]);

    else if (command == "get" && argc == 5)
        ok = volume.get(argv[3], argv[4]);

    else if (command == "ls" && argc == 4)
        ok = volume.ls(argv[3]);

    else if (command == "mkdir" && argc == 4)
        ok = volume.mkdir(argv[3]);

    else if (command == "remove" &&
             (argc == 4 || (argc == 5 && std::string(argv[4]) == "--yes")))
        ok = volume.remove(
            argv[3],
            argc == 5
        );

    else {
        usage(argv[0]);
        return 2;
    }

    return ok ? 0 : 1;
}
