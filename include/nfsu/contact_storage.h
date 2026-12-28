#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <type_traits>

namespace nfsu {
// An empty solver slice is common. Keep the full fixed contact budget in
// place, but construct it only on the first write. Copying a disengaged
// optional of a trivial array can still copy its entire representation,
// so explicitly skip both the copy and the initialization in that case.
template<class T,std::size_t N>
class LazyContactStorage {
    static_assert(std::is_trivially_copyable_v<T>);
    std::optional<std::array<T,N>> slots_;
    auto& writable() noexcept {
        return slots_?*slots_:slots_.emplace();
    }
public:
    LazyContactStorage() noexcept {}
    LazyContactStorage(const LazyContactStorage& other) noexcept {
        if(other.slots_)slots_.emplace(*other.slots_);
    }
    LazyContactStorage& operator=(const LazyContactStorage& other) noexcept {
        if(this!=&other) {
            if(other.slots_)slots_.emplace(*other.slots_);
            else slots_.reset();
        }
        return *this;
    }
    static constexpr std::size_t size() noexcept {return N;}
    T& operator[](std::size_t i) noexcept {return writable()[i];}
    const T& operator[](std::size_t i) const noexcept {
        static const T empty{};
        return slots_?(*slots_)[i]:empty;
    }
    auto begin() noexcept {return writable().begin();}
    // The mixer accepts a null span for a frame with zero contacts.
    const T* data() const noexcept {return slots_?slots_->data():nullptr;}
};

template<class T,std::size_t N>
#ifdef __vita__
using ContactStorage=LazyContactStorage<T,N>;
#else
using ContactStorage=std::array<T,N>;
#endif
} // namespace nfsu
