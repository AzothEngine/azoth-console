#pragma once

#include "azoth/core/ascii.hpp"
#include "azoth/base/pp/noexcept.hpp"

#include <cstddef>
#include <string_view>

namespace azo::detail_config
{
	template <typename IsContinuation>
	[[nodiscard]] constexpr bool is_valid_dotted_name(std::string_view name, std::size_t maxLength, IsContinuation isContinuation) AZO_NOEXCEPT
	{
		if (name.size() > maxLength)
		{
			return false;
		}

		bool segmentStart = true;
		for (const char c : name)
		{
			if (c == '.' && !segmentStart)
			{
				segmentStart = true;
				continue;
			}

			if (!(segmentStart ? ascii::is_lower(c) : isContinuation(c)))
			{
				return false;
			}

			segmentStart = false;
		}

		return !segmentStart;
	}
} // namespace azo::detail_config
