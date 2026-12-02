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

#include "azoth/core/atomic/spin_lock.hpp"
#include "azoth/base/pp/forward.hpp"
#include "azoth/base/pp/noexcept.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/delegates/delegate.hpp"
#include "azoth/core/stl/variant.hpp"
#include "azoth/core/stl/vector.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace azo
{
	enum class command_effect : std::uint8_t
	{
		eRead,
		eWrite,
	};

	enum class command_thread : std::uint8_t
	{
		eAny,	//!< Handlers run on the asking thread.
		eFrame, //!< Handlers run on the main thread between frames.
	};

	enum class command_category : std::uint8_t
	{
		eControl,
		eDiagnostic,
	};

	enum class command_error_code : std::uint8_t
	{
		eInvalidParams,
		eNotFound,
		eRefused,
		eFailed,
		eUnavailable,
		eTimeout,
	};

	/**
	 * \brief Stable wire name for an error code such as "invalid_params".
	 */
	[[nodiscard]] AZO_CONSOLE_API std::string_view command_error_code_name(command_error_code code) AZO_NOEXCEPT;

	/**
	 * \brief Who made an error. Only a request queue's own refusals are transport failures.
	 */
	enum class command_error_source : std::uint8_t
	{
		eCommand,
		eShutdown,
		eTimeout,
	};

	struct command_error
	{
		command_error_code code = command_error_code::eFailed;
		std::string message;
		command_error_source source = command_error_source::eCommand;
	};

	/**
	 * \brief Binary output a front may carry beside the JSON result, such as a screenshot PNG.
	 */
	struct command_blob
	{
		std::string mimeType;
		azo::vector<std::byte> bytes;
	};

	/**
	 * \brief A completed command whose json field holds one JSON value as text.
	 */
	struct command_result
	{
		std::string json;
		azo::vector<command_blob> blobs;
	};

	using command_completion = std::expected<command_result, command_error>;

	/**
	 * \brief Polled on the frame thread once per drain until it returns a completion.
	 */
	using command_poll = delegate<std::optional<command_completion>()>;

	using command_outcome = azo::variant<command_result, command_poll>;

	/**
	 * \brief The params object as JSON text or "{}" when omitted.
	 */
	using command_handler = delegate<std::expected<command_outcome, command_error>(std::string_view params)>;

	[[nodiscard]] AZO_CONSOLE_API std::expected<command_outcome, command_error> command_done(std::string json, azo::vector<command_blob> blobs = {});

	[[nodiscard]] AZO_CONSOLE_API std::expected<command_outcome, command_error> command_pending(command_poll poll);

	template <typename Poll>
	requires(
		!std::same_as<std::remove_cvref_t<Poll>, command_poll> && std::is_invocable_r_v<std::optional<command_completion>, const std::remove_cvref_t<Poll> &>)
	[[nodiscard]] std::expected<command_outcome, command_error> command_pending(Poll && poll)
	{
		return command_pending(command_poll{ AZO_FWD(poll) });
	}

	[[nodiscard]] AZO_CONSOLE_API std::unexpected<command_error> command_failed(command_error_code code, std::string message);

	/**
	 * \brief A JSON Schema as text, fixed or built each time it is read so enums can follow live registries.
	 */
	class AZO_CONSOLE_API command_schema
	{
	public:
		command_schema() = default;

		command_schema(const char * text); // NOLINT(*-explicit-constructor)

		command_schema(std::string text); // NOLINT(*-explicit-constructor)

		template <typename Build>
		requires(std::invocable<Build &> && std::convertible_to<std::invoke_result_t<Build &>, std::string> && !std::convertible_to<Build, std::string>)
		command_schema(Build build) // NOLINT(*-explicit-constructor)
			: m_build(std::move(build))
		{
		}

		[[nodiscard]] bool empty() const AZO_NOEXCEPT;

		[[nodiscard]] std::string text() const;

	private:
		std::string m_text;
		delegate<std::string()> m_build;
	};

	struct command_desc
	{
		std::string name;
		std::string description;
		command_schema params;
		command_schema result;
		command_effect effect	  = command_effect::eRead;
		command_thread thread	  = command_thread::eFrame;
		command_category category = command_category::eControl;
		command_handler handler;
	};

	enum class command_add_error : std::uint8_t
	{
		eInvalidName,
		eDuplicate,	  //!< A command already uses this name.
		eNoHandler,
	};

	/**
	 * \brief Dot-separated [a-z][A-Za-z0-9]* segments, up to 64 bytes.
	 */
	[[nodiscard]] AZO_CONSOLE_API bool is_valid_command_name(std::string_view name) AZO_NOEXCEPT;

	class command_registry;

	/**
	 * \brief Removes the owned command when the registration is destroyed.
	 */
	class AZO_CONSOLE_API command_registration
	{
	public:
		command_registration() = default;
		command_registration(command_registry & registry, std::shared_ptr<const command_desc> command) AZO_NOEXCEPT;
		~command_registration();

		command_registration(const command_registration &)			   = delete;
		command_registration & operator=(const command_registration &) = delete;
		command_registration(command_registration && other) AZO_NOEXCEPT;
		command_registration & operator=(command_registration && other) AZO_NOEXCEPT;

		/**
		 * \brief Removes this command immediately unless another registration has replaced it.
		 */
		void reset() AZO_NOEXCEPT;

		[[nodiscard]] bool active() const AZO_NOEXCEPT;

	private:
		command_registry * m_registry = nullptr;
		std::shared_ptr<const command_desc> m_command;
	};

	/**
	 * \brief Allows concurrent registry changes and reads while removed commands finish existing calls.
	 */
	class AZO_CONSOLE_API command_registry
	{
	public:
		command_registry()	= default;
		~command_registry() = default;

		command_registry(const command_registry &)			   = delete;
		command_registry & operator=(const command_registry &) = delete;
		command_registry(command_registry &&)				   = delete;
		command_registry & operator=(command_registry &&)	   = delete;

		std::expected<void, command_add_error> add(command_desc desc);

		[[nodiscard]] std::expected<command_registration, command_add_error> add_scoped(command_desc desc);

		bool remove(std::string_view name) AZO_NOEXCEPT;

		/**
		 * \brief Removes the command only while it is still this entry.
		 */
		bool remove(const command_desc & command) AZO_NOEXCEPT;

		/**
		 * \brief Removes commands in a namespace (render matches render.*) and returns the number removed.
		 */
		std::size_t remove_namespace(std::string_view space) AZO_NOEXCEPT;

		[[nodiscard]] std::shared_ptr<const command_desc> find(std::string_view name) const;

		/**
		 * \brief All commands sorted by name.
		 */
		[[nodiscard]] azo::vector<std::shared_ptr<const command_desc>> snapshot() const;

		[[nodiscard]] std::size_t size() const;

		/**
		 * \brief Runs the handler on the calling thread. The caller must choose the required thread.
		 */
		[[nodiscard]] std::expected<command_outcome, command_error> invoke(std::string_view name, std::string_view params) const;

	private:
		std::expected<std::shared_ptr<const command_desc>, command_add_error> insert(command_desc desc);

		mutable AZO_PROFILE_LOCKABLE(spin_lock, m_lock, "Command registry");
		azo::vector<std::shared_ptr<const command_desc>> m_commands;
	};

	[[nodiscard]] AZO_CONSOLE_API command_registry & global_command_registry() AZO_NOEXCEPT;
} // namespace azo
