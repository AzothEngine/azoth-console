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

#include "azoth/console/command_registry.hpp"

#include "azoth/core/ascii.hpp"
#include "azoth/core/debug/bounds.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/vector.hpp"

#include "dotted_name.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace azo
{
	namespace
	{
		constexpr std::size_t MaxCommandNameLength = 64;
	} // namespace

	std::string_view command_error_code_name(command_error_code code) AZO_NOEXCEPT
	{
		switch (code)
		{
		case command_error_code::eInvalidParams: return "invalid_params";
		case command_error_code::eNotFound:		 return "not_found";
		case command_error_code::eRefused:		 return "refused";
		case command_error_code::eFailed:		 return "failed";
		case command_error_code::eUnavailable:	 return "unavailable";
		case command_error_code::eTimeout:		 return "timeout";
		}

		return "failed";
	}

	bool is_valid_command_name(std::string_view name) AZO_NOEXCEPT
	{
		return detail_config::is_valid_dotted_name(name, MaxCommandNameLength, ascii::is_alnum);
	}

	std::expected<command_outcome, command_error> command_done(std::string json, azo::vector<command_blob> blobs)
	{
		return command_outcome{
			command_result{
				.json  = std::move(json),
				.blobs = std::move(blobs),
			},
		};
	}

	std::expected<command_outcome, command_error> command_pending(command_poll poll)
	{
		return command_outcome{ std::move(poll) };
	}

	std::unexpected<command_error> command_failed(command_error_code code, std::string message)
	{
		return std::unexpected(command_error{
			.code	 = code,
			.message = std::move(message),
		});
	}

	command_schema::command_schema(const char * text) : m_text(text) {}

	command_schema::command_schema(std::string text) : m_text(std::move(text)) {}

	bool command_schema::empty() const AZO_NOEXCEPT
	{
		return !m_build && m_text.empty();
	}

	std::string command_schema::text() const
	{
		return m_build ? m_build() : m_text;
	}

	bool command_registration::active() const AZO_NOEXCEPT
	{
		return m_registry != nullptr;
	}

	command_registration::command_registration(command_registry & registry, std::shared_ptr<const command_desc> command) AZO_NOEXCEPT
		: m_registry(&registry),
		  m_command(std::move(command))
	{
	}

	command_registration::~command_registration()
	{
		reset();
	}

	command_registration::command_registration(command_registration && other) AZO_NOEXCEPT : m_registry(std::exchange(other.m_registry, nullptr)),
																							 m_command(std::move(other.m_command))
	{
	}

	command_registration & command_registration::operator=(command_registration && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			reset();
			m_registry = std::exchange(other.m_registry, nullptr);
			m_command  = std::move(other.m_command);
		}

		return *this;
	}

	void command_registration::reset() AZO_NOEXCEPT
	{
		if (m_registry != nullptr)
		{
			m_registry->remove(*m_command);
			m_registry = nullptr;
		}

		m_command.reset();
	}

	std::expected<std::shared_ptr<const command_desc>, command_add_error> command_registry::insert(command_desc desc)
	{
		if (!is_valid_command_name(desc.name))
		{
			return std::unexpected(command_add_error::eInvalidName);
		}

		if (!desc.handler)
		{
			return std::unexpected(command_add_error::eNoHandler);
		}

		auto entry = std::make_shared<const command_desc>(std::move(desc));
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_commands, entry->name, {}, &command_desc::name);
		if (at != m_commands.end() && (*at)->name == entry->name)
		{
			return std::unexpected(command_add_error::eDuplicate);
		}

		m_commands.insert(at, entry);

		return entry;
	}

	std::expected<void, command_add_error> command_registry::add(command_desc desc)
	{
		std::expected<std::shared_ptr<const command_desc>, command_add_error> entry = insert(std::move(desc));
		if (!entry)
		{
			return std::unexpected(entry.error());
		}

		return {};
	}

	std::expected<command_registration, command_add_error> command_registry::add_scoped(command_desc desc)
	{
		std::expected<std::shared_ptr<const command_desc>, command_add_error> entry = insert(std::move(desc));
		if (!entry)
		{
			return std::unexpected(entry.error());
		}

		return command_registration(*this, std::move(*entry));
	}

	bool command_registry::remove(std::string_view name) AZO_NOEXCEPT
	{
		// Declared before the guard so the handler's destructor runs after the spin lock is released.
		// ReSharper disable once CppJoinDeclarationAndAssignment
		std::shared_ptr<const command_desc> removed;
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_commands, name, {}, &command_desc::name);
		if (at == m_commands.end() || (*at)->name != name)
		{
			return false;
		}

		removed = std::move(*at);
		m_commands.erase(at);

		return true;
	}

	bool command_registry::remove(const command_desc & command) AZO_NOEXCEPT
	{
		// ReSharper disable once CppJoinDeclarationAndAssignment
		std::shared_ptr<const command_desc> removed;
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_commands, command.name, {}, &command_desc::name);
		if (at == m_commands.end() || at->get() != &command)
		{
			return false;
		}

		removed = std::move(*at);
		m_commands.erase(at);

		return true;
	}

	std::size_t command_registry::remove_namespace(std::string_view space) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("CommandRegistry::remove_namespace");
		if (!space.empty())
		{
			AZO_PROFILE_ZONE_TEXT(space.data(), space.size());
		}

		azo::vector<std::shared_ptr<const command_desc>> removed;
		const std::scoped_lock guard(m_lock);
		const auto first = std::ranges::lower_bound(m_commands, space, {}, &command_desc::name);
		auto last		 = first;
		while (last != m_commands.end())
		{
			const std::string_view name = (*last)->name;
			if (!name.starts_with(space) || (name.size() > space.size() && azo::at(name, space.size()) != '.'))
			{
				break;
			}

			++last;
		}

		removed.reserve(static_cast<std::size_t>(last - first));
		for (auto command = first; command != last; ++command)
		{
			removed.push_back(std::move(*command));
		}

		m_commands.erase(first, last);

		return removed.size();
	}

	std::shared_ptr<const command_desc> command_registry::find(std::string_view name) const
	{
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_commands, name, {}, &command_desc::name);
		if (at == m_commands.end() || (*at)->name != name)
		{
			return nullptr;
		}

		return *at;
	}

	azo::vector<std::shared_ptr<const command_desc>> command_registry::snapshot() const
	{
		const std::scoped_lock guard(m_lock);

		return m_commands;
	}

	std::size_t command_registry::size() const
	{
		const std::scoped_lock guard(m_lock);

		return m_commands.size();
	}

	std::expected<command_outcome, command_error> command_registry::invoke(std::string_view name, std::string_view params) const
	{
		AZO_PROFILE_ZONE("CommandRegistry::invoke");
		if (!name.empty())
		{
			AZO_PROFILE_ZONE_TEXT(name.data(), name.size());
		}

		AZO_PROFILE_ZONE_VALUE(params.size());
		const std::shared_ptr<const command_desc> entry = find(name);
		if (!entry)
		{
			return command_failed(command_error_code::eNotFound, "unknown command");
		}

		return entry->handler(params.empty() ? std::string_view("{}") : params);
	}

	command_registry & global_command_registry() AZO_NOEXCEPT
	{
		static command_registry s_Registry;

		return s_Registry;
	}
} // namespace azo
