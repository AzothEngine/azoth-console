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

#include "azoth/console/provider_scope.hpp"

#include "azoth/core/debug/assert.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace azo
{
	provider_scope::provider_scope(command_registry & commands, metrics_registry & metrics) AZO_NOEXCEPT : m_commands(&commands), m_metrics(&metrics) {}

	provider_scope::~provider_scope()
	{
		reset();
	}

	provider_scope & provider_scope::operator=(provider_scope && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			reset();
			m_commands		  = other.m_commands;
			m_metrics		  = other.m_metrics;
			m_commandEntries  = std::move(other.m_commandEntries);
			m_publishEntries  = std::move(other.m_publishEntries);
			m_snapshotEntries = std::move(other.m_snapshotEntries);
			m_metricEntries	  = std::move(other.m_metricEntries);
		}

		return *this;
	}

	std::expected<void, command_add_error> provider_scope::command(command_desc desc)
	{
		AZO_ENFORCE(m_commands != nullptr, "ProviderScope used without registries");
		std::expected<command_registration, command_add_error> added = m_commands->add_scoped(std::move(desc));
		if (!added)
		{
			return std::unexpected(added.error());
		}

		m_commandEntries.push_back(std::move(*added));

		return {};
	}

	std::expected<metric_id, metric_add_error> provider_scope::metric(
		std::string_view name, metric_kind kind, std::string_view unit, std::string_view description)
	{
		AZO_ENFORCE(m_metrics != nullptr, "ProviderScope used without registries");
		std::expected<scoped_metric, metric_add_error> added = m_metrics->add_scoped(name, kind, unit, description);
		if (!added)
		{
			return std::unexpected(added.error());
		}

		const metric_id id = added->id();
		m_metricEntries.push_back(std::move(*added));

		return id;
	}

	std::expected<void, metric_add_error> provider_scope::snapshot(std::string name, std::string description, snapshot_thread thread, snapshot_builder build)
	{
		AZO_ENFORCE(m_metrics != nullptr, "ProviderScope used without registries");
		std::expected<snapshot_registration, metric_add_error> added =
			m_metrics->add_snapshot(std::move(name), std::move(description), thread, std::move(build));
		if (!added)
		{
			return std::unexpected(added.error());
		}

		m_snapshotEntries.push_back(std::move(*added));

		return {};
	}

	std::expected<void, metric_add_error> provider_scope::on_publish(std::string name, publish_callback callback)
	{
		AZO_ENFORCE(m_metrics != nullptr, "ProviderScope used without registries");
		std::expected<publish_registration, metric_add_error> added = m_metrics->add_publish(std::move(name), std::move(callback));
		if (!added)
		{
			return std::unexpected(added.error());
		}

		m_publishEntries.push_back(std::move(*added));

		return {};
	}

	void provider_scope::reset() AZO_NOEXCEPT
	{
		m_commandEntries.clear();
		m_publishEntries.clear();
		m_snapshotEntries.clear();
		m_metricEntries.clear();
	}

	bool provider_scope::empty() const AZO_NOEXCEPT
	{
		return m_commandEntries.empty() && m_publishEntries.empty() && m_snapshotEntries.empty() && m_metricEntries.empty();
	}
} // namespace azo
