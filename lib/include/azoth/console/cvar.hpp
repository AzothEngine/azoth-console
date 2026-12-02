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
#include "azoth/base/pp/noexcept.hpp"
#include "azoth/console/cvar_flags.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/c_string.hpp"
#include "azoth/core/stl/vector.hpp"

#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace azo
{
	class cvar_registry;

	enum class cvar_set_result : std::uint8_t
	{
		eApplied, //!< Includes numeric writes clamped to the configured range.
		eRejectedPriority, //!< The last write came from a higher-priority source.
		eReadOnly,
		eInitOnly,
		eParseError,
		eOutOfRange, //!< A float is nonfinite or a string falls outside its allowed values.
		eUnknownName,
		eNotInBuild, //!< The cvar exists but its builds exclude this build.
	};

	class AZO_CONSOLE_API cvar_base
	{
	public:
		cvar_base(const cvar_base &)			 = delete;
		cvar_base & operator=(const cvar_base &) = delete;
		cvar_base(cvar_base &&)					 = delete;
		cvar_base & operator=(cvar_base &&)		 = delete;
		~cvar_base();

		[[nodiscard]] c_string name() const AZO_NOEXCEPT;
		[[nodiscard]] c_string description() const AZO_NOEXCEPT;
		[[nodiscard]] cvar_flags flags() const AZO_NOEXCEPT;
		[[nodiscard]] cvar_builds builds() const AZO_NOEXCEPT;

		[[nodiscard]] bool in_this_build() const AZO_NOEXCEPT;

		[[nodiscard]] cvar_source last_set_by() const AZO_NOEXCEPT;
		[[nodiscard]] const std::string & default_value() const AZO_NOEXCEPT;
		[[nodiscard]] bool is_modified() const AZO_NOEXCEPT;
		void clear_modified() AZO_NOEXCEPT;

		[[nodiscard]] bool get_bool() const AZO_NOEXCEPT
		{
			return m_int.load(std::memory_order_acquire) != 0;
		}

		[[nodiscard]] std::int64_t get_int() const AZO_NOEXCEPT
		{
			return m_int.load(std::memory_order_acquire);
		}

		[[nodiscard]] double get_float() const AZO_NOEXCEPT
		{
			return m_float.load(std::memory_order_acquire);
		}

		[[nodiscard]] std::string to_string() const;
		
		void reset();

		cvar_set_result set_from_text(std::string_view text, cvar_source source);

	protected:
		cvar_base(c_string name, std::string_view defaultValue, cvar_flags flags, cvar_builds builds, c_string description, double minValue, double maxValue,
			const char * const * valueStrings, cvar_registry & registry);

		cvar_set_result try_set_bool(bool value, cvar_source source);
		cvar_set_result try_set_int(std::int64_t value, cvar_source source);
		cvar_set_result try_set_float(double value, cvar_source source);
		cvar_set_result try_set_string_value(std::string_view value, cvar_source source);

		[[nodiscard]] std::string load_string_value() const;

	private:
		friend class cvar_registry;

		[[nodiscard]] cvar_flags typeOf() const AZO_NOEXCEPT;

		[[nodiscard]] cvar_set_result checkAllowed(cvar_source source) const AZO_NOEXCEPT;
		void finish(cvar_source source) AZO_NOEXCEPT;
		cvar_set_result parseAndStore(std::string_view text);
		[[nodiscard]] std::int64_t clampInt(std::int64_t value) const AZO_NOEXCEPT;
		[[nodiscard]] double clampFloat(double value) const AZO_NOEXCEPT;
		cvar_set_result storeFloat(double value) AZO_NOEXCEPT;
		[[nodiscard]] bool matchesValueStrings(std::string_view value) const AZO_NOEXCEPT;

		c_string m_name;
		c_string m_description;
		std::string m_defaultValue;
		cvar_flags m_flags;
		cvar_builds m_builds;
		double m_min;
		double m_max;
		const char * const * m_valueStrings;
		cvar_registry * m_registry;

		std::atomic<cvar_source> m_lastSetBy{ cvar_source::eConstructor };
		std::atomic<bool> m_modified{ false };
		std::atomic<std::int64_t> m_int{ 0 };
		std::atomic<double> m_float{ 0.0 };
		std::string m_string;
		mutable spin_lock m_stringLock;
	};

	struct cvar_apply_stats
	{
		int applied	 = 0;
		int rejected = 0;
		int unknown	 = 0;
		int notInBuild = 0;
	};

	enum class cvar_presence : std::uint8_t
	{
		eRegistered,
		eLeftOut, //!< The cvar exists but its builds exclude this build.
		eUnknown,
	};

	struct cvar_lookup
	{
		cvar_base * cvar	   = nullptr; //!< Set only when the cvar is registered.
		cvar_presence presence = cvar_presence::eUnknown;
	};

	class AZO_CONSOLE_API cvar_registry
	{
	public:
		cvar_registry() = default;
		~cvar_registry();

		cvar_registry(const cvar_registry &)			 = delete;
		cvar_registry & operator=(const cvar_registry &) = delete;
		cvar_registry(cvar_registry &&)					 = delete;
		cvar_registry & operator=(cvar_registry &&)		 = delete;

		void add(cvar_base & cvar);
		void remove(cvar_base & cvar) AZO_NOEXCEPT;

		[[nodiscard]] cvar_base * find(std::string_view name) const AZO_NOEXCEPT;

		/**
		 * \brief Whether this build registers the cvar, leaves it out, or has no cvar of that name. Every build check goes through this.
		 */
		[[nodiscard]] cvar_lookup lookup(std::string_view name) const AZO_NOEXCEPT;

		cvar_set_result set(std::string_view name, std::string_view value, cvar_source source);

		template <typename Visitor>
		void for_each(Visitor visit) const
		{
			// Visit the snapshot after unlocking so registry re-entry cannot deadlock.
			azo::vector<cvar_base *> snapshot;
			{
				const std::scoped_lock guard(m_lock);
				snapshot = m_vars;
			}

			for (cvar_base * cvar : snapshot)
			{
				visit(*cvar);
			}
		}

		/**
		 * \brief Applies +set name value triples from the command line.
		 */
		cvar_apply_stats apply_command_line(std::span<char * const> args, cvar_source source = cvar_source::eCommandLine);

		/**
		 * \brief Loads legacy or v2 config assignments, skipping rejected values and accepting a missing file. Skips cvars outside this build quietly.
		 */
		cvar_apply_stats load_file(c_string path);

		/**
		 * \brief Saves archived cvars in v2 format and reports write or close failure.
		 */
		[[nodiscard]] bool save_file(c_string path) const;

		/**
		 * \brief Increments on every applied set or reset so consumers can detect changes.
		 */
		[[nodiscard]] std::uint64_t generation() const AZO_NOEXCEPT;

	private:
		friend class cvar_base;

		void bumpGeneration() AZO_NOEXCEPT;

		[[nodiscard]] cvar_lookup lookupLocked(std::string_view name) const AZO_NOEXCEPT;

		mutable AZO_PROFILE_LOCKABLE(spin_lock, m_lock, "Cvar registry");
		azo::vector<cvar_base *> m_vars;
		azo::vector<cvar_base *> m_otherBuilds;
		std::atomic<std::uint64_t> m_generation{ 0 };
	};

	[[nodiscard]] AZO_CONSOLE_API cvar_registry & global_cvar_registry() AZO_NOEXCEPT;

	template <typename T>
	class cvar final : public cvar_base
	{
		static_assert(std::is_same_v<T, bool> || std::is_same_v<T, int> || std::is_same_v<T, float> || std::is_same_v<T, std::string>,
			"CVar supports bool, int, float, and std::string");

	public:
		cvar(c_string name, const T & defaultValue, c_string description, cvar_flags flags = cvar_flags::eNone,
			cvar_registry & registry = global_cvar_registry())
			: cvar(name, defaultValue, description, flags, cvar_builds::eAll, registry)
		{
		}

		/**
		 * \brief Defined only in the given builds.
		 */
		cvar(c_string name, const T & defaultValue, c_string description, cvar_flags flags, cvar_builds builds,
			cvar_registry & registry = global_cvar_registry())
			: cvar_base(name, formatValue(defaultValue), typeFlag() | flags, builds, description, noBound(), noBound(), nullptr, registry)
		{
		}

		/**
		 * \brief Numeric cvar with clamped bounds.
		 */
		cvar(c_string name, T defaultValue, c_string description, cvar_flags flags, T minValue, T maxValue, cvar_registry & registry = global_cvar_registry())
		requires(std::is_same_v<T, int> || std::is_same_v<T, float>)
			: cvar(name, defaultValue, description, flags, cvar_builds::eAll, minValue, maxValue, registry)
		{
		}

		cvar(c_string name, T defaultValue, c_string description, cvar_flags flags, cvar_builds builds, T minValue, T maxValue,
			cvar_registry & registry = global_cvar_registry())
		requires(std::is_same_v<T, int> || std::is_same_v<T, float>)
			: cvar_base(name, formatValue(defaultValue), typeFlag() | flags, builds, description, static_cast<double>(minValue), static_cast<double>(maxValue),
				  nullptr, registry)
		{
		}

		/**
		 * \brief String cvar restricted to a null-terminated set of allowed values.
		 */
		cvar(c_string name, const T & defaultValue, c_string description, cvar_flags flags, const char * const * valueStrings,
			cvar_registry & registry = global_cvar_registry())
		requires(std::is_same_v<T, std::string>)
			: cvar(name, defaultValue, description, flags, cvar_builds::eAll, valueStrings, registry)
		{
		}

		cvar(c_string name, const T & defaultValue, c_string description, cvar_flags flags, cvar_builds builds, const char * const * valueStrings,
			cvar_registry & registry = global_cvar_registry())
		requires(std::is_same_v<T, std::string>)
			: cvar_base(name, formatValue(defaultValue), typeFlag() | flags, builds, description, noBound(), noBound(), valueStrings, registry)
		{
		}

		[[nodiscard]] T get() const
		{
			if constexpr (std::is_same_v<T, bool>)
			{
				return get_bool();
			}
			else if constexpr (std::is_same_v<T, int>)
			{
				return static_cast<int>(get_int());
			}
			else if constexpr (std::is_same_v<T, float>)
			{
				return static_cast<float>(get_float());
			}
			else
			{
				return load_string_value();
			}
		}

		bool set(const T & value, cvar_source source = cvar_source::eCode)
		{
			if constexpr (std::is_same_v<T, bool>)
			{
				return try_set_bool(value, source) == cvar_set_result::eApplied;
			}
			else if constexpr (std::is_same_v<T, int>)
			{
				return try_set_int(static_cast<std::int64_t>(value), source) == cvar_set_result::eApplied;
			}
			else if constexpr (std::is_same_v<T, float>)
			{
				return try_set_float(static_cast<double>(value), source) == cvar_set_result::eApplied;
			}
			else
			{
				return try_set_string_value(value, source) == cvar_set_result::eApplied;
			}
		}

	private:
		[[nodiscard]] static constexpr cvar_flags typeFlag() AZO_NOEXCEPT
		{
			if constexpr (std::is_same_v<T, bool>)
			{
				return cvar_flags::eBool;
			}
			else if constexpr (std::is_same_v<T, int>)
			{
				return cvar_flags::eInt;
			}
			else if constexpr (std::is_same_v<T, float>)
			{
				return cvar_flags::eFloat;
			}
			else
			{
				return cvar_flags::eString;
			}
		}

		[[nodiscard]] static std::string formatValue(const T & value)
		{
			if constexpr (std::is_same_v<T, bool>)
			{
				return value ? "true" : "false";
			}
			else if constexpr (std::is_same_v<T, std::string>)
			{
				return value;
			}
			else
			{
				return std::to_string(value);
			}
		}

		// Quiet NaN marks an unused numeric bound.
		[[nodiscard]] static constexpr double noBound() AZO_NOEXCEPT
		{
			return std::numeric_limits<double>::quiet_NaN();
		}
	};
} // namespace azo
