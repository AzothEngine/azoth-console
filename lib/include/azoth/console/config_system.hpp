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

#include "azoth/console/cvar.hpp"
#include "azoth/core/subsystem/subsystem.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/stl/c_string.hpp"
#include "azoth/base/pp/noexcept.hpp"

#include <span>
#include <string>

namespace azo
{
	class AZO_CONSOLE_API config_system : public subsystem
	{
	public:
		config_system() AZO_NOEXCEPT;
		~config_system() override;

		/**
		 * \brief Loads the config file before applying +set command-line overrides.
		 */
		bool start_up(std::span<char * const> args, c_string configPath);

		/**
		 * \brief Saves archived cvars to the config file.
		 */
		void shut_down();

		[[nodiscard]] const char * name() const override;

		[[nodiscard]] cvar_registry & registry() const AZO_NOEXCEPT;

		/**
		 * \brief Empty when no file is configured.
		 */
		[[nodiscard]] const std::string & config_path() const AZO_NOEXCEPT;

	private:
		cvar_registry * m_registry = nullptr;
		std::string m_configPath;
	};
} // namespace azo
