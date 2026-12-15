
#include "HYPER/formats/A2FS/include/a2fs/ondisk.hpp"

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <string>

static constexpr uint64_t BS = a2fs::kBlockSize;

static bool read_inode(
    std::fstream& file,
    const a2fs::Superblock& sb,
    uint64_t number,
    a2fs::Inode& inode
) {
    if (number == 0 || number > sb.inode_count)
        return false;

    uint64_t offset = (number - 1) * sizeof(a2fs::Inode);
    uint64_t disk_offset =
        sb.inode_table_start * BS + offset;

    file.clear();
    file.seekg(disk_offset);
    file.read(reinterpret_cast<char*>(&inode), sizeof(inode));

    return static_cast<bool>(file);
}

int main(int argc, char** argv) {
    if (argc != 3) {
        printf("Usage: %s <input-image> <output-image>\n", argv[0]);
        return 1;
    }

    const std::string input = argv[1];
    const std::string output = argv[2];

    if (input == output) {
        puts("Input and output must be different files.");
        return 1;
    }

    if (!std::filesystem::exists(input)) {
        puts("Input image does not exist.");
        return 1;
    }

    if (std::filesystem::exists(output)) {
        puts("Output image already exists. Refusing to overwrite it.");
        return 1;
    }

    std::fstream source(input, std::ios::binary | std::ios::in);

    if (!source) {
        puts("Cannot open input image.");
        return 1;
    }

    a2fs::Superblock sb{};

    source.seekg(BS);
    source.read(reinterpret_cast<char*>(&sb), sizeof(sb));

    if (!source ||
        sb.magic != a2fs::kSuperblockMagic ||
        sb.root_inode != 1) {
        puts("Invalid or unexpected A2FS superblock.");
        return 1;
    }

    a2fs::Inode root{};

    if (!read_inode(source, sb, sb.root_inode, root)) {
        puts("Cannot read root inode.");
        return 1;
    }

    if (root.object_type != 2 ||
        root.file_size != 104 ||
        root.extent_count != 1 ||
        root.inline_extents[0].physical_start != 36 ||
        root.inline_extents[0].block_count != 1) {
        puts("Root inode does not match the inspected filesystem.");
        return 1;
    }

    uint8_t directory[BS]{};

    source.clear();
    source.seekg(36 * BS);
    source.read(reinterpret_cast<char*>(directory), BS);

    if (!source) {
        puts("Cannot read root directory block.");
        return 1;
    }

    // Verify the exact three records previously inspected.
    const char* expected_names[] = {
        "apps", "documents", "src"
    };

    const uint64_t expected_inodes[] = {2, 5, 10};
    const uint32_t expected_offsets[] = {0, 32, 72};
    const uint32_t expected_lengths[] = {32, 40, 32};

    uint32_t pos = 0;

    for (unsigned i = 0; i < 3; ++i) {
        a2fs::DirectoryEntryHeader entry{};

        std::memcpy(
            &entry,
            directory + pos,
            sizeof(entry)
        );

        if (pos != expected_offsets[i] ||
            entry.record_length != expected_lengths[i] ||
            entry.inode_number != expected_inodes[i] ||
            entry.name_length != std::strlen(expected_names[i]) ||
            std::memcmp(
                directory + pos + sizeof(entry),
                expected_names[i],
                entry.name_length
            ) != 0) {
            printf("Root directory verification failed at record %u.\n", i);
            return 1;
        }

        pos += entry.record_length;
    }

    if (pos != 104) {
        puts("Unexpected root directory layout.");
        return 1;
    }

    printf("Verified root directory:\n");
    puts("  apps       inode 2");
    puts("  documents  inode 5");
    puts("  src        inode 10");

    // Make a separate copy. The original remains untouched.
    try {
        std::filesystem::copy_file(
            input,
            output,
            std::filesystem::copy_options::none
        );
    } catch (const std::exception& e) {
        printf("Image copy failed: %s\n", e.what());
        return 1;
    }

    std::fstream image(
        output,
        std::ios::binary | std::ios::in | std::ios::out
    );

    if (!image) {
        puts("Cannot open recovery image.");
        return 1;
    }

    // Update root inode size. Its allocated block remains unchanged.
    root.file_size = 72;

    uint64_t inode_offset =
        sb.inode_table_start * BS +
        (sb.root_inode - 1) * sizeof(a2fs::Inode);

    image.seekp(inode_offset);
    image.write(
        reinterpret_cast<const char*>(&root),
        sizeof(root)
    );
    image.flush();

    if (!image) {
        puts("Failed writing recovered root inode.");
        return 1;
    }

    // Clear only the obsolete /src directory record.
    // The root directory is in block 36, not any disputed block.
    uint8_t empty_record[32]{};

    image.seekp(36 * BS + 72);
    image.write(
        reinterpret_cast<const char*>(empty_record),
        sizeof(empty_record)
    );
    image.flush();

    if (!image) {
        puts("Failed clearing obsolete directory entry.");
        return 1;
    }

    image.close();

    puts("\nRecovery image created successfully.");
    printf("Output: %s\n", output.c_str());
    puts("Root directory size: 104 -> 72 bytes");
    puts("/src is now unlinked.");
    puts("No data blocks or child inodes were freed.");
    puts("Original image was not modified.");

    return 0;
}
