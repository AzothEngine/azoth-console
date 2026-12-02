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

#include "azoth/console/cvar.hpp"

#include "azoth/base/pp/discard.hpp"
#include "azoth/console/cvar_flags.hpp"
#include "azoth/core/debug/assert.hpp"
#include "azoth/core/debug/bounds.hpp"
#include "azoth/core/platform/atomic_write.hpp"
#include "azoth/core/platform/read_file.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/core/ascii.hpp"
#include "azoth/core/stl/c_string.hpp"

#include "parse_number.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace azo
{
	namespace
	{
#if defined(AZOTH_DEV_BUILD) && AZOTH_DEV_BUILD
		constexpr cvar_builds ThisBuild = cvar_builds::eDev;
#else
		constexpr cvar_builds ThisBuild = cvar_builds::eShipping;
#endif

		[[nodiscard]] std::string_view trim(std::string_view text) AZO_NOEXCEPT
		{
			const auto notSpace = [](unsigned char c)
			{
				return std::isspace(c) == 0;
			};

			const auto begin = std::ranges::find_if(text, notSpace);
			const auto end	 = std::ranges::find_if(std::views::reverse(text), notSpace).base();
			if (begin >= end)
			{
				return {};
			}

			return { begin, end };
		}

		using ascii::equals_ignore_case;

		[[nodiscard]] std::string_view unquote(std::string_view text) AZO_NOEXCEPT
		{
			if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
			{
				return { std::next(text.begin()), std::prev(text.end()) };
			}

			return text;
		}

		[[nodiscard]] bool parse_bool(std::string_view text, bool & out) AZO_NOEXCEPT
		{
			if (equals_ignore_case(text, "1") || equals_ignore_case(text, "true") || equals_ignore_case(text, "yes") || equals_ignore_case(text, "on"))
			{
				out = true;
				return true;
			}

			if (equals_ignore_case(text, "0") || equals_ignore_case(text, "false") || equals_ignore_case(text, "no") || equals_ignore_case(text, "off"))
			{
				out = false;
				return true;
			}

			return false;
		}

		[[nodiscard]] std::string_view strip_inline_comment(std::string_view value) AZO_NOEXCEPT
		{
			bool inQuotes = false;
			for (std::size_t i = 0; i + 1 < value.size(); ++i)
			{
				if (at(value, i) == '"')
				{
					inQuotes = !inQuotes;
				}
				else if (!inQuotes && at(value, i) == '/' && at(value, i + 1) == '/')
				{
					return trim({ value.begin(), std::next(value.begin(), static_cast<std::ptrdiff_t>(i)) });
				}
			}

			return value;
		}

		[[nodiscard]] std::string_view load_value(std::string_view text) AZO_NOEXCEPT
		{
			return unquote(strip_inline_comment(trim(text)));
		}

		// Quote whenever load_file would not read the bare value back unchanged.
		[[nodiscard]] bool needs_quote(std::string_view text) AZO_NOEXCEPT
		{
			return load_value(text) != text || std::ranges::any_of(text,
												   [](unsigned char c)
												   {
													   return c == '"' || c == '\\' || c < 0x20 || c == 0x7f;
												   });
		}

		[[nodiscard]] bool load_escaped_value(std::string_view text, std::string & value)
		{
			value.clear();
			for (std::size_t i = 1; i < text.size(); ++i)
			{
				char c = at(text, i);
				if (c == '"')
				{
					const std::string_view tail = trim(text.substr(i + 1));
					return tail.empty() || tail.starts_with("//");
				}

				if (c == '\\')
				{
					if (++i == text.size())
					{
						return false;
					}

					switch (at(text, i))
					{
					case '\\': c = '\\'; break;
					case '"':  c = '"'; break;
					case 'n':  c = '\n'; break;
					case 'r':  c = '\r'; break;
					case 't':  c = '\t'; break;
					case 'f':  c = '\f'; break;
					case 'v':  c = '\v'; break;
					case '0':  c = '\0'; break;
					case 'x':
					{
						if (text.size() - i <= 2)
						{
							return false;
						}

						const std::string_view hex = text.substr(i + 1, 2);
						unsigned int byte		   = 0;
						const auto [end, ec]	   = std::from_chars(hex.data(), hex.data() + hex.size(), byte, 16);
						if (ec != std::errc{} || end != hex.data() + hex.size())
						{
							return false;
						}

						c = static_cast<char>(byte);
						i += 2;

						break;
					}
					default: return false;
					}
				}

				value.push_back(c);
			}

			return false;
		}

		void save_value(std::ostream & out, std::string_view value)
		{
			if (!needs_quote(value))
			{
				out << value;
				return;
			}

			out << '"';
			for (const unsigned char c : value)
			{
				switch (c)
				{
				case '\\': out << "\\\\"; break;
				case '"':  out << "\\\""; break;
				case '\n': out << "\\n"; break;
				case '\r': out << "\\r"; break;
				case '\t': out << "\\t"; break;
				case '\f': out << "\\f"; break;
				case '\v': out << "\\v"; break;
				case '\0': out << "\\0"; break;
				default:
					if (c < 0x20 || c == 0x7f)
					{
						out << "\\x" << ascii::low_hex_digit(c >> 4) << ascii::low_hex_digit(c);
					}
					else
					{
						out << static_cast<char>(c);
					}

					break;
				}
			}

			out << '"';
		}

	} // namespace

	cvar_base::cvar_base(c_string name, std::string_view defaultValue, cvar_flags flags, cvar_builds builds, c_string description, double minValue,
		double maxValue, const char * const * valueStrings, cvar_registry & registry)
		: m_name(name),
		  m_description(description),
		  m_defaultValue(defaultValue),
		  m_flags(flags),
		  m_builds(builds),
		  m_min(minValue),
		  m_max(maxValue),
		  m_valueStrings(valueStrings),
		  m_registry(&registry)
	{
		AZO_DISCARD(parseAndStore(m_defaultValue));
		m_lastSetBy.store(cvar_source::eConstructor, std::memory_order_relaxed);
		m_modified.store(false, std::memory_order_relaxed);
		m_registry->add(*this);
	}

	cvar_base::~cvar_base()
	{
		if (m_registry != nullptr)
		{
			m_registry->remove(*this);
		}
	}

	bool cvar_base::in_this_build() const AZO_NOEXCEPT
	{
		return has_any(m_builds, ThisBuild);
	}

	c_string cvar_base::name() const AZO_NOEXCEPT
	{
		return m_name;
	}

	c_string cvar_base::description() const AZO_NOEXCEPT
	{
		return m_description;
	}

	cvar_flags cvar_base::flags() const AZO_NOEXCEPT
	{
		return m_flags;
	}

	cvar_builds cvar_base::builds() const AZO_NOEXCEPT
	{
		return m_builds;
	}

	cvar_source cvar_base::last_set_by() const AZO_NOEXCEPT
	{
		return m_lastSetBy.load(std::memory_order_relaxed);
	}

	const std::string & cvar_base::default_value() const AZO_NOEXCEPT
	{
		return m_defaultValue;
	}

	bool cvar_base::is_modified() const AZO_NOEXCEPT
	{
		return m_modified.load(std::memory_order_relaxed);
	}

	void cvar_base::clear_modified() AZO_NOEXCEPT
	{
		m_modified.store(false, std::memory_order_relaxed);
	}

	cvar_flags cvar_base::typeOf() const AZO_NOEXCEPT
	{
		return m_flags & CVarTypeMask;
	}

	std::uint64_t cvar_registry::generation() const AZO_NOEXCEPT
	{
		return m_generation.load(std::memory_order_acquire);
	}

	void cvar_registry::bumpGeneration() AZO_NOEXCEPT
	{
		m_generation.fetch_add(1, std::memory_order_acq_rel);
	}

	cvar_set_result cvar_base::checkAllowed(cvar_source source) const AZO_NOEXCEPT
	{
		if (!in_this_build())
		{
			return cvar_set_result::eNotInBuild;
		}

		if (has_any(m_flags, cvar_flags::eReadOnly))
		{
			return cvar_set_result::eReadOnly;
		}

		if (has_any(m_flags, cvar_flags::eInit) && source != cvar_source::eCommandLine)
		{
			// Archived init-only values must remain reloadable.
			const bool archivedFromConfig = has_any(m_flags, cvar_flags::eArchive) && source == cvar_source::eConfigFile;
			if (!archivedFromConfig)
			{
				return cvar_set_result::eInitOnly;
			}
		}

		if (cvar_source_rank(source) < cvar_source_rank(m_lastSetBy.load(std::memory_order_relaxed)))
		{
			return cvar_set_result::eRejectedPriority;
		}

		return cvar_set_result::eApplied;
	}

	void cvar_base::finish(cvar_source source) AZO_NOEXCEPT
	{
		m_lastSetBy.store(source, std::memory_order_relaxed);
		m_modified.store(true, std::memory_order_relaxed);

		if (m_registry != nullptr)
		{
			m_registry->bumpGeneration();
		}
	}

	std::int64_t cvar_base::clampInt(std::int64_t value) const AZO_NOEXCEPT
	{
		if (!std::isnan(m_min) && static_cast<double>(value) < m_min)
		{
			return static_cast<std::int64_t>(m_min);
		}

		if (!std::isnan(m_max) && static_cast<double>(value) > m_max)
		{
			return static_cast<std::int64_t>(m_max);
		}

		return value;
	}

	double cvar_base::clampFloat(double value) const AZO_NOEXCEPT
	{
		if (!std::isnan(m_min) && value < m_min)
		{
			return m_min;
		}

		if (!std::isnan(m_max) && value > m_max)
		{
			return m_max;
		}

		return value;
	}

	cvar_set_result cvar_base::storeFloat(double value) AZO_NOEXCEPT
	{
		if (!std::isfinite(value))
		{
			return cvar_set_result::eOutOfRange;
		}

		m_float.store(clampFloat(value), std::memory_order_release);

		return cvar_set_result::eApplied;
	}

	bool cvar_base::matchesValueStrings(std::string_view value) const AZO_NOEXCEPT
	{
		if (m_valueStrings == nullptr)
		{
			return true;
		}

		for (const char * const * cursor = m_valueStrings; *cursor != nullptr; cursor = std::next(cursor))
		{
			if (equals_ignore_case(value, *cursor))
			{
				return true;
			}
		}

		return false;
	}

	cvar_set_result cvar_base::parseAndStore(std::string_view text)
	{
		const cvar_flags type = typeOf();
		if (type == cvar_flags::eBool)
		{
			bool parsed = false;
			if (!parse_bool(text, parsed))
			{
				return cvar_set_result::eParseError;
			}

			m_int.store(parsed ? 1 : 0, std::memory_order_release);
			return cvar_set_result::eApplied;
		}

		if (type == cvar_flags::eInt)
		{
			std::int64_t parsed = 0;
			if (!detail_config::parse_number(trim(text), parsed))
			{
				return cvar_set_result::eParseError;
			}

			m_int.store(clampInt(parsed), std::memory_order_release);

			return cvar_set_result::eApplied;
		}

		if (type == cvar_flags::eFloat)
		{
			double parsed = 0.0;
			if (!detail_config::parse_number(trim(text), parsed))
			{
				return cvar_set_result::eParseError;
			}

			return storeFloat(parsed);
		}

		if (!matchesValueStrings(text))
		{
			return cvar_set_result::eOutOfRange;
		}

		const std::scoped_lock guard(m_stringLock);
		m_string.assign(text);

		return cvar_set_result::eApplied;
	}

	cvar_set_result cvar_base::set_from_text(std::string_view text, cvar_source source)
	{
		const cvar_set_result allowed = checkAllowed(source);
		if (allowed != cvar_set_result::eApplied)
		{
			return allowed;
		}

		const cvar_set_result stored = parseAndStore(text);
		if (stored != cvar_set_result::eApplied)
		{
			return stored;
		}

		finish(source);

		return cvar_set_result::eApplied;
	}

	cvar_set_result cvar_base::try_set_bool(bool value, cvar_source source)
	{
		const cvar_set_result allowed = checkAllowed(source);
		if (allowed != cvar_set_result::eApplied)
		{
			return allowed;
		}

		m_int.store(value ? 1 : 0, std::memory_order_release);
		finish(source);

		return cvar_set_result::eApplied;
	}

	cvar_set_result cvar_base::try_set_int(std::int64_t value, cvar_source source)
	{
		const cvar_set_result allowed = checkAllowed(source);
		if (allowed != cvar_set_result::eApplied)
		{
			return allowed;
		}

		m_int.store(clampInt(value), std::memory_order_release);
		finish(source);

		return cvar_set_result::eApplied;
	}

	cvar_set_result cvar_base::try_set_float(double value, cvar_source source)
	{
		const cvar_set_result allowed = checkAllowed(source);
		if (allowed != cvar_set_result::eApplied)
		{
			return allowed;
		}

		const cvar_set_result stored = storeFloat(value);
		if (stored != cvar_set_result::eApplied)
		{
			return stored;
		}

		finish(source);

		return cvar_set_result::eApplied;
	}

	cvar_set_result cvar_base::try_set_string_value(std::string_view value, cvar_source source)
	{
		const cvar_set_result allowed = checkAllowed(source);
		if (allowed != cvar_set_result::eApplied)
		{
			return allowed;
		}

		if (!matchesValueStrings(value))
		{
			return cvar_set_result::eOutOfRange;
		}

		{
			const std::scoped_lock guard(m_stringLock);
			m_string.assign(value);
		}

		finish(source);

		return cvar_set_result::eApplied;
	}

	std::string cvar_base::load_string_value() const
	{
		const std::scoped_lock guard(m_stringLock);

		return m_string;
	}

	std::string cvar_base::to_string() const
	{
		const cvar_flags type = typeOf();
		if (type == cvar_flags::eBool)
		{
			return get_bool() ? "true" : "false";
		}

		if (type == cvar_flags::eInt)
		{
			return std::to_string(get_int());
		}

		if (type == cvar_flags::eFloat)
		{
			// Shortest round-trippable formatting preserves small floats.
			azo::array<char, 32> buffer{};
			const double value	 = get_float();
			const auto [ptr, ec] = std::to_chars(buffer.data(), std::next(buffer.data(), static_cast<std::ptrdiff_t>(buffer.size())), value);
			if (ec == std::errc{})
			{
				return { buffer.data(), ptr };
			}

			return std::to_string(value);
		}

		return load_string_value();
	}

	void cvar_base::reset()
	{
		AZO_DISCARD(parseAndStore(m_defaultValue));
		m_lastSetBy.store(cvar_source::eConstructor, std::memory_order_relaxed);
		m_modified.store(false, std::memory_order_relaxed);

		if (m_registry != nullptr)
		{
			m_registry->bumpGeneration();
		}
	}

	cvar_registry::~cvar_registry()
	{
		// Detach surviving cvars so a cvar that outlives the registry unlinks as a no-op.
		const std::scoped_lock guard(m_lock);

		for (cvar_base * cvar : m_vars)
		{
			cvar->m_registry = nullptr;
		}

		for (cvar_base * cvar : m_otherBuilds)
		{
			cvar->m_registry = nullptr;
		}

		m_vars.clear();
		m_otherBuilds.clear();
	}

	void cvar_registry::add(cvar_base & cvar)
	{
		const std::scoped_lock guard(m_lock);

		for (const azo::vector<cvar_base *> * list : { &m_vars, &m_otherBuilds })
		{
			for (const cvar_base * existing : *list)
			{
				// Duplicate names would leave the second cvar unreachable.
				AZO_ENFORCE(!equals_ignore_case(existing->name(), cvar.name()), "duplicate cvar name");
			}
		}

		(cvar.in_this_build() ? m_vars : m_otherBuilds).push_back(&cvar);
	}

	void cvar_registry::remove(cvar_base & cvar) AZO_NOEXCEPT
	{
		const std::scoped_lock guard(m_lock);
		azo::vector<cvar_base *> & list = cvar.in_this_build() ? m_vars : m_otherBuilds;
		const auto it					= std::ranges::find(list, &cvar);
		if (it != list.end())
		{
			*it = list.back();
			list.pop_back();
		}
	}

	cvar_base * cvar_registry::find(std::string_view name) const AZO_NOEXCEPT
	{
		const std::scoped_lock guard(m_lock);

		return lookupLocked(name).cvar;
	}

	cvar_lookup cvar_registry::lookup(std::string_view name) const AZO_NOEXCEPT
	{
		const std::scoped_lock guard(m_lock);

		return lookupLocked(name);
	}

	cvar_lookup cvar_registry::lookupLocked(std::string_view name) const AZO_NOEXCEPT
	{
		const auto named = [name](const cvar_base * cvar)
		{
			return equals_ignore_case(name, cvar->name());
		};

		if (const auto it = std::ranges::find_if(m_vars, named); it != m_vars.end())
		{
			return cvar_lookup{
				.cvar	  = *it,
				.presence = cvar_presence::eRegistered,
			};
		}

		return cvar_lookup{ .presence = std::ranges::any_of(m_otherBuilds, named) ? cvar_presence::eLeftOut : cvar_presence::eUnknown };
	}

	cvar_set_result cvar_registry::set(std::string_view name, std::string_view value, cvar_source source)
	{
		AZO_PROFILE_ZONE("CvarRegistry::set");
		if (!name.empty())
		{
			AZO_PROFILE_ZONE_TEXT(name.data(), name.size());
		}

		// Keep the cvar alive through the write by locking lookup and update together.
		const std::scoped_lock guard(m_lock);
		const cvar_lookup found = lookupLocked(name);
		switch (found.presence)
		{
		case cvar_presence::eRegistered: return found.cvar->set_from_text(value, source);
		case cvar_presence::eLeftOut:	 return cvar_set_result::eNotInBuild;
		case cvar_presence::eUnknown:	 break;
		}

		return cvar_set_result::eUnknownName;
	}

	namespace
	{
		void tally(cvar_apply_stats & stats, cvar_set_result result) AZO_NOEXCEPT
		{
			if (result == cvar_set_result::eApplied)
			{
				++stats.applied;
			}
			else if (result == cvar_set_result::eUnknownName)
			{
				++stats.unknown;
			}
			else if (result == cvar_set_result::eNotInBuild)
			{
				++stats.notInBuild;
			}
			else
			{
				++stats.rejected;
			}
		}
	} // namespace

	cvar_apply_stats cvar_registry::apply_command_line(std::span<char * const> args, cvar_source source)
	{
		AZO_PROFILE_ZONE("CvarRegistry::apply_command_line");
		AZO_PROFILE_ZONE_VALUE(args.size());
		cvar_apply_stats stats;
		for (std::size_t i = 0; i < args.size(); ++i)
		{
			char * const arg			 = span_at(args, i);
			const std::string_view token = arg != nullptr ? std::string_view(arg) : std::string_view{};
			if (token == "+set" && i + 2 < args.size())
			{
				const char * const nameArg  = span_at(args, i + 1);
				const char * const valueArg = span_at(args, i + 2);
				if (nameArg != nullptr && valueArg != nullptr)
				{
					tally(stats, set(nameArg, valueArg, source));
				}

				i += 2;
			}
		}

		return stats;
	}

	cvar_apply_stats cvar_registry::load_file(c_string path)
	{
		AZO_PROFILE_ZONE("CvarRegistry::load_file");

		cvar_apply_stats stats;
		std::string file;
		if (read_file(path, file))
		{
			return stats; // A missing config file is normal on a first run.
		}

		std::string decoded;
		bool firstLine = true;
		bool escaped   = false;
		for (const auto line : std::views::split(std::string_view(file), '\n'))
		{
			std::string_view text = trim(std::string_view(line));
			if (text.empty())
			{
				continue;
			}

			// Only a leading version marker enables escapes, preserving legacy backslashes.
			if (firstLine)
			{
				firstLine = false;
				escaped	  = text == "// azoth config v2";
				if (text.starts_with("// azoth config v") && !escaped)
				{
					++stats.rejected;
					return stats;
				}
			}

			if (text.starts_with("//") || text.starts_with('#'))
			{
				continue;
			}

			if (text.starts_with("set ") || text.starts_with("set\t"))
			{
				text = trim(text.substr(4));
			}

			const std::size_t split		= text.find_first_of(" \t");
			const std::string_view name = text.substr(0, split);
			const std::string_view raw	= split == std::string_view::npos ? std::string_view{} : trim(text.substr(split + 1));
			std::string_view value		= load_value(raw);
			if (escaped && raw.starts_with('"'))
			{
				if (!load_escaped_value(raw, decoded))
				{
					++stats.rejected;
					continue;
				}

				value = decoded;
			}

			tally(stats, set(name, value, cvar_source::eConfigFile));
		}

		return stats;
	}

	bool cvar_registry::save_file(c_string path) const
	{
		AZO_PROFILE_ZONE("CvarRegistry::save_file");
		const std::scoped_lock guard(m_lock);
		const bool anyArchived = std::ranges::any_of(m_vars,
			[](const cvar_base * cvar)
			{
				return has_any(cvar->flags(), cvar_flags::eArchive);
			});

		if (!anyArchived)
		{
			return true; // Keep the existing file when there are no archived variables.
		}

		std::ostringstream out;
		out << "// azoth config v2\n";
		for (const cvar_base * cvar : m_vars)
		{
			if (!has_any(cvar->flags(), cvar_flags::eArchive))
			{
				continue;
			}

			const std::string value = cvar->to_string();
			out << "set " << cvar->name() << ' ';
			save_value(out, value);
			out << '\n';
		}

		const std::filesystem::path file(path);
		std::error_code error;
		if (file.has_parent_path())
		{
			std::filesystem::create_directories(file.parent_path(), error);
		}

		const std::string text = std::move(out).str();

		return write_file_atomic(file, std::as_bytes(std::span(text)), error);
	}

	cvar_registry & global_cvar_registry() AZO_NOEXCEPT
	{
		static cvar_registry s_Registry;

		return s_Registry;
	}

} // namespace azo
