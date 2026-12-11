# untag

[English](../../README.md) | 简体中文

一个 Android ARM64 用户态内存探针。在运行中的进程里找值、收窄命中、看地址附近的槽位，然后按 base + 偏移直接写。

> 只对你拥有或明确获准检查的进程和设备使用。它会写目标进程内存，可能让目标崩溃或把数据写坏。

## 环境要求

- Android ARM64，Android 6.0（API 23）及以上。
- root，或者其他能 attach 目标进程的权限。
- 能读 `/proc/<pid>/maps`；`process_vm_readv` / `process_vm_writev` 被拦时会退到 `/proc/<pid>/mem`。
- 编译需要 `clang`（Termux 或 Android NDK）。

## 构建

```sh
git clone https://github.com/Prslc/untag.git
cd untag
make
# 或者
mkdir -p build
clang -O2 -Wall -Wextra src/*.c -o build/untag
```

`make` 把二进制写到 `build/untag`，`.o` 放在 `build/obj`。

NDK 交叉编译：

```sh
make CC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android23-clang
```

## 运行

```sh
./build/untag [--lib 子串]... [--max-hits N] <包名|pid>
```

- 纯数字参数：按 pid。
- 其他参数：精确匹配 `/proc` 的 cmdline。匹配到多个进程时，`--lib` 会优先选 maps 里包含该子串的那个；不传就取第一个并打印警告。
- `--max-hits N` 限制新搜索和首次快照比对（默认 4,194,304，`0` 表示不限制）。超过上限时报错退出，不保留不完整的命中列表。

交叉编译后推到设备上，从 root shell 运行：

```sh
adb push build/untag /data/local/tmp/untag
adb shell
su
/data/local/tmp/untag <包名|pid>
```

## 命令

| 命令 | 说明 |
| --- | --- |
| `f i32 <v>` / `f f32 <v>` | 新搜索。 |
| `f <v>` | 沿用上次类型复筛。 |
| `s [路径]` | 存快照基线；下一次 `u` / `+` / `-` 和它比。 |
| `u` / `+` / `-` `[i32\|f32]` | 未变 / 变大 / 变小；可指定类型覆盖当前命中类型；之后和上次看到的值比。 |
| `d <idx\|0xaddr>` | 看某个命中或地址附近 128 字节（u64、指针、i32/f32/f64）。 |
| `x <addr>` | 看指定地址附近 128 字节。 |
| `b <addr>` | 设基址锚点，供 `p +off` 使用。 |
| `p [i32\|f32\|f64] <addr\|+off> <val>` | 写 i32、f32 或 f64；不写类型时，带小数点或指数的按 f64，其余按 i32（十六进制也算 i32）。 |
| `w [i32\|f32\|f64] <v>` | 写所有命中；不指定类型时沿用当前命中类型（i32 或 f32）。 |
| `q` | 退出。 |

`f <v>` 是复筛；要从头搜用 `f i32 <v>` 或 `f f32 <v>`。f32 按原始位模式比较。快照过滤沿用上次搜索类型（没有就按有符号 i32）；在 `u` / `+` / `-` 后面加 `i32` 或 `f32` 可以覆盖。

## 示例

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

## 注意

- 搜索覆盖匿名 `rw-p` 段里按 4 字节对齐的值；`x` / `d` 只读匿名 `rw-p` 段。
- 探针二进制是 ARM64；设备带 32 位兼容层时，也能读 32 位目标进程。这类目标上，`d` 的 8 字节指针视图不是原生指针布局。
- `p` 和 `w` 都可以写 i32 / f32 / f64；`w` 默认沿用当前命中类型。
- 新搜索和首次快照过滤受 `--max-hits` 限制；后续过滤只会缩小命中集。
- 快照默认放在 `$TMPDIR`、`/data/local/tmp`、`/tmp` 或当前目录，不会自动删除。
- 不做冻结循环、GUI、hook、反检测、符号解析、反汇编或指针链扫描。

## 开发

```sh
make test          # 回归测试
make test-asan     # ASan/UBSan；构建会保持 instrumented
make test-proc-mem # 强制 /proc/<pid>/mem；构建会保持 forced
```

之后用 `make clean && make` 恢复普通构建。

## 许可证

MIT，见 [LICENSE](../../LICENSE)。
