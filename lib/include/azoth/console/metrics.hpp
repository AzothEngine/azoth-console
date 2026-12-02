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
#include "azoth/core/export/api.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/core/delegates/delegate.hpp"
#include "azoth/core/stl/vector.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace azo
{
	enum class metric_kind : std::uint8_t
	{
		eCounter, //!< Publishes the running total and the change since the last publish.
		eGauge,
		eTiming, //!< Starts a new sample window after each publish.
	};

	/**
	 * \brief The generation distinguishes successive metrics in the same slot.
	 */
	struct metric_id
	{
		std::uint32_t index		 = 0xFFFFFFFFU;
		std::uint32_t generation = 0;

		[[nodiscard]] bool valid() const AZO_NOEXCEPT
		{
			return index != 0xFFFFFFFFU;
		}
	};

	enum class metric_add_error : std::uint8_t
	{
		eInvalidName,
		eDuplicate,
		eFull,
		eNoBuilder, //!< Also returned for an empty publish callback.
	};

	[[nodiscard]] AZO_CONSOLE_API bool is_valid_metric_name(std::string_view name) AZO_NOEXCEPT;

	struct metric_info
	{
		std::string name;
		std::string unit;
		std::string description;
		metric_kind kind = metric_kind::eCounter;
	};

	/**
	 * \brief A published metric whose timing fields cover the interval since the previous publication.
	 */
	struct metric_sample
	{
		std::string name;
		std::string unit;
		metric_kind kind	  = metric_kind::eCounter;
		std::int64_t total	  = 0;
		std::int64_t delta	  = 0;
		double value		  = 0.0;
		std::uint64_t samples = 0;
		double sum			  = 0.0;
		double min			  = 0.0;
		double max			  = 0.0;
	};

	struct metrics_frame
	{
		std::uint64_t frameIndex = 0;
		bool published			 = false;
		azo::vector<metric_sample> samples;
	};

	enum class snapshot_thread : std::uint8_t
	{
		eAny, //!< Builds the snapshot on the requesting thread.
		eFrame, //!< Queues the snapshot for the frame thread.
	};

	using snapshot_builder = delegate<std::string()>;

	struct snapshot_source
	{
		std::string name;
		std::string description;
		snapshot_thread thread = snapshot_thread::eFrame;
		snapshot_builder build;
	};

	class metrics_registry;

	using publish_callback = delegate<void(metrics_registry & registry)>;

	struct publish_source
	{
		std::string name;
		publish_callback run;
	};

	class AZO_CONSOLE_API scoped_metric
	{
	public:
		scoped_metric() = default;
		scoped_metric(metrics_registry & registry, metric_id id) AZO_NOEXCEPT;
		~scoped_metric();

		scoped_metric(const scoped_metric &)			 = delete;
		scoped_metric & operator=(const scoped_metric &) = delete;
		scoped_metric(scoped_metric && other) AZO_NOEXCEPT;
		scoped_metric & operator=(scoped_metric && other) AZO_NOEXCEPT;

		void reset() AZO_NOEXCEPT;

		[[nodiscard]] metric_id id() const AZO_NOEXCEPT;

	private:
		metrics_registry * m_registry = nullptr;
		metric_id m_id;
	};

	class AZO_CONSOLE_API snapshot_registration
	{
	public:
		snapshot_registration() = default;
		snapshot_registration(metrics_registry & registry, std::shared_ptr<const snapshot_source> source) AZO_NOEXCEPT;
		~snapshot_registration();

		snapshot_registration(const snapshot_registration &)			 = delete;
		snapshot_registration & operator=(const snapshot_registration &) = delete;
		snapshot_registration(snapshot_registration && other) AZO_NOEXCEPT;
		snapshot_registration & operator=(snapshot_registration && other) AZO_NOEXCEPT;

		void reset() AZO_NOEXCEPT;

	private:
		metrics_registry * m_registry = nullptr;
		std::shared_ptr<const snapshot_source> m_source;
	};

	class AZO_CONSOLE_API publish_registration
	{
	public:
		publish_registration() = default;
		publish_registration(metrics_registry & registry, std::shared_ptr<const publish_source> source) AZO_NOEXCEPT;
		~publish_registration();

		publish_registration(const publish_registration &)			   = delete;
		publish_registration & operator=(const publish_registration &) = delete;
		publish_registration(publish_registration && other) AZO_NOEXCEPT;
		publish_registration & operator=(publish_registration && other) AZO_NOEXCEPT;

		void reset() AZO_NOEXCEPT;

	private:
		metrics_registry * m_registry = nullptr;
		std::shared_ptr<const publish_source> m_source;
	};

	class AZO_CONSOLE_API metrics_registry
	{
	public:
		static constexpr std::size_t ChunkSize		 = 256;
		static constexpr std::size_t DefaultCapacity = 16384;

		explicit metrics_registry(std::size_t capacity = DefaultCapacity);
		~metrics_registry();

		metrics_registry(const metrics_registry &)			   = delete;
		metrics_registry & operator=(const metrics_registry &) = delete;
		metrics_registry(metrics_registry &&)				   = delete;
		metrics_registry & operator=(metrics_registry &&)	   = delete;

		[[nodiscard]] std::expected<metric_id, metric_add_error> add(
			std::string_view name, metric_kind kind, std::string_view unit = {}, std::string_view description = {});
		[[nodiscard]] std::expected<scoped_metric, metric_add_error> add_scoped(
			std::string_view name, metric_kind kind, std::string_view unit = {}, std::string_view description = {});
		bool remove(metric_id id) AZO_NOEXCEPT;

		void count(metric_id id, std::int64_t delta = 1) AZO_NOEXCEPT;
		void set(metric_id id, double value) AZO_NOEXCEPT;
		void time(metric_id id, double milliseconds) AZO_NOEXCEPT;

		void publish_frame(std::uint64_t frameIndex);

		[[nodiscard]] metrics_frame read(std::string_view prefix = {}) const;

		[[nodiscard]] azo::vector<metric_info> list(std::string_view prefix = {}) const;

		[[nodiscard]] std::size_t size() const;

		[[nodiscard]] std::size_t capacity() const AZO_NOEXCEPT;

		[[nodiscard]] std::expected<snapshot_registration, metric_add_error> add_snapshot(
			std::string name, std::string description, snapshot_thread thread, snapshot_builder build);
		bool remove_snapshot(std::string_view name) AZO_NOEXCEPT;
		bool remove_snapshot(const snapshot_source & source) AZO_NOEXCEPT;
		[[nodiscard]] std::shared_ptr<const snapshot_source> find_snapshot(std::string_view name) const;

		/**
		 * \brief All snapshot sources sorted by name.
		 */
		[[nodiscard]] azo::vector<std::shared_ptr<const snapshot_source>> snapshots() const;

		[[nodiscard]] std::expected<publish_registration, metric_add_error> add_publish(std::string name, publish_callback callback);

		bool remove_publish(const publish_source & source) AZO_NOEXCEPT;

		[[nodiscard]] azo::vector<std::string> publish_names() const;

	private:
		struct slot;

		[[nodiscard]] slot * slotAt(std::uint32_t index) const AZO_NOEXCEPT;
		void runPublishers();

		std::size_t m_capacity;
		azo::vector<std::atomic<slot *>> m_chunks;
		azo::vector<std::unique_ptr<azo::array<slot, ChunkSize>>> m_ownedChunks;
		std::uint32_t m_slotCount = 0;

		mutable AZO_PROFILE_LOCKABLE(spin_lock, m_lock, "Metrics registry");
		std::map<std::string, std::uint32_t, std::less<>> m_byName;
		std::deque<std::uint32_t> m_free;
		azo::vector<std::shared_ptr<const snapshot_source>> m_snapshots;
		azo::vector<std::shared_ptr<const publish_source>> m_publishers;

		AZO_PROFILE_LOCKABLE(spin_lock, m_publishLock, "Metrics publish");
		std::atomic<std::thread::id> m_publishingThread;
		azo::vector<std::int64_t> m_lastTotals;
		azo::vector<std::uint32_t> m_lastGenerations;

		mutable AZO_PROFILE_LOCKABLE(spin_lock, m_frameLock, "Metrics frame");
		std::shared_ptr<const metrics_frame> m_current;
	};

	[[nodiscard]] AZO_CONSOLE_API metrics_registry & global_metrics_registry() AZO_NOEXCEPT;
} // namespace azo
