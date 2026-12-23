#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstddef>
#include <vector>
namespace River_Detail {
template<bool CacheWord> class Index_Bitset_Min_Queue {
public:
    explicit Index_Bitset_Min_Queue(size_t count)
        : m_words0((count + 63) / 64, 0),
          m_words1((m_words0.size() + 63) / 64, 0),
          m_words2((m_words1.size() + 63) / 64, 0) {}

    bool empty() const { return m_top == 0; }

    void push(int index) {
        const size_t word0 = static_cast<size_t>(index) >> 6;
        const uint64_t bit0 = uint64_t{1} << (static_cast<unsigned>(index) & 63u);
        if (m_words0[word0] & bit0) return; // cells are unique; defensive against duplicates
        const bool was_empty0 = m_words0[word0] == 0;
        m_words0[word0] |= bit0;
        if (!was_empty0) return;
        if constexpr(CacheWord) m_minWord=std::min(m_minWord,word0);

        const size_t word1 = word0 >> 6;
        const uint64_t bit1 = uint64_t{1} << (word0 & 63u);
        const bool was_empty1 = m_words1[word1] == 0;
        m_words1[word1] |= bit1;
        if (!was_empty1) return;

        const size_t word2 = word1 >> 6;
        const uint64_t bit2 = uint64_t{1} << (word1 & 63u);
        const bool was_empty2 = m_words2[word2] == 0;
        m_words2[word2] |= bit2;
        if (was_empty2) m_top |= uint64_t{1} << word2;
    }

    int pop_min() {
        if constexpr(!CacheWord){
        const size_t word2 = static_cast<size_t>(std::countr_zero(m_top));
        const size_t word1 = word2 * 64 + static_cast<size_t>(std::countr_zero(m_words2[word2]));
        const size_t word0 = word1 * 64 + static_cast<size_t>(std::countr_zero(m_words1[word1]));
        const unsigned bit0_index = std::countr_zero(m_words0[word0]);
        const int result = static_cast<int>(word0 * 64 + bit0_index);
        m_words0[word0] &= ~(uint64_t{1} << bit0_index);
        if (m_words0[word0] != 0) return result;

        m_words1[word1] &= ~(uint64_t{1} << (word0 & 63u));
        if (m_words1[word1] != 0) return result;

        m_words2[word2] &= ~(uint64_t{1} << (word1 & 63u));
        if (m_words2[word2] == 0) m_top &= ~(uint64_t{1} << word2);
        return result;
        }
        size_t word0;
        if constexpr(CacheWord)word0=m_minWord;
        else word0=locate();
        const unsigned bit0_index=std::countr_zero(m_words0[word0]);
        const int result=static_cast<int>(word0*64+bit0_index);
        m_words0[word0]&=m_words0[word0]-1;
        if(m_words0[word0]!=0)return result;
        const size_t word1=word0>>6,word2=word1>>6;
        m_words1[word1]&=~(uint64_t{1}<<(word0&63u));
        if(m_words1[word1]==0){
            m_words2[word2]&=~(uint64_t{1}<<(word1&63u));
            if(m_words2[word2]==0)m_top&=~(uint64_t{1}<<word2);
        }
        if constexpr(CacheWord)m_minWord=m_top?locate():SIZE_MAX;
        return result;
    }

private:
    size_t locate()const noexcept{
        const size_t word2=static_cast<size_t>(std::countr_zero(m_top));
        const size_t word1=word2*64+static_cast<size_t>(std::countr_zero(m_words2[word2]));
        return word1*64+static_cast<size_t>(std::countr_zero(m_words1[word1]));
    }
    size_t m_minWord=SIZE_MAX;
    std::vector<uint64_t> m_words0;
    std::vector<uint64_t> m_words1;
    std::vector<uint64_t> m_words2;
    uint64_t m_top = 0; // current workload has fewer than 64 words at level 2
};
}
