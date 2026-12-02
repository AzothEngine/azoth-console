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

#include "azoth/console/command_params.hpp"

#include "azoth/console/command_json.hpp"
#include "azoth/console/command_registry.hpp"
#include "azoth/console/cvar.hpp"
#include "azoth/core/profiling.hpp"

#include "parse_number.hpp"

#include <cstdint>
#include <expected>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace azo
{
	namespace
	{
		std::string_view type_name(command_json::field_type type) AZO_NOEXCEPT
		{
			switch (type)
			{
			case command_json::field_type::eObject:	 return "an object";
			case command_json::field_type::eArray:	 return "an array";
			case command_json::field_type::eString:	 return "a string";
			case command_json::field_type::eNumber:	 return "a number";
			case command_json::field_type::eBoolean: return "a boolean";
			case command_json::field_type::eNull:	 return "null";
			}

			return "a value";
		}
	} // namespace

	std::expected<void, command_error> require_no_params(std::string_view params)
	{
		if (auto fields = read_params(params, {}); !fields)
		{
			return std::unexpected(std::move(fields.error()));
		}

		return {};
	}

	std::expected<command_fields, command_error> read_params(std::string_view params, std::initializer_list<std::string_view> allowed)
	{
		return read_params(params, std::span(allowed.begin(), allowed.size()));
	}

	std::expected<command_fields, command_error> read_params(std::string_view params, std::span<const std::string_view> allowed)
	{
		AZO_PROFILE_ZONE("command::read_params");
		std::expected<command_fields, command_json::read_error> fields = command_json::read_object_fields(params);
		if (!fields)
		{
			return command_failed(command_error_code::eInvalidParams, "params must be a JSON object");
		}

		for (const command_json::field & field : *fields)
		{
			bool known = false;
			for (const std::string_view name : allowed)
			{
				known = known || field.name == name;
			}

			if (!known)
			{
				return command_failed(command_error_code::eInvalidParams, "unknown param " + field.name);
			}
		}

		return std::move(*fields);
	}

	std::expected<const command_json::field *, command_error> optional_param(const command_fields & fields, std::string_view name, command_json::field_type type)
	{
		const command_json::field * field = command_json::find_field(fields, name);
		if (field != nullptr && field->type != type)
		{
			return command_failed(command_error_code::eInvalidParams, std::string(name) + " must be " + std::string(type_name(type)));
		}

		return field;
	}

	std::expected<const command_json::field *, command_error> required_param(const command_fields & fields, std::string_view name, command_json::field_type type)
	{
		std::expected<const command_json::field *, command_error> field = optional_param(fields, name, type);
		if (field && *field == nullptr)
		{
			return command_failed(command_error_code::eInvalidParams, "missing param " + std::string(name));
		}

		return field;
	}

	std::expected<double, command_error> number_param(const command_json::field & field)
	{
		double value = 0.0;
		if (field.type != command_json::field_type::eNumber || !detail_config::parse_number(field.raw, value))
		{
			return command_failed(command_error_code::eInvalidParams, field.name + " must be a finite number");
		}

		return value;
	}

	std::expected<std::uint64_t, command_error> integer_param(const command_json::field & field, std::uint64_t low, std::uint64_t high)
	{
		std::uint64_t value = 0;
		if (field.type != command_json::field_type::eNumber || !detail_config::parse_number(field.raw, value) || value < low || value > high)
		{
			return command_failed(
				command_error_code::eInvalidParams, field.name + " must be an integer from " + std::to_string(low) + " to " + std::to_string(high));
		}

		return value;
	}

	std::expected<cvar_base *, command_error> registered_cvar(const cvar_registry & registry, std::string_view name)
	{
		return registered_cvar(registry.lookup(name), name);
	}

	std::expected<cvar_base *, command_error> registered_cvar(const cvar_lookup & found, std::string_view name)
	{
		switch (found.presence)
		{
		case cvar_presence::eRegistered: return found.cvar;
		case cvar_presence::eLeftOut:	 return command_failed(command_error_code::eNotFound, std::string(name) + " is not in this build");
		case cvar_presence::eUnknown:	 break;
		}

		return command_failed(command_error_code::eNotFound, "no cvar named " + std::string(name));
	}
} // namespace azo
