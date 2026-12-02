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

#include "azoth/console/command_json.hpp"

#include "azoth/core/profiling.hpp"
#include "azoth/core/ascii.hpp"
#include "azoth/core/stl/vector.hpp"

#include <simdjson.h>

#include <cmath>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace azo::command_json
{
	namespace
	{
		bool read_value(simdjson::ondemand::value & value, field & out)
		{
			simdjson::ondemand::json_type type{};
			if (value.type().get(type) != simdjson::SUCCESS)
			{
				return false;
			}

			std::string_view raw;
			switch (type)
			{
			case simdjson::ondemand::json_type::object:
			case simdjson::ondemand::json_type::array:
			{
				out.type = type == simdjson::ondemand::json_type::object ? field_type::eObject : field_type::eArray;

				if (value.raw_json().get(raw) != simdjson::SUCCESS)
				{
					return false;
				}

				break;
			}
			case simdjson::ondemand::json_type::string:
			{
				out.type = field_type::eString;
				raw		 = value.raw_json_token();
				std::string_view text;
				if (value.get_string().get(text) != simdjson::SUCCESS)
				{
					return false;
				}

				out.text.assign(text);
				break;
			}
			case simdjson::ondemand::json_type::number:
			{
				out.type	  = field_type::eNumber;
				raw			  = value.raw_json_token();
				double number = 0.0;
				if (value.get_double().get(number) != simdjson::SUCCESS)
				{
					return false;
				}

				break;
			}
			case simdjson::ondemand::json_type::boolean:
			{
				out.type  = field_type::eBoolean;
				raw		  = value.raw_json_token();
				bool flag = false;
				if (value.get_bool().get(flag) != simdjson::SUCCESS)
				{
					return false;
				}

				break;
			}
			case simdjson::ondemand::json_type::null:
			{
				out.type	= field_type::eNull;
				raw			= value.raw_json_token();
				bool isNull = false;
				if (value.is_null().get(isNull) != simdjson::SUCCESS || !isNull)
				{
					return false;
				}

				break;
			}
			default: return false;
			}

			out.raw.assign(ascii::trim_trailing_space(raw));
			
			if (out.type == field_type::eNumber)
			{
				out.text = out.raw;
			}

			return true;
		}
	} // namespace

	std::expected<azo::vector<field>, read_error> read_object_fields(std::string_view text)
	{
		AZO_PROFILE_ZONE("command_json::read_object_fields");
		AZO_PROFILE_ZONE_VALUE(text.size());
		const simdjson::padded_string padded(text);
		simdjson::ondemand::parser parser;
		simdjson::ondemand::document doc;
		if (parser.iterate(padded).get(doc) != simdjson::SUCCESS)
		{
			return std::unexpected(read_error::eNotJson);
		}

		simdjson::ondemand::json_type rootType{};
		if (doc.type().get(rootType) != simdjson::SUCCESS)
		{
			return std::unexpected(read_error::eNotJson);
		}

		if (rootType == simdjson::ondemand::json_type::array)
		{
			return std::unexpected(read_error::eArray);
		}

		simdjson::ondemand::object object;
		if (rootType != simdjson::ondemand::json_type::object || doc.get_object().get(object) != simdjson::SUCCESS)
		{
			return std::unexpected(read_error::eNotObject);
		}

		azo::vector<field> fields;
		for (auto member : object)
		{
			simdjson::ondemand::field field;
			std::string_view key;
			if (std::move(member).get(field) != simdjson::SUCCESS || field.unescaped_key().get(key) != simdjson::SUCCESS)
			{
				return std::unexpected(read_error::eNotJson);
			}

			if (find_field(fields, key) != nullptr)
			{
				return std::unexpected(read_error::eDuplicateKey);
			}

			command_json::field & out = fields.emplace_back();
			out.name.assign(key);
			if (!read_value(field.value(), out))
			{
				return std::unexpected(read_error::eNotJson);
			}
		}

		if (!doc.at_end())
		{
			return std::unexpected(read_error::eNotJson);
		}

		return fields;
	}

	const field * find_field(const azo::vector<field> & fields, std::string_view name) AZO_NOEXCEPT
	{
		for (const command_json::field & field : fields)
		{
			if (field.name == name)
			{
				return &field;
			}
		}

		return nullptr;
	}

	void key(command_json::builder & builder, std::string_view name) AZO_NOEXCEPT
	{
		builder.escape_and_append_with_quotes(name);
		builder.append_colon();
	}

	void string_field(command_json::builder & builder, std::string_view name, std::string_view value) AZO_NOEXCEPT
	{
		key(builder, name);
		builder.escape_and_append_with_quotes(value);
	}

	void number(command_json::builder & builder, double value) AZO_NOEXCEPT
	{
		if (std::isfinite(value))
		{
			builder.append(value);
		}
		else
		{
			builder.append_null();
		}
	}

	void number_field(command_json::builder & builder, std::string_view name, double value) AZO_NOEXCEPT
	{
		key(builder, name);
		number(builder, value);
	}

	std::string finish(const command_json::builder & builder)
	{
		std::string_view text;
		if (builder.view().get(text) != simdjson::SUCCESS)
		{
			return {};
		}

		return std::string(text);
	}

	bool is_object_text(std::string_view text)
	{
		return read_object_fields(text).has_value();
	}

	bool is_json_text(std::string_view text)
	{
		simdjson::dom::parser parser;
		simdjson::dom::element root;

		return parser.parse(text.data(), text.size(), true).get(root) == simdjson::SUCCESS;
	}
} // namespace azo::command_json
