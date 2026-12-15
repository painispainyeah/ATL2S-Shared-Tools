# Experiments and Recovery Tools

This page records tools that are useful for development history but should not be mistaken for supported production components.

## A2CC compiler experiment

A2CC was an early attempt at a native compiler for a restricted C++ subset targeting HYPER. It is not a complete C++ compiler, does not implement the full language, and does not provide the standard library or a conventional hosted runtime.

The experiment has demonstrated unsafe behavior, including the risk of corrupting source files and its own working files. Do not use it to build the ATL2S codebase or irreplaceable source. Keep tests isolated and disposable.

The `a2cc-workaround` example wraps the experiment with temporary copies for testing. That wrapper is not a correctness guarantee and does not turn A2CC into a reliable compiler.

A future compiler direction should be chosen deliberately rather than treating this prototype as a required foundation.

## A2FS unlink recovery experiment

`tools/a2fs-unlink-src.cpp` is a narrowly targeted recovery program for a specific inspected image layout.

Its behavior relies on hard-coded structural checks, including expected root-inode values, names, inode numbers, offsets, and record lengths. It writes a separate output image and refuses certain unsafe output conditions.

It does not free the removed directory's inode or data blocks. It is not a general-purpose filesystem repair utility and must not be run against arbitrary A2FS images.

## General rules for experiments

- Work on copies, never the only copy of an image or source tree.
- Keep experiments separate from normal build targets.
- Document assumptions and known destructive behavior.
- Do not promote an experiment to a supported tool until it has repeatable tests and defined failure behavior.
