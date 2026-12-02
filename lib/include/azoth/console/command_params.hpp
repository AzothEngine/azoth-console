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

#include "azoth/console/command_json.hpp"
#include "azoth/console/command_registry.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/stl/vector.hpp"

#include <cstdint>
#include <expected>
#include <initializer_list>
#include <span>
#include <string_view>

namespace azo
{
	class cvar_base;
	class cvar_registry;
	struct cvar_lookup;

	inline constexpr std::string_view NoParamsSchema = R"({"type":"object","additionalProperties":false})";
	inline constexpr std::string_view NameParamsSchema =
		R"({"type":"object","properties":{"name":{"type":"string"}},"required":["name"],"additionalProperties":false})";

	using command_fields = azo::vector<command_json::field>;

	[[nodiscard]] AZO_CONSOLE_API std::expected<void, command_error> require_no_params(std::string_view params);

	[[nodiscard]] AZO_CONSOLE_API std::expected<command_fields, command_error> read_params(
		std::string_view params, std::initializer_list<std::string_view> allowed);

	[[nodiscard]] AZO_CONSOLE_API std::expected<command_fields, command_error> read_params(std::string_view params, std::span<const std::string_view> allowed);

	[[nodiscard]] AZO_CONSOLE_API std::expected<const command_json::field *, command_error> required_param(
		const command_fields & fields, std::string_view name, command_json::field_type type);

	[[nodiscard]] AZO_CONSOLE_API std::expected<const command_json::field *, command_error> optional_param(
		const command_fields & fields, std::string_view name, command_json::field_type type);

	[[nodiscard]] AZO_CONSOLE_API std::expected<double, command_error> number_param(const command_json::field & field);

	[[nodiscard]] AZO_CONSOLE_API std::expected<std::uint64_t, command_error> integer_param(
		const command_json::field & field, std::uint64_t low, std::uint64_t high);

	/**
	 * \brief The cvar a command reads or writes. The not_found error says so when the cvar is left out of this build.
	 */
	[[nodiscard]] AZO_CONSOLE_API std::expected<cvar_base *, command_error> registered_cvar(const cvar_registry & registry, std::string_view name);

	/**
	 * \brief The same answer for a lookup the caller already made of the cvar called name.
	 */
	[[nodiscard]] AZO_CONSOLE_API std::expected<cvar_base *, command_error> registered_cvar(const cvar_lookup & found, std::string_view name);
} // namespace azo
