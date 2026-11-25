module;
#include <gsl/gsl>
export module gsl;


export namespace gsl {

using ::gsl::at;
using ::gsl::copy;
using ::gsl::final_action;
using ::gsl::finally;
using ::gsl::narrow;
using ::gsl::narrow_cast;
using ::gsl::not_null;
using ::gsl::owner;
using ::gsl::span;
using ::gsl::index;
using ::gsl::basic_zstring;
using ::gsl::zstring;
using ::gsl::wzstring;

constexpr auto win32_size(const std::ranges::sized_range auto& range) noexcept { return ::gsl::narrow_cast<int>(std::ranges::ssize(range)); }
constexpr auto win32_cast(auto u) noexcept { return ::gsl::narrow_cast<int>(u); }
constexpr auto size_t_cast(auto u) noexcept { return ::gsl::narrow_cast<size_t>(u); }
constexpr auto ssize_t_cast(auto u) noexcept { return ::gsl::narrow_cast<ptrdiff_t>(u); }

}


export using gsl::win32_size;
export using gsl::win32_cast;
export using gsl::size_t_cast;
export using gsl::ssize_t_cast;
