// Copyright (c) 2026 Ian Pike.
// SPDX-License-Identifier: LicenseRef-Azoth-Public-1.0 OR LicenseRef-Azoth-Commercial
//
// Licensed under the Azoth Public License, Version 1.0 (the "License"). You may
// not use this file except in compliance with the License. You may obtain a copy
// of the License in LICENSES/LicenseRef-Azoth-Public-1.0.txt or in a LICENSE
// file at the root of the repository or package that contains this file.
//
// Unless a Commercial License covers it, copying, modifying, distributing,
// deploying, installing, or running this file, or Training an AI System on it,
// with notice of the License accepts the License as its Section 8 provides. The
// License allows noncommercial use only, requires everything built from this
// file, including trained models and their weights, to be shared under the
// License with its source, and forbids Military Use and License Washing. Text
// and data mining of this file is reserved under Section 11.5 of the License.
//
// This file is provided "AS IS", WITHOUT WARRANTY OF ANY KIND. See the License
// for the terms governing it.
//
// Commercial licensing: ianpike98cs@gmail.com.

#pragma once

#include "azoth/base/attr/flag_enum.hpp"
#include "azoth/core/stl/enum_flags.hpp"
#include "azoth/core/stl/bits.hpp"
#include "azoth/base/pp/noexcept.hpp"

#include <cstdint>
#include <utility>

namespace azo
{
	/**
	 * \brief cvar assigns one type bit and uses category bits for filtering.
	 */
	enum class AZO_ATTR_FLAG_ENUM cvar_flags : std::uint32_t // NOLINT(*-enum-size)
	{
		eNone = 0,

		eBool	= bits(0),
		eInt	= bits(1),
		eFloat	= bits(2),
		eString = bits(3),

		eSystem	  = bits(4),
		eRenderer = bits(5),
		eSound	  = bits(6),
		eGame	  = bits(7),

		eArchive		  = bits(8), //!< Includes the value in saved configs.
		eInit			  = bits(9), //!< Accepts command-line writes and, if archived, config-file writes.
		eReadOnly		  = bits(10),
		eCheat			  = bits(11),
		eReplicated		  = bits(12),
		eRenderThreadSafe = bits(13),
	};

	AZO_ENABLE_ENUM_BITWISE(cvar_flags)

	inline constexpr cvar_flags CVarTypeMask = cvar_flags::eBool | cvar_flags::eInt | cvar_flags::eFloat | cvar_flags::eString;

	/**
	 * \brief The builds a cvar is defined in. Outside them it is not registered and keeps its default.
	 */
	enum class AZO_ATTR_FLAG_ENUM cvar_builds : std::uint8_t
	{
		eDev	  = bits(0), //!< AZOTH_DEV_BUILD on.
		eShipping = bits(1), //!< AZOTH_DEV_BUILD off.

		eAll = eDev | eShipping,
	};

	AZO_ENABLE_ENUM_BITWISE(cvar_builds)

	/**
	 * \brief Writes cannot override a source with a higher cvar_source_rank.
	 */
	enum class cvar_source : std::uint8_t
	{
		eConstructor = 0,
		eConfigFile	 = 1,
		eCommandLine = 2,
		eCode		 = 3,
		eConsole	 = 4,
		eUser		 = 5,
	};

	/**
	 * \brief Console and user writes share the highest rank. The last one wins.
	 */
	[[nodiscard]] constexpr std::uint8_t cvar_source_rank(cvar_source source) AZO_NOEXCEPT
	{
		return source == cvar_source::eUser ? std::to_underlying(cvar_source::eConsole) : std::to_underlying(source);
	}
} // namespace azo
