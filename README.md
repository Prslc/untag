# untag

English | [简体中文](docs/zh_cn/README.md)

A userland memory probe for Android ARM64. Find a value in a running process, narrow the hits, inspect nearby slots, and write fields by base + offset.

> Use only on processes and devices you own or are authorized to inspect. It writes process memory and can crash or corrupt the target.

## Requirements

- Android ARM64, Android 6.0 (API 23) or newer.
- Root, or equivalent permission to attach to the target.
- Readable `/proc/<pid>/maps`; `/proc/<pid>/mem` is used as a fallback when `process_vm_readv` / `process_vm_writev` are blocked.
- `clang` to build (Termux or Android NDK).

## Build

```sh
git clone https://github.com/Prslc/untag.git
cd untag
make
# or
mkdir -p build
clang -O2 -Wall -Wextra src/*.c -o build/untag
```

`make` writes `build/untag`; object files stay under `build/obj`.

NDK cross-compile:

```sh
make CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android23-clang
```

## Run

```sh
./build/untag [--lib SUBSTR]... [--max-hits N] <package|pid>
```

- Numeric argument: PID.
- Otherwise: exact match on `/proc` cmdline. With several matches, `--lib` prefers a process whose maps contain the substring; without it the first match is used with a warning.
- `--max-hits N` caps new searches and the first snapshot diff (default 4,194,304; `0` = unlimited). Overflow stops with an error instead of keeping an incomplete hit list.

For a cross-compiled binary, copy it to the device and run it from a root shell:

```sh
adb push build/untag /data/local/tmp/untag
adb shell
su
/data/local/tmp/untag <package|pid>
```

## Commands

| Command | Description |
| --- | --- |
| `f i32 <v>` / `f f32 <v>` | New exact search. |
| `f <v>` | Refilter hits with the previous search type. |
| `s [path]` | Snapshot baseline; the next `u` / `+` / `-` compares against it. |
| `u` / `+` / `-` `[i32\|f32]` | Unchanged / increased / decreased. The optional type overrides the hit type. Later calls compare against the last seen value. |
| `d <idx\|0xaddr>` | Dump 128 bytes around a hit or address (u64, pointer, i32/f32/f64). |
| `x <addr>` | Dump 128 bytes at an address. |
| `b <addr>` | Set the base anchor used by `p +off`. |
| `p [i32\|f32\|f64] <addr\|+off> <val>` | Write i32, f32, or f64. Without a type, decimal floats (`.` or exponent) are f64 and everything else is i32; hex literals count as i32. |
| `w [i32\|f32\|f64] <v>` | Write to all hits. Without a type, uses the current hit type (i32 or f32). |
| `q` | Quit. |

`f <v>` refilters; use `f i32 <v>` or `f f32 <v>` to start a new search. `f32` compares raw bits. Snapshot filters use the last search type (signed i32 if none); pass `i32` or `f32` after `u` / `+` / `-` to override.

## Example

```text
$ ./build/untag com.example.app
package com.example.app -> pid 12345
> f i32 100
hits: 1
  [0] 0x7f3c1a2b4000
> b 0x7f3c1a2b3f9c
base=0x7f3c1a2b3f9c
> p +4 200
p 0x7f3c1a2b4000 <- i32 200  (4/4)
> w 500
wrote 1/1
> q
```

## Notes

- Searches cover 4-byte aligned words in anonymous `rw-p` mappings; `x` and `d` only read anonymous `rw-p` ranges.
- The probe binary is ARM64; on devices with 32-bit compat it can also inspect 32-bit target processes. On those targets, `d`'s 8-byte pointer view is not a native pointer layout.
- `p` and `w` write i32, f32, or f64; `w` defaults to the current hit type.
- New searches and the first snapshot filter are capped by `--max-hits`; later filters only shrink the hit set.
- Snapshot files default to `$TMPDIR`, `/data/local/tmp`, `/tmp`, or the current directory, and are not deleted automatically.
- No freeze loop, GUI, hooks, anti-detection, symbols, disassembly, or pointer-chain scanning.

## Development

```sh
make test          # regression suite
make test-asan     # ASan/UBSan; leaves build/ instrumented
make test-proc-mem # force /proc/<pid>/mem; leaves build/ forced
```

Run `make clean && make` afterwards to restore a normal build.

## License

MIT. See [LICENSE](LICENSE).
