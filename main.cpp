#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Формат файла .huff:
//   [4 bytes]         магия "HUFF"
//   [8 bytes]         totalBits  (uint64_t) — точное число бит данных (без padding)
//   [256 * 4 bytes]   таблица частот (int32_t на каждый байт 0..255)
//   [N bytes]         сжатые биты

static constexpr char MAGIC[4] = {'H', 'U', 'F', 'F'};

struct Node {
    uint8_t letter = 0;
    int frequency = 0;
    std::shared_ptr<Node> left;
    std::shared_ptr<Node> right;

    Node(uint8_t b, int f) : letter(b), frequency(f) {}
    Node(std::shared_ptr<Node> l, std::shared_ptr<Node> r)
        : frequency(l->frequency + r->frequency),
          left(std::move(l)), right(std::move(r)) {}

    [[nodiscard]] bool isLeaf() const { return !left && !right; }
};

using NodePtr = std::shared_ptr<Node>;

struct Compare {
    bool operator()(const NodePtr& a, const NodePtr& b) const {
        return a->frequency > b->frequency;
    }
};

NodePtr buildTree(const std::array<int, 256>& freq) {
    std::priority_queue<NodePtr, std::vector<NodePtr>, Compare> pq;

    for (int i = 0; i < 256; ++i) {
        if (freq[i] > 0)
            pq.push(std::make_shared<Node>(static_cast<uint8_t>(i), freq[i]));
    }

    if (pq.empty()) return nullptr;

    while (pq.size() > 1) {
        auto left  = pq.top(); pq.pop();
        auto right = pq.top(); pq.pop();
        pq.push(std::make_shared<Node>(left, right));
    }

    return pq.top();
}

void buildCodes(const NodePtr& node, const std::string& prefix,
                std::array<std::string, 256>& codes) {
    if (!node) return;
    if (node->isLeaf()) {
        codes[node->letter] = prefix;
        return;
    }
    buildCodes(node->left,  prefix + "0", codes);
    buildCodes(node->right, prefix + "1", codes);
}

std::pair<std::vector<uint8_t>, size_t> encode(
    const std::vector<uint8_t>& data,
    const std::array<std::string, 256>& codes)
{
    std::vector<uint8_t> result;
    uint8_t currentByte = 0;
    int bitPos = 7;
    size_t totalBits = 0;

    for (uint8_t byte : data) {
        for (char bit : codes[byte]) {
            currentByte |= static_cast<uint8_t>((bit - '0') << bitPos);
            --bitPos;
            ++totalBits;
            if (bitPos < 0) {
                result.push_back(currentByte);
                currentByte = 0;
                bitPos = 7;
            }
        }
    }
    if (bitPos != 7)
        result.push_back(currentByte);

    return {result, totalBits};
}

std::vector<uint8_t> decode(const NodePtr& root,
                            const std::vector<uint8_t>& compressed,
                            size_t totalBits) noexcept(false)
{
    std::vector<uint8_t> result;
    if (!root) return result;

    if (root->isLeaf())
        return std::vector<uint8_t>(totalBits, root->letter);

    NodePtr current = root;
    size_t bitsRead = 0;

    for (uint8_t byte : compressed) {
        for (int bit = 7; bit >= 0 && bitsRead < totalBits; --bit, ++bitsRead) {
            current = ((byte >> bit) & 1) ? current->right : current->left;

            if (!current)
                throw std::runtime_error("Corrupt data: null node during traversal");

            if (current->isLeaf()) {
                result.push_back(current->letter);
                current = root;
            }
        }
    }

    if (current != root)
        throw std::runtime_error("Corrupt data: stream ended in the middle of a symbol");

    return result;
}

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file: " + path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>{}};
}

static void writeFile(const std::string& path, const std::vector<uint8_t>& data) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot write file: " + path);
    out.write(reinterpret_cast<const char*>(data.data()),
              static_cast<std::streamsize>(data.size()));
}

void compress(const std::string& inPath, const std::string& outPath) {
    std::vector<uint8_t> input = readFile(inPath);
    if (input.empty()) throw std::runtime_error("Input file is empty");

    std::array<int, 256> freq{};
    for (uint8_t b : input) freq[b]++;

    NodePtr root = buildTree(freq);

    std::array<std::string, 256> codes{};
    if (root->isLeaf())
        codes[root->letter] = "0";
    else
        buildCodes(root, "", codes);

    auto [compressed, totalBits] = encode(input, codes);

    std::ofstream out(outPath, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot write file: " + outPath);

    out.write(MAGIC, 4);

    auto tb = static_cast<uint64_t>(totalBits);
    out.write(reinterpret_cast<const char*>(&tb), 8);

    for (int f : freq) {
        auto f32 = static_cast<int32_t>(f);
        out.write(reinterpret_cast<const char*>(&f32), 4);
    }

    out.write(reinterpret_cast<const char*>(compressed.data()),
              static_cast<std::streamsize>(compressed.size()));

    size_t outSize = 4 + 8 + 256 * 4 + compressed.size();
    std::cout << "Compressed:   " << input.size() << " -> " << outSize << " bytes ("
              << (100.0 * static_cast<double>(outSize) / static_cast<double>(input.size()))
              << "%)\n";
}

void decompress(const std::string& inPath, const std::string& outPath) {
    std::ifstream in(inPath, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file: " + inPath);

    char magic[4];
    in.read(magic, 4);
    if (std::memcmp(magic, MAGIC, 4) != 0)
        throw std::runtime_error("Not a valid .huff file");

    uint64_t totalBits = 0;
    in.read(reinterpret_cast<char*>(&totalBits), 8);

    std::array<int, 256> freq{};
    for (int& f : freq) {
        int32_t f32 = 0;
        in.read(reinterpret_cast<char*>(&f32), 4);
        f = static_cast<int>(f32);
    }

    std::vector<uint8_t> compressed{
        std::istreambuf_iterator<char>(in),
        std::istreambuf_iterator<char>{}};

    NodePtr root = buildTree(freq);
    if (!root) throw std::runtime_error("Corrupt file: empty frequency table");

    std::vector<uint8_t> output = decode(root, compressed, static_cast<size_t>(totalBits));

    writeFile(outPath, output);

    std::cout << "Decompressed: " << compressed.size() << " -> " << output.size() << " bytes\n";
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage:\n"
                  << "  haffman -c <file>       — compress   → <file>.huff\n"
                  << "  haffman -d <file>.huff  — decompress → <file>\n";
        return 1;
    }

    const std::string flag   = argv[1];
    const std::string inPath = argv[2];

    try {
        if (flag == "-c") {
            compress(inPath, inPath + ".huff");
        } else if (flag == "-d") {
            const std::string ext = ".huff";
            if (inPath.size() <= ext.size() ||
                inPath.compare(inPath.size() - ext.size(), ext.size(), ext) != 0)
            {
                throw std::runtime_error("Expected a .huff file, got: " + inPath);
            }
            decompress(inPath, inPath.substr(0, inPath.size() - ext.size()));
        } else {
            std::cerr << "Unknown flag: " << flag << " (expected -c or -d)\n";
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
