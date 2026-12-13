#pragma once
// Synchronous, non-owning preflight. Invoked only after damage mitigation and
// immunity checks, immediately before a lethal hit mutates the entity.
struct Death_Admission {
    void* context = nullptr;
    bool (*prepare)(void*) = nullptr;
    bool operator()() const { return !prepare || prepare(context); }
    template<class F> static Death_Admission from(F& fn) noexcept {
        return {&fn, [](void* p){ return (*static_cast<F*>(p))(); }};
    }
};
