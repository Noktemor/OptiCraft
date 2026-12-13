#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// A light propagation frontier that can be resumed on the owning world thread.
// Nodes hold chunk coordinates and a local voxel index, NOT Chunk* pointers:
// chunks can be evicted between frames, so every node must be resolved again.
// This queue is suitable for monotone propagation (newly arrived chunks), not
// destructive skylight/block-light rebuilds, which require a staged transaction.
class Resumable_Light_BFS {
public:
    struct Node {
        int32_t cx = 0, cy = 0, cz = 0;
        uint16_t voxel = 0;
        uint8_t level = 0;
    };

    void push(Node node) { m_nodes.push_back(node); }
    [[nodiscard]] bool empty() const noexcept { return m_head == m_nodes.size(); }
    [[nodiscard]] size_t pending() const noexcept { return m_nodes.size() - m_head; }
    void clear() { m_nodes.clear(); m_head = 0; }

    // process(node, enqueue) must re-resolve the node's chunk and validate the
    // stored level before visiting neighbours; called only by the owner thread.
    // The deadline is SOFT: a single callback is never interrupted, and the
    // clock is checked every 32 nodes to keep the hot loop inexpensive.
    template<class Process>
    size_t drain(size_t max_nodes, std::chrono::steady_clock::time_point deadline,
                 Process&& process) {
        size_t visited = 0;
        while (!empty() && visited < max_nodes) {
            const Node current = m_nodes[m_head++]; // copy: enqueue may reallocate
            process(current, [this](Node other) { push(other); });
            ++visited;
            if ((visited & 31u) == 0 && std::chrono::steady_clock::now() >= deadline) break;
        }
        if (empty()) {
            clear();
        } else if (m_head >= 16384 && m_head * 2 >= m_nodes.size()) {
            m_nodes.erase(m_nodes.begin(), m_nodes.begin() + static_cast<std::ptrdiff_t>(m_head));
            m_head = 0;
        }
        return visited;
    }
private:
    std::vector<Node> m_nodes;
    size_t m_head = 0;
};
