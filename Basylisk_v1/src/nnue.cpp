#include "nnue.h"

#include "filepath.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <type_traits>
#include <vector>

namespace NNUE {
namespace {

// Nagłówek i sumy kontrolne plików .nnue (identyczne jak w Stockfishu 12-15).
constexpr uint32_t kVersion = 0x7AF32F16u;
constexpr uint32_t kFeatureTransformerHash = 0x5D69D7B8u;
constexpr uint32_t kNetworkHash = 0x63337156u;

constexpr int kInputDimensions = 41024;              // 64 * 641 cech HalfKP
constexpr int kHalfDimensions = 256;
constexpr int kTransformedDimensions = kHalfDimensions * 2;
constexpr int kHiddenDimensions = 32;
constexpr int kWeightScaleBits = 6;
constexpr int kFvScale = 16;
constexpr int kPawnValueEg = 208;                    // jednostki wewnętrzne na pionka

// Offsety cech HalfKP: własne bierki używają bloku "białego", przeciwnika "czarnego".
constexpr int kOwnPieceSquare[PIECE_TYPE_NB] = { 1, 129, 257, 385, 513, 641 };
constexpr int kOpponentPieceSquare[PIECE_TYPE_NB] = { 65, 193, 321, 449, 577, 705 };

struct Network {
    std::vector<int16_t> featureBias;      // kHalfDimensions
    std::vector<int16_t> featureWeight;    // kInputDimensions * kHalfDimensions
    std::vector<int32_t> hidden1Bias;      // kHiddenDimensions
    std::vector<int8_t> hidden1Weight;     // kHiddenDimensions * kTransformedDimensions
    std::vector<int32_t> hidden2Bias;
    std::vector<int8_t> hidden2Weight;     // kHiddenDimensions * kHiddenDimensions
    int32_t outputBias = 0;
    std::vector<int8_t> outputWeight;      // kHiddenDimensions
};

Network network;
bool networkLoaded = false;
std::string networkFile;
std::string networkError = "not loaded";

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& data) : data(data) {}

    template <typename T>
    bool read(T& value) {
        static_assert(std::is_integral<T>::value, "only integral types");
        if (offset + sizeof(T) > data.size())
            return false;
        using Unsigned = std::make_unsigned_t<T>;
        Unsigned raw = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i)
            raw |= Unsigned(data[offset + i]) << (8 * i);
        std::memcpy(&value, &raw, sizeof(T));
        offset += sizeof(T);
        return true;
    }

    template <typename T>
    bool read_array(std::vector<T>& values, std::size_t count) {
        values.resize(count);
        for (std::size_t i = 0; i < count; ++i)
            if (!read(values[i]))
                return false;
        return true;
    }

    bool read_text(std::string& text, std::size_t count) {
        if (offset + count > data.size())
            return false;
        text.assign(reinterpret_cast<const char*>(data.data() + offset), count);
        offset += count;
        return true;
    }

    bool at_end() const { return offset == data.size(); }

private:
    const std::vector<uint8_t>& data;
    std::size_t offset = 0;
};

bool read_file(const std::string& path, std::vector<uint8_t>& data) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0)
        return false;
    file.seekg(0, std::ios::beg);
    data.resize(static_cast<std::size_t>(size));
    file.read(reinterpret_cast<char*>(data.data()), size);
    return static_cast<std::streamoff>(file.gcount()) == size;
}

bool parse_network(const std::vector<uint8_t>& data) {
    Reader reader(data);

    uint32_t version = 0;
    uint32_t hash = 0;
    uint32_t descriptionSize = 0;
    if (!reader.read(version) || !reader.read(hash) || !reader.read(descriptionSize))
        return false;
    if (version != kVersion) {
        networkError = "unsupported .nnue version";
        return false;
    }
    if (descriptionSize == 0 || descriptionSize > 4096)
        return false;

    std::string architecture;
    if (!reader.read_text(architecture, descriptionSize))
        return false;
    if (architecture.rfind("Features=HalfKP(Friend)[41024->256x2]", 0) != 0) {
        networkError = "unsupported network architecture";
        return false;
    }

    uint32_t featureHash = 0;
    if (!reader.read(featureHash) || featureHash != kFeatureTransformerHash) {
        networkError = "unexpected feature transformer hash";
        return false;
    }
    if (!reader.read_array(network.featureBias, kHalfDimensions)
        || !reader.read_array(network.featureWeight,
                              static_cast<std::size_t>(kInputDimensions) * kHalfDimensions))
        return false;

    uint32_t networkHash = 0;
    if (!reader.read(networkHash) || networkHash != kNetworkHash) {
        networkError = "unexpected network hash";
        return false;
    }
    if (!reader.read_array(network.hidden1Bias, kHiddenDimensions)
        || !reader.read_array(network.hidden1Weight,
                              static_cast<std::size_t>(kHiddenDimensions) * kTransformedDimensions)
        || !reader.read_array(network.hidden2Bias, kHiddenDimensions)
        || !reader.read_array(network.hidden2Weight,
                              static_cast<std::size_t>(kHiddenDimensions) * kHiddenDimensions)
        || !reader.read(network.outputBias)
        || !reader.read_array(network.outputWeight, kHiddenDimensions))
        return false;

    if (!reader.at_end()) {
        networkError = "trailing data in network file";
        return false;
    }
    return true;
}

// Akumulator cech jednej perspektywy: bias + wiersze aktywnych cech.
void accumulate(const Position& pos, Color perspective, int16_t* accumulator) {
    std::copy(network.featureBias.begin(), network.featureBias.end(), accumulator);

    const Square kingSquare = pos.king_square(perspective);
    if (kingSquare < 0 || kingSquare >= SQUARE_NB)
        return;

    const int flip = perspective == WHITE ? 0 : 63;
    const int king = kingSquare ^ flip;

    for (Square square = 0; square < SQUARE_NB; ++square) {
        const Piece piece = pos.piece_on(square);
        if (piece == NO_PIECE || piece_type(piece) == KING)
            continue;
        const int pieceSquare = piece_color(piece) == perspective
            ? kOwnPieceSquare[piece_type(piece)]
            : kOpponentPieceSquare[piece_type(piece)];
        const int index = (square ^ flip) + pieceSquare + 641 * king;
        const int16_t* row = &network.featureWeight[static_cast<std::size_t>(index) * kHalfDimensions];
        for (int j = 0; j < kHalfDimensions; ++j)
            accumulator[j] = static_cast<int16_t>(
                static_cast<uint16_t>(accumulator[j]) + static_cast<uint16_t>(row[j]));
    }
}

void hidden_layer(const int8_t* weights, const int32_t* biases, const uint8_t* input,
                  int inputs, int outputs, uint8_t* output) {
    for (int i = 0; i < outputs; ++i) {
        int32_t sum = biases[i];
        const int8_t* row = weights + static_cast<std::size_t>(i) * inputs;
        for (int j = 0; j < inputs; ++j)
            sum += row[j] * input[j];
        output[i] = static_cast<uint8_t>(std::clamp(sum >> kWeightScaleBits, 0, 127));
    }
}

} // namespace

bool load_network(const std::string& filename) {
    networkLoaded = false;
    networkFile = filename;
    networkError = "not loaded";

    const std::string path = FilePath::resolve(filename);
    std::vector<uint8_t> data;
    if (!read_file(path, data)) {
        networkError = "cannot open " + path;
        return false;
    }
    if (!parse_network(data)) {
        if (networkError == "not loaded")
            networkError = "invalid network file " + path;
        return false;
    }

    networkFile = path;
    networkLoaded = true;
    networkError.clear();
    return true;
}

bool is_loaded() { return networkLoaded; }

const std::string& loaded_file() { return networkFile; }

std::string status() {
    if (networkLoaded)
        return networkFile + " loaded (HalfKP 256x2-32-32)";
    return networkFile + " disabled: " + networkError;
}

int evaluate_internal(const Position& pos) {
    if (!networkLoaded)
        return 0;

    uint8_t transformed[kTransformedDimensions];
    int16_t accumulator[kHalfDimensions];
    const Color perspectives[2] = { pos.side_to_move(), ~pos.side_to_move() };
    for (int p = 0; p < 2; ++p) {
        accumulate(pos, perspectives[p], accumulator);
        for (int j = 0; j < kHalfDimensions; ++j)
            transformed[p * kHalfDimensions + j] =
                static_cast<uint8_t>(std::clamp<int>(accumulator[j], 0, 127));
    }

    uint8_t hidden1[kHiddenDimensions];
    hidden_layer(network.hidden1Weight.data(), network.hidden1Bias.data(), transformed,
                 kTransformedDimensions, kHiddenDimensions, hidden1);

    uint8_t hidden2[kHiddenDimensions];
    hidden_layer(network.hidden2Weight.data(), network.hidden2Bias.data(), hidden1,
                 kHiddenDimensions, kHiddenDimensions, hidden2);

    int32_t output = network.outputBias;
    for (int j = 0; j < kHiddenDimensions; ++j)
        output += network.outputWeight[j] * hidden2[j];

    return output / kFvScale;
}

int evaluate(const Position& pos) {
    return evaluate_internal(pos) * 100 / kPawnValueEg;
}

} // namespace NNUE
