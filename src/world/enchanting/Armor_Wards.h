#pragma once

#include <algorithm>
#include <cstdint>

namespace Armor_Wards {
    enum class Source : uint8_t { Fire, Projectile, Blast };
    inline constexpr int max_rank=4,cap=20,denominator=25,epf_per_rank=2;

    constexpr int cap_epf(int epf) noexcept {return std::clamp(epf,0,cap);}

    // Preserve the old integer hit admission; only positive physical hits are scaled.
    constexpr int mitigate_round_up(int raw,int epf) noexcept {
        if(raw<=0)return 0;
        return int((int64_t(raw)*(denominator-cap_epf(epf))+denominator-1)/denominator);
    }

    // The two successive 1/25 modifiers for a physical shot with a ward
    // are rational. Avoid a binary-float epsilon turning 1 HP into 2 at
    // exact cap/boundary cases. Untagged/ordinary combat retains its old path.
    constexpr int mitigate_projectile_round_up(int raw,int armor_points,int total_epf) noexcept {
        if(raw<=0)return 0;
        const int armor=std::clamp(armor_points,0,denominator);
        constexpr int divisor=denominator*denominator;
        const auto numerator=int64_t(raw)*(denominator-armor)*(denominator-cap_epf(total_epf));
        return int((numerator+divisor-1)/divisor);
    }

    // One-HP contact fire would round back up forever. Accumulate fractions
    // of HP prevented, not inflicted HP; an empty/reset credit cannot grant
    // the first hit for free and cannot benefit a later non-heat hit.
    struct Heat_Credit {
        constexpr int apply(int raw,int epf) noexcept {
            if(raw<=0)return 0;
            const int64_t value=int64_t(raw)*cap_epf(epf)+m_credit;
            m_credit=unsigned(value%denominator);
            return raw-int(value/denominator);
        }
        constexpr void reset() noexcept {m_credit=0;}
        constexpr unsigned credit() const noexcept {return m_credit;}
    private:
        unsigned m_credit=0;
    };
}
