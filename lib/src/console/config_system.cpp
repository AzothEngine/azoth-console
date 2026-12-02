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

#include "azoth/console/config_system.hpp"

#include "azoth/console/cvar.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/c_string.hpp"
#include "azoth/core/diagnostics/log.hpp"

#include <span>

namespace azo
{
	namespace
	{
		AZO_LOG_CATEGORY(Config, eInfo);
	} // namespace

	config_system::config_system() AZO_NOEXCEPT : m_registry(&global_cvar_registry()) {}

	config_system::~config_system() = default;

	const char * config_system::name() const
	{
		return "ConfigSystem";
	}

	cvar_registry & config_system::registry() const AZO_NOEXCEPT
	{
		return *m_registry;
	}

	const std::string & config_system::config_path() const AZO_NOEXCEPT
	{
		return m_configPath;
	}

	bool config_system::start_up(std::span<char * const> args, c_string configPath)
	{
		AZO_PROFILE_ZONE("ConfigSystem::start_up");
		m_configPath = configPath != nullptr ? configPath : "";
		AZO_PROFILE_ZONE_TEXT(m_configPath.data(), m_configPath.size());

		const cvar_apply_stats file = m_registry->load_file(configPath);
		if (file.applied != 0 || file.rejected != 0 || file.unknown != 0)
		{
			AZO_LOG_INFO(Config, "config: {} from file, {} rejected, {} unknown ({})", file.applied, file.rejected, file.unknown, configPath);
		}

		const cvar_apply_stats cli = m_registry->apply_command_line(args);
		if (cli.applied != 0 || cli.rejected != 0 || cli.unknown != 0 || cli.notInBuild != 0)
		{
			AZO_LOG_INFO(
				Config, "config: {} from command line, {} rejected, {} unknown, {} not in this build", cli.applied, cli.rejected, cli.unknown, cli.notInBuild);
		}

		return true;
	}

	void config_system::shut_down()
	{
		AZO_PROFILE_ZONE("ConfigSystem::shut_down");
		AZO_PROFILE_ZONE_TEXT(m_configPath.data(), m_configPath.size());
		if (!m_configPath.empty() && !m_registry->save_file(m_configPath.c_str()))
		{
			AZO_LOG_WARNING(Config, "config: could not write {}", m_configPath);
		}
	}

} // namespace azo
