#pragma once

#include "azoth/base/pp/noexcept.hpp"

#include <charconv>
#include <cmath>
#include <concepts>
#include <memory>
#include <string_view>
#include <system_error>

namespace azo::detail_config
{
	template <typename Number>
	[[nodiscard]] bool parse_number(std::string_view text, Number & out) AZO_NOEXCEPT
	{
		if (text.empty())
		{
			return false;
		}

		Number value{};
		const char * const end = std::to_address(text.end());
		const auto [ptr, ec]   = std::from_chars(text.data(), end, value);
		if (ec != std::errc{} || ptr != end)
		{
			return false;
		}

		if constexpr (std::floating_point<Number>)
		{
			if (!std::isfinite(value))
			{
				return false;
			}
		}

		out = value;

		return true;
	}
} // namespace azo::detail_config
