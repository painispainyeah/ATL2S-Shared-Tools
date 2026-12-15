# A2FS host utility

The A2FS host utility provides basic offline operations on an A2FS filesystem image. It is intended for preparing and inspecting HYPER development images from the host operating system.

The utility is not a mounted filesystem driver. It opens an image file and reads or modifies its on-disk structures directly.

## Build

The host utility compiles against the A2FS on-disk implementation in the HYPER checkout. The expected workspace layout is:

```text
workspace/
├── HYPER/
│   └── formats/A2FS/
└── ATL2S-Shared-Tools/
    └── formats/A2FS/host/
```

Clone HYPER using the directory name expected by the Makefile:

```bash
git clone https://github.com/painispainyeah/ATL2S-HYPER.git HYPER
git clone https://github.com/painispainyeah/ATL2S-Shared-Tools.git ATL2S-Shared-Tools
```

Then build from the shared-tools checkout:

```bash
make -C formats/A2FS/host
```

The output is:

```text
formats/A2FS/host/build/a2fs-tool
```

The Makefile uses `g++` by default and C++17. It includes the HYPER on-disk A2FS headers and compiles the corresponding `ondisk.cpp`.

## Commands

Every command takes the image path immediately after the command name. Filesystem paths inside the image must be absolute paths beginning with `/`.

### Import a host file

```bash
a2fs-tool put <image> <host-file> <absolute-destination>
```

Example:

```bash
formats/A2FS/host/build/a2fs-tool put \
  HYPER/build/A2FS.img ./hello-hyper.a2ex /apps/hello.a2ex
```

### Extract a file to the host

```bash
a2fs-tool get <image> <absolute-source> <host-file>
```

Example:

```bash
formats/A2FS/host/build/a2fs-tool get \
  HYPER/build/A2FS.img /documents/notes.txt ./notes.txt
```

### List a directory

```bash
a2fs-tool ls <image> <absolute-directory>
```

Example:

```bash
formats/A2FS/host/build/a2fs-tool ls HYPER/build/A2FS.img /
```

### Create a directory

```bash
a2fs-tool mkdir <image> <absolute-directory>
```

Example:

```bash
formats/A2FS/host/build/a2fs-tool mkdir HYPER/build/A2FS.img /apps
```

### Remove a file or directory

```bash
a2fs-tool remove <image> <absolute-path> [--yes]
```

Without `--yes`, the utility asks for the literal confirmation `YES` before proceeding. Supplying `--yes` skips the interactive confirmation. Use this option carefully; it is not a safety net.

## Image safety

- Make a backup before using `put`, `mkdir`, or `remove`. These commands modify the image.
- Do not edit an image while HYPER or another process is using the same volume.
- Do not point input and output paths at the same host file when extracting.
- Use an image created for the matching A2FS implementation. The host tool is not a general-purpose disk recovery utility.
- A successful command only reports that the operation completed according to the host utility. It is not a substitute for a filesystem consistency check.

A2FS is an evolving prototype. Its on-disk structures and host utility behavior may change.

## Relationship to HYPER

HYPER includes its own kernel A2FS driver and shell integration. The host utility is separate: it modifies an image offline, while HYPER accesses a mounted A2FS volume at runtime. See the [HYPER repository](https://github.com/painispainyeah/ATL2S-HYPER) for the current kernel implementation and filesystem status.

## Recovery experiment: `a2fs-unlink-src.cpp`

The file `tools/a2fs-unlink-src.cpp` is not part of the normal host utility. It is a narrowly scoped recovery experiment for one previously inspected image layout. It checks exact root-inode values, directory-entry names, inode numbers, offsets, and record lengths before creating a separate output image.

It does **not** free the removed directory's inode or data blocks, and it refuses to overwrite the input or an existing output file. Its assumptions are hard-coded. Do not run it against an arbitrary A2FS image or treat it as a generic `unlink` implementation.
