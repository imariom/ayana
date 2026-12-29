#pragma once

#include "ayana/core/Types.h"

#include <algorithm>
#include <bit>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Messages between computers (D-398): numbers in little-endian order, whatever the processor, and lengths that are checked.

namespace ayana::net {

class Writer {
public:
    template <class T>
        requires std::is_unsigned_v<T>
    void number(T v) {
        for (usize i = 0; i < sizeof(T); ++i) m_bytes.push_back(static_cast<u8>(static_cast<u64>(v) >> (8 * i)));
    }
    // Small ones take fewer bytes: 1 up to 127, 2 up to 16383.
    void count(u64 v) {
        for (; v >= 0x80; v >>= 7) m_bytes.push_back(static_cast<u8>(v | 0x80));
        m_bytes.push_back(static_cast<u8>(v));
    }
    void real(f32 v) { number(std::bit_cast<u32>(v)); }
    void text(std::string_view s) {
        count(s.size());
        m_bytes.insert(m_bytes.end(), s.begin(), s.end());
    }
    void bytes(std::span<const u8> b) { m_bytes.insert(m_bytes.end(), b.begin(), b.end()); }

    const std::vector<u8>& data() const { return m_bytes; }
    usize size() const { return m_bytes.size(); }
    void clear() { m_bytes.clear(); }

private:
    std::vector<u8> m_bytes;
};

// Reads what a Writer wrote. What it's given may be broken, or made to break something: past the end, or with a length that can't be, it
// gives zeros and ok() is false from then on. It never reads outside the message.
class Reader {
public:
    explicit Reader(std::span<const u8> bytes) : m_bytes(bytes) {}

    template <class T>
        requires std::is_unsigned_v<T>
    T number() {
        if (!has(sizeof(T))) return 0;
        u64 v = 0;
        for (usize i = 0; i < sizeof(T); ++i) v |= static_cast<u64>(m_bytes[m_at++]) << (8 * i);
        return static_cast<T>(v);
    }
    u64 count() {
        u64 v = 0;
        for (u32 shift = 0; shift < 64; shift += 7) {
            const u8 b = number<u8>();
            v |= static_cast<u64>(b & 0x7f) << shift;
            if (!(b & 0x80)) return m_ok ? v : 0;
        }
        m_ok = false; // longer than any number
        return 0;
    }
    f32 real() { return std::bit_cast<f32>(number<u32>()); }
    std::string text(usize longest) {
        const u64 n = count();
        if (n > longest) m_ok = false;
        if (!m_ok || !has(static_cast<usize>(n))) return {};
        std::string s(m_bytes.begin() + static_cast<std::ptrdiff_t>(m_at), m_bytes.begin() + static_cast<std::ptrdiff_t>(m_at + n));
        m_at += static_cast<usize>(n);
        return s;
    }
    std::span<const u8> bytes(usize n) {
        if (!has(n)) return {};
        const std::span<const u8> part = m_bytes.subspan(m_at, n);
        m_at += n;
        return part;
    }

    bool ok() const { return m_ok; }
    usize left() const { return m_ok ? m_bytes.size() - m_at : 0; }
    // Whether it was read to its end, and nothing was wrong.
    bool done() const { return m_ok && m_at == m_bytes.size(); }

private:
    bool has(usize n) {
        if (!m_ok || m_bytes.size() - m_at < n) m_ok = false;
        return m_ok;
    }
    std::span<const u8> m_bytes;
    usize m_at = 0;
    bool m_ok = true;
};

} // namespace ayana::net
