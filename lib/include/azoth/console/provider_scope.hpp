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

#include "azoth/base/pp/noexcept.hpp"
#include "azoth/console/command_registry.hpp"
#include "azoth/console/metrics.hpp"
#include "azoth/core/export/api.hpp"
#include "azoth/core/stl/vector.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace azo
{
	class AZO_CONSOLE_API provider_scope
	{
	public:
		provider_scope() = default;

		provider_scope(command_registry & commands, metrics_registry & metrics) AZO_NOEXCEPT;

		~provider_scope();

		provider_scope(const provider_scope &)			   = delete;
		provider_scope & operator=(const provider_scope &) = delete;
		provider_scope(provider_scope && other) AZO_NOEXCEPT   = default;

		provider_scope & operator=(provider_scope && other) AZO_NOEXCEPT;

		std::expected<void, command_add_error> command(command_desc desc);

		std::expected<metric_id, metric_add_error> metric(
			std::string_view name, metric_kind kind, std::string_view unit = {}, std::string_view description = {});

		std::expected<void, metric_add_error> snapshot(std::string name, std::string description, snapshot_thread thread, snapshot_builder build);

		std::expected<void, metric_add_error> on_publish(std::string name, publish_callback callback);

		/**
		 * \brief Commands go first so nothing new starts, then publish callbacks, snapshots and metrics.
		 */
		void reset() AZO_NOEXCEPT;

		[[nodiscard]] bool empty() const AZO_NOEXCEPT;

	private:
		command_registry * m_commands = nullptr;
		metrics_registry * m_metrics  = nullptr;
		azo::vector<command_registration> m_commandEntries;
		azo::vector<publish_registration> m_publishEntries;
		azo::vector<snapshot_registration> m_snapshotEntries;
		azo::vector<scoped_metric> m_metricEntries;
	};
} // namespace azo
