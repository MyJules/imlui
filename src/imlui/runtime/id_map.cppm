// IdMap: a hash map from 64-bit ids (table addresses, ImGui IDs) to values, for the renderer's per-container memos
// (the children memo, the culling memo), looked up on every walk over a container's children, a few thousand times a
// frame on a big page. std::unordered_map hashes a key byte by byte (FNV-1a in the MSVC STL) and keeps each entry in
// a node of its own; this one is open addressing with linear probing over one array (a multiplicative hash of the key,
// at most half full), so a lookup is a multiply and, mostly, one cache line (on the `nested` bench, ~1.5% of a frame
// against std::unordered_map). Like any open-addressing table, an insertion or an erasure may move every value: don't
// keep a reference to a value across one (store a std::unique_ptr when values must stay put).
//
// It gives memory back: once erase() or eraseIf() leaves it at most an eighth full, the slots shrink to the smallest
// power of two (at least minCapacity) that holds what is left at most half full, so a map that held a huge page keeps
// no peak slot array once the page is gone. The eighth keeps it from thrashing: after a shrink or a grow it is at least
// a quarter full, so it must lose half its entries before it shrinks again.
export module imlui.runtime.id_map;

import std;

export namespace imlui {

template <class V>
class IdMap {
public:
    /// The value of `key`, or nullptr.
    [[nodiscard]] V* find(std::uint64_t key) {
        if (m_size == 0) return nullptr;
        for (std::size_t i = slotOf(key);; i = (i + 1) & m_mask) {
            Slot& s = m_slots[i];
            if (!s.used) return nullptr;
            if (s.key == key) return &s.value;
        }
    }
    [[nodiscard]] const V* find(std::uint64_t key) const { return const_cast<IdMap*>(this)->find(key); }

    /// The value of `key`, a default-constructed one inserted if there was none (which may move every value).
    V& operator[](std::uint64_t key) {
        if ((m_size + 1) * 2 > m_slots.size()) grow();
        for (std::size_t i = slotOf(key);; i = (i + 1) & m_mask) {
            Slot& s = m_slots[i];
            if (!s.used) {
                s.used = true;
                s.key = key;
                s.value = V{};
                ++m_size;
                return s.value;
            }
            if (s.key == key) return s.value;
        }
    }

    /// Removes `key` (and its value), if present.
    void erase(std::uint64_t key) {
        if (m_size == 0) return;
        std::size_t i = slotOf(key);
        for (;; i = (i + 1) & m_mask) {
            if (!m_slots[i].used) return;
            if (m_slots[i].key == key) break;
        }
        // Backward-shift deletion: the entries after it in its run move up into the hole when their own slot allows,
        // so every key stays reachable from its slot without tombstones.
        for (std::size_t j = i;;) {
            j = (j + 1) & m_mask;
            if (!m_slots[j].used) break;
            const std::size_t home = slotOf(m_slots[j].key);
            // j's entry may fill the hole at i unless its home lies cyclically in (i, j].
            if (i <= j ? (i < home && home <= j) : (i < home || home <= j)) continue;
            m_slots[i].key = m_slots[j].key;
            m_slots[i].value = std::move(m_slots[j].value);
            i = j;
        }
        m_slots[i].used = false;
        m_slots[i].value = V{};
        --m_size;
        if (sparse()) rehash(fittedCapacity());
    }

    /// Removes every entry for which pred(key, value) holds (called once per entry), and shrinks the slots when few
    /// are left.
    template <class Pred>
    void eraseIf(Pred pred) {
        std::size_t erased = 0;
        for (Slot& s : m_slots)
            if (s.used && pred(s.key, std::as_const(s.value))) {
                // Freed now, the rest rehashed below: a hole would cut the probe runs that pass it.
                s.used = false;
                s.value = V{};
                ++erased;
            }
        if (erased == 0) return;
        m_size -= erased;
        rehash(sparse() ? fittedCapacity() : m_slots.size());
    }

    /// Calls f(key, value) for every entry.
    template <class F>
    void forEach(F f) {
        for (Slot& s : m_slots)
            if (s.used) f(s.key, s.value);
    }

    void clear() {
        m_slots.clear();
        m_mask = 0;
        m_size = 0;
    }
    [[nodiscard]] std::size_t size() const { return m_size; }
    [[nodiscard]] bool empty() const { return m_size == 0; }
    /// The slots (a power of two, 0 before the first insertion): it holds at most half as many entries.
    [[nodiscard]] std::size_t capacity() const { return m_slots.size(); }
    /// The bytes of the slots, the values' own allocations (a std::unique_ptr's object) not included.
    [[nodiscard]] std::size_t bytes() const { return m_slots.capacity() * sizeof(Slot); }

    /// The fewest slots it shrinks to.
    static constexpr std::size_t minCapacity = 16;

private:
    struct Slot {
        std::uint64_t key = 0;
        bool used = false;
        V value{};
    };

    [[nodiscard]] std::size_t slotOf(std::uint64_t key) const {
        // Fibonacci hashing: the multiply spreads every bit of the key into the high bits, which pick the slot.
        const std::uint64_t h = (key ^ (key >> 32)) * 0x9E3779B97F4A7C15ull;
        return static_cast<std::size_t>(h >> 32) & m_mask;
    }

    void place(std::uint64_t key, V&& value) {
        std::size_t i = slotOf(key);
        while (m_slots[i].used)
            i = (i + 1) & m_mask;
        m_slots[i].used = true;
        m_slots[i].key = key;
        m_slots[i].value = std::move(value);
        ++m_size;
    }

    void grow() { rehash(m_slots.empty() ? minCapacity : m_slots.size() * 2); }

    /// At most an eighth full, above the smallest size: shrink.
    [[nodiscard]] bool sparse() const { return m_slots.size() > minCapacity && m_size * 8 <= m_slots.size(); }

    /// The fewest slots that hold the entries with room for one more before grow(): the next power of two at or above
    /// 2 * (size + 1), at least minCapacity.
    [[nodiscard]] std::size_t fittedCapacity() const { return std::max(minCapacity, std::bit_ceil(2 * (m_size + 1))); }

    /// Moves the entries into `capacity` slots (a power of two that holds them at most half full).
    void rehash(std::size_t capacity) {
        std::vector<Slot> old = std::exchange(m_slots, std::vector<Slot>(capacity));
        m_mask = capacity - 1;
        m_size = 0;
        for (Slot& s : old)
            if (s.used) place(s.key, std::move(s.value));
    }

    std::vector<Slot> m_slots;
    std::size_t m_mask = 0;
    std::size_t m_size = 0;
};

} // namespace imlui
