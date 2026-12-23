#pragma once
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <utility>

// One live heap entry per key. Earlier deadlines replace the old entry in place;
// equal deadlines retain insertion order. Single owner, no locking.
template<class Key, class Hash>
class Indexed_Deadline_Queue {
public:
    struct Entry {
        std::uint64_t due, sequence;
        Key position;
    };
    Indexed_Deadline_Queue() = default;
    // The nodes hold pointers to their own map values (stable across rehash).
    // Never copy/move the queue without rebuilding those links.
    Indexed_Deadline_Queue(const Indexed_Deadline_Queue&) = delete;
    Indexed_Deadline_Queue& operator=(const Indexed_Deadline_Queue&) = delete;
    bool empty() const { return m_heap.empty(); }
    std::size_t size() const { return m_heap.size(); }
    const Entry& top() const { return m_heap.front().entry; }
    void clear() { m_heap.clear(); m_index.clear(); }
    bool schedule(const Key& key, std::uint64_t due, std::uint64_t sequence) {
        const auto index = m_heap.size();
        auto [it, inserted] = m_index.try_emplace(key, index);
        if (!inserted) {
            const auto existing = it->second;
            if (m_heap[existing].entry.due <= due) return false;
            m_heap[existing].entry.due = due;
            m_heap[existing].entry.sequence = sequence;
            sift_up(existing);
            return true;
        }
        try { m_heap.push_back({{due, sequence, key}, &it->second}); }
        catch (...) { m_index.erase(it); throw; }
        sift_up(index);
        return true;
    }
    // Re-key an existing head in either direction. No allocation.
    bool replace_deadline(const Key& key,std::uint64_t due,std::uint64_t sequence) noexcept {
        const auto it=m_index.find(key);if(it==m_index.end())return false;
        const auto i=it->second;
        if(m_heap[i].entry.due==due&&m_heap[i].entry.sequence==sequence)return true;
        m_heap[i].entry.due=due;m_heap[i].entry.sequence=sequence;
        if(i&&earlier(m_heap[i],m_heap[(i-1)/2]))sift_up(i);else sift_down(i);
        return true;
    }
    bool erase(const Key& key) noexcept {
        const auto it=m_index.find(key);if(it==m_index.end())return false;
        remove_at(it->second);return true;
    }
    Entry pop() {return remove_at(0);}
    std::size_t payload_bytes()const noexcept {
        return m_heap.capacity()*sizeof(Node)+m_index.bucket_count()*sizeof(void*)+
            m_index.size()*sizeof(typename decltype(m_index)::value_type);
    }

private:
    struct Node { Entry entry; std::size_t* index; };
    static bool earlier(const Node& a, const Node& b) {
        return a.entry.due != b.entry.due ? a.entry.due < b.entry.due : a.entry.sequence < b.entry.sequence;
    }
    void sift_up(std::size_t i) {
        if (!i || !earlier(m_heap[i], m_heap[(i - 1) / 2])) return;
        Node entry = std::move(m_heap[i]);
        while (i) {
            const auto parent = (i - 1) / 2;
            if (!earlier(entry, m_heap[parent])) break;
            m_heap[i] = std::move(m_heap[parent]);
            *m_heap[i].index = i;
            i = parent;
        }
        m_heap[i] = std::move(entry);
        *m_heap[i].index = i;
    }
    void sift_down(std::size_t i) noexcept {
        Node entry=std::move(m_heap[i]);
        for (;;) {
            const auto left=i*2+1;
            if(left>=m_heap.size())break;
            auto best=left;
            if(left+1<m_heap.size()&&earlier(m_heap[left+1],m_heap[left]))++best;
            if(!earlier(m_heap[best],entry))break;
            m_heap[i]=std::move(m_heap[best]);*m_heap[i].index=i;i=best;
        }
        m_heap[i]=std::move(entry);*m_heap[i].index=i;
    }
    Entry remove_at(std::size_t i) {
        const Entry result=m_heap[i].entry;
        m_index.erase(result.position);
        if(i==m_heap.size()-1){m_heap.pop_back();return result;}
        m_heap[i]=std::move(m_heap.back());m_heap.pop_back();*m_heap[i].index=i;
        if(i&&earlier(m_heap[i],m_heap[(i-1)/2]))sift_up(i);else sift_down(i);
        return result;
    }
    std::vector<Node> m_heap;
    std::unordered_map<Key, std::size_t, Hash> m_index;
};
