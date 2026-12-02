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

#include "azoth/console/command_paths.hpp"

#include "azoth/console/command_registry.hpp"
#include "azoth/core/platform/user_state_dir.hpp"
#include "azoth/core/profiling.hpp"

#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace azo
{
	std::string command_path_text(const std::filesystem::path & path)
	{
		const std::u8string text = path.generic_u8string();

		return { text.begin(), text.end() };
	}

	namespace
	{
		std::expected<std::filesystem::path, command_error> resolve(const std::filesystem::path & path)
		{
			std::error_code error;
			const std::filesystem::path absolute = std::filesystem::absolute(path, error);
			std::filesystem::path resolved		 = error ? std::filesystem::path() : std::filesystem::weakly_canonical(absolute, error);

			if (error)
			{
				return command_failed(command_error_code::eInvalidParams, "could not resolve " + command_path_text(path) + ": " + error.message());
			}

			return resolved;
		}

		bool is_strictly_inside(const std::filesystem::path & inner, const std::filesystem::path & outer)
		{
			auto part			 = inner.begin();
			const auto skipEmpty = [&part, &inner]
			{
				while (part != inner.end() && part->empty())
				{
					++part;
				}
			};

			for (const std::filesystem::path & rootPart : outer)
			{
				if (rootPart.empty())
				{
					continue;
				}

				skipEmpty();

				if (part == inner.end() || *part != rootPart)
				{
					return false;
				}

				++part;
			}

			skipEmpty();

			return part != inner.end();
		}
	} // namespace

	std::expected<std::filesystem::path, command_error> confine_command_path(std::string_view requested, std::span<const std::filesystem::path> roots)
	{
		if (requested.empty())
		{
			return command_failed(command_error_code::eInvalidParams, "path is empty");
		}

		AZO_PROFILE_ZONE("command::confine_command_path");
		AZO_PROFILE_ZONE_TEXT(requested.data(), requested.size());
		if (requested.contains('\0'))
		{
			return command_failed(command_error_code::eInvalidParams, "path contains a NUL character");
		}

		const std::filesystem::path * base = nullptr;
		for (const std::filesystem::path & root : roots)
		{
			if (!root.empty())
			{
				base = &root;
				break;
			}
		}

		if (base == nullptr)
		{
			return command_failed(command_error_code::eUnavailable, "no directory accepts command paths in this run");
		}

		const std::filesystem::path asked(std::u8string(requested.begin(), requested.end()));
		std::expected<std::filesystem::path, command_error> resolved = resolve(asked.is_absolute() ? asked : *base / asked);
		if (!resolved)
		{
			return resolved;
		}

		std::string allowed;
		for (const std::filesystem::path & root : roots)
		{
			if (root.empty())
			{
				continue;
			}

			const std::expected<std::filesystem::path, command_error> resolvedRoot = resolve(root);
			if (resolvedRoot && is_strictly_inside(*resolved, *resolvedRoot))
			{
				return resolved;
			}

			allowed += allowed.empty() ? command_path_text(root) : ", " + command_path_text(root);
		}

		return command_failed(command_error_code::eRefused, std::string(requested) + " resolves outside " + allowed);
	}

	std::expected<std::filesystem::path, command_error> command_capture_dir()
	{
		AZO_PROFILE_ZONE("command::command_capture_dir");
		const std::filesystem::path state = application_state_dir();
		if (state.empty())
		{
			return command_failed(command_error_code::eUnavailable, "no per-user state directory is known, set AZOTH_STATE_DIR");
		}

		std::filesystem::path captures = state / "captures";
		std::error_code error;
		std::filesystem::create_directories(captures, error);
		if (error)
		{
			return command_failed(command_error_code::eFailed, "could not create " + command_path_text(captures) + ": " + error.message());
		}

		return captures;
	}
} // namespace azo
