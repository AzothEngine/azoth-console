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

#include "azoth/base/pp/noexcept.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/stl/vector.hpp"

#include <simdjson.h>

#include <cmath>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace azo::command_json
{
	using builder = simdjson::builder::string_builder;

	AZO_CONSOLE_API void key(command_json::builder & builder, std::string_view name) AZO_NOEXCEPT;

	AZO_CONSOLE_API void string_field(command_json::builder & builder, std::string_view name, std::string_view value) AZO_NOEXCEPT;

	AZO_CONSOLE_API void number(command_json::builder & builder, double value) AZO_NOEXCEPT;

	AZO_CONSOLE_API void number_field(command_json::builder & builder, std::string_view name, double value) AZO_NOEXCEPT;

	[[nodiscard]] AZO_CONSOLE_API std::string finish(const command_json::builder & builder);

	[[nodiscard]] AZO_CONSOLE_API bool is_object_text(std::string_view text);

	[[nodiscard]] AZO_CONSOLE_API bool is_json_text(std::string_view text);

	enum class field_type : std::uint8_t
	{
		eObject,
		eArray,
		eString,
		eNumber,
		eBoolean,
		eNull,
	};

	struct field
	{
		std::string name;
		field_type type = field_type::eNull;
		std::string raw;
		std::string text;
	};

	enum class read_error : std::uint8_t
	{
		eNotJson,
		eNotObject,
		eArray, //!< The JSON root is an array (possible batch request).
		eDuplicateKey, //!< Top-level keys are compared after JSON escapes are decoded.
	};

	[[nodiscard]] AZO_CONSOLE_API std::expected<azo::vector<field>, read_error> read_object_fields(std::string_view text);

	[[nodiscard]] AZO_CONSOLE_API const field * find_field(const azo::vector<field> & fields, std::string_view name) AZO_NOEXCEPT;
} // namespace azo::command_json
