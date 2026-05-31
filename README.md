# Huffman Compressor

Lossless file compressor and decompressor based on Huffman coding. Works with any binary data — text, images, executables, archives.

## Build

Requires CMake 3.15+ and a C++20 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Binary will be at `build/haffman`.

## Usage

```bash
# Compress — creates <file>.huff
./haffman -c photo.jpg

# Decompress — restores original file
./haffman -d photo.jpg.huff
```

## File format

Each `.huff` file contains a self-contained header so no external metadata is needed to decompress:

| Offset | Size | Description |
|--------|------|-------------|
| 0 | 4 bytes | Magic `HUFF` |
| 4 | 8 bytes | Total bit count (uint64_t) |
| 12 | 1024 bytes | Frequency table (256 × int32_t) |
| 1036 | N bytes | Compressed bit data |

The frequency table is enough to reconstruct the exact Huffman tree on decompression.

## How it works

1. Count byte frequencies in the input file
2. Build a min-heap from all unique bytes weighted by frequency
3. Repeatedly merge the two lowest-frequency nodes until one root remains
4. Assign binary codes: `0` for left branch, `1` for right branch
5. Encode the file bit by bit, pack into bytes, write with header

Bytes that appear more often get shorter codes; rare bytes get longer ones. The total bit count stored in the header lets the decoder ignore padding bits in the last byte.

## Limitations

- Compression ratio depends on input entropy — already-compressed files (zip, jpg, mp4) will not shrink further
- Files smaller than ~1 KB may grow due to the 1036-byte header overhead
