# A2FS Host Utility

## Purpose

`a2fs-tool` performs offline operations on an A2FS image file. It is not a mounted filesystem driver and does not replace HYPER's kernel A2FS implementation.

The utility compiles against the on-disk A2FS implementation in the HYPER checkout.

## Required workspace

```text
workspace/
├── HYPER/
│   └── formats/A2FS/
└── ATL2S-Shared-Tools/
    └── formats/A2FS/host/
```

Clone the repositories with the expected sibling directory names:

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git HYPER
git clone https://github.com/painispainyeah/ATL2S-Shared-Tools.git ATL2S-Shared-Tools
```

Build from the Shared Tools checkout:

```bash
make -C formats/A2FS/host
```

The executable is `formats/A2FS/host/build/a2fs-tool`.

## Commands

All commands take the image path immediately after the subcommand. Paths inside the image must be absolute and begin with `/`.

### Import a host file

```bash
a2fs-tool put <image> <host-file> <absolute-destination>
```

### Extract a file

```bash
a2fs-tool get <image> <absolute-source> <host-file>
```

### List a directory

```bash
a2fs-tool ls <image> <absolute-directory>
```

### Create a directory

```bash
a2fs-tool mkdir <image> <absolute-directory>
```

### Remove an entry

```bash
a2fs-tool remove <image> <absolute-path> [--yes]
```

Without `--yes`, removal asks for the literal confirmation `YES`.

## Safety

- Back up the image before any mutating command.
- Do not modify an image while HYPER or another process is using the same volume.
- Use an image created for the matching A2FS implementation.
- A successful host operation is not a full filesystem consistency check.
- Do not assume this utility is a general-purpose repair tool.

## Recovery experiment

`tools/a2fs-unlink-src.cpp` is separate from the normal host utility. It contains hard-coded checks for a particular previously inspected image layout. It does not free the removed directory's inode or data blocks and is not a generic unlink or repair implementation. See [Experiments](Experiments.md).
