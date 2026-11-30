#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

namespace vortex {

// Thrown for a missing, damaged or incompatible index file.
struct StorageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Builds a byte buffer of variable-length integers and strings.
class ByteWriter {
    std::string data;

public:
    void number(std::uint64_t value) {
        while (value >= 128) {
            data += static_cast<char>((value & 127) | 128);
            value >>= 7;
        }
        data += static_cast<char>(value);
    }
    void text(const std::string& s) {
        number(s.size());
        data += s;
    }
    const std::string& bytes() const { return data; }
};

// Reads what ByteWriter wrote. Every read is bounds-checked.
class ByteReader {
    const std::string& data;
    std::size_t at;

public:
    explicit ByteReader(const std::string& bytes, std::size_t start = 0) : data(bytes), at(start) {}
    std::uint64_t number() {
        std::uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at >= data.size()) throw StorageError("Index file ends too early.");
            auto byte = static_cast<unsigned char>(data[at++]);
            value |= static_cast<std::uint64_t>(byte & 127) << shift;
            if (!(byte & 128)) return value;
        }
        throw StorageError("Index file has a bad number.");
    }
    // A number that must not exceed limit.
    std::size_t bounded(std::uint64_t limit) {
        std::uint64_t value = number();
        if (value > limit) throw StorageError("Index file has an impossible value.");
        return static_cast<std::size_t>(value);
    }
    // A count of items that each take at least one more byte.
    std::size_t count() { return bounded(data.size() - at); }
    std::string text() {
        std::size_t length = count();
        std::string s = data.substr(at, length);
        at += length;
        return s;
    }
    bool finished() const { return at == data.size(); }
};

}  // namespace vortex
