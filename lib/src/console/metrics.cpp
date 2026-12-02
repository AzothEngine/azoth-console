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

#include "azoth/console/metrics.hpp"

#include "azoth/core/atomic/min_max.hpp"
#include "azoth/core/ascii.hpp"
#include "azoth/base/config/platform.hpp"
#include "azoth/base/pp/discard.hpp"
#include "azoth/core/debug/bounds.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/core/stl/vector.hpp"
#include "azoth/core/diagnostics/log.hpp"

#include "dotted_name.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace azo
{
	namespace
	{
		constexpr std::size_t MaxMetricNameLength = 128;
		constexpr std::uint64_t GenerationStep	  = std::uint64_t{ 1 } << 32;
		constexpr std::uint64_t UserMask		  = GenerationStep - 1;

		bool is_metric_name_char(char c) AZO_NOEXCEPT
		{
			return ascii::is_lower(c) || ascii::is_digit(c) || c == '_';
		}

		bool in_namespace(std::string_view name, std::string_view prefix) AZO_NOEXCEPT
		{
			return prefix.empty() ||
				   (name.starts_with(prefix) && (prefix.ends_with('.') || name.size() == prefix.size() || azo::at(name, prefix.size()) == '.'));
		}

		AZO_LOG_CATEGORY(Metrics, eInfo);
	} // namespace

	// state packs generation in its high half (odd while live) and admitted-thread count in its low half.
	struct metrics_registry::slot
	{
		std::atomic<std::uint64_t> state{ 0 };
		std::atomic<std::int64_t> total{ 0 };
		std::atomic<double> value{ 0.0 };
		std::atomic<std::uint64_t> samples{ 0 };
		std::atomic<double> sum{ 0.0 };
		std::atomic<double> min{ std::numeric_limits<double>::infinity() };
		std::atomic<double> max{ -std::numeric_limits<double>::infinity() };

		std::string name;
		std::string unit;
		std::string description;
		metric_kind kind = metric_kind::eCounter;

		[[nodiscard]] std::uint32_t generation() const AZO_NOEXCEPT
		{
			return static_cast<std::uint32_t>(state.load(std::memory_order_acquire) >> 32);
		}

		// Admits only the expected live generation so removal can wait for admitted callers.
		[[nodiscard]] bool enter(std::uint32_t expected) AZO_NOEXCEPT
		{
			const std::uint64_t before = state.fetch_add(1, std::memory_order_acq_rel);
			if (static_cast<std::uint32_t>(before >> 32) == expected && (expected & 1U) != 0)
			{
				return true;
			}

			state.fetch_sub(1, std::memory_order_release);

			return false;
		}

		void leave() AZO_NOEXCEPT
		{
			state.fetch_sub(1, std::memory_order_release);
		}

		void wait_until_idle() const AZO_NOEXCEPT
		{
			while ((state.load(std::memory_order_acquire) & UserMask) != 0)
			{
				std::this_thread::yield();
			}
		}

		void reset_values() AZO_NOEXCEPT
		{
			total.store(0, std::memory_order_relaxed);
			value.store(0.0, std::memory_order_relaxed);
			samples.store(0, std::memory_order_relaxed);
			sum.store(0.0, std::memory_order_relaxed);
			min.store(std::numeric_limits<double>::infinity(), std::memory_order_relaxed);
			max.store(-std::numeric_limits<double>::infinity(), std::memory_order_relaxed);
		}
	};

	bool is_valid_metric_name(std::string_view name) AZO_NOEXCEPT
	{
		return detail_config::is_valid_dotted_name(name, MaxMetricNameLength, is_metric_name_char);
	}

	scoped_metric::scoped_metric(metrics_registry & registry, metric_id id) AZO_NOEXCEPT : m_registry(&registry), m_id(id) {}

	scoped_metric::~scoped_metric()
	{
		reset();
	}

	scoped_metric::scoped_metric(scoped_metric && other) AZO_NOEXCEPT : m_registry(std::exchange(other.m_registry, nullptr)),
																		m_id(std::exchange(other.m_id, metric_id{}))
	{
	}

	scoped_metric & scoped_metric::operator=(scoped_metric && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			reset();
			m_registry = std::exchange(other.m_registry, nullptr);
			m_id	   = std::exchange(other.m_id, metric_id{});
		}

		return *this;
	}

	void scoped_metric::reset() AZO_NOEXCEPT
	{
		if (m_registry != nullptr)
		{
			m_registry->remove(m_id);
			m_registry = nullptr;
		}

		m_id = metric_id{};
	}

	metric_id scoped_metric::id() const AZO_NOEXCEPT
	{
		return m_id;
	}

	snapshot_registration::snapshot_registration(metrics_registry & registry, std::shared_ptr<const snapshot_source> source) AZO_NOEXCEPT
		: m_registry(&registry),
		  m_source(std::move(source))
	{
	}

	snapshot_registration::~snapshot_registration()
	{
		reset();
	}

	snapshot_registration::snapshot_registration(snapshot_registration && other) AZO_NOEXCEPT : m_registry(std::exchange(other.m_registry, nullptr)),
																								m_source(std::move(other.m_source))
	{
	}

	snapshot_registration & snapshot_registration::operator=(snapshot_registration && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			reset();
			m_registry = std::exchange(other.m_registry, nullptr);
			m_source   = std::move(other.m_source);
		}

		return *this;
	}

	void snapshot_registration::reset() AZO_NOEXCEPT
	{
		if (m_registry != nullptr)
		{
			m_registry->remove_snapshot(*m_source);
			m_registry = nullptr;
		}

		m_source.reset();
	}

	publish_registration::publish_registration(metrics_registry & registry, std::shared_ptr<const publish_source> source) AZO_NOEXCEPT
		: m_registry(&registry),
		  m_source(std::move(source))
	{
	}

	publish_registration::~publish_registration()
	{
		reset();
	}

	publish_registration::publish_registration(publish_registration && other) AZO_NOEXCEPT : m_registry(std::exchange(other.m_registry, nullptr)),
																							 m_source(std::move(other.m_source))
	{
	}

	publish_registration & publish_registration::operator=(publish_registration && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			reset();
			m_registry = std::exchange(other.m_registry, nullptr);
			m_source   = std::move(other.m_source);
		}

		return *this;
	}

	void publish_registration::reset() AZO_NOEXCEPT
	{
		if (m_registry != nullptr)
		{
			m_registry->remove_publish(*m_source);
			m_registry = nullptr;
		}

		m_source.reset();
	}

	metrics_registry::metrics_registry(std::size_t capacity)
		: m_capacity(std::min<std::size_t>(capacity, std::numeric_limits<std::uint32_t>::max())),
		  m_chunks((m_capacity + ChunkSize - 1) / ChunkSize),
		  m_ownedChunks(m_chunks.size())
	{
	}

	metrics_registry::~metrics_registry() = default;

	std::size_t metrics_registry::capacity() const AZO_NOEXCEPT
	{
		return m_capacity;
	}

	metrics_registry::slot * metrics_registry::slotAt(std::uint32_t index) const AZO_NOEXCEPT
	{
		if (index >= m_capacity)
		{
			return nullptr;
		}

		slot * chunk = at(m_chunks, index / ChunkSize).load(std::memory_order_acquire);

		return chunk == nullptr ? nullptr : &span_at(std::span(chunk, ChunkSize), index % ChunkSize);
	}

	std::expected<metric_id, metric_add_error> metrics_registry::add(
		std::string_view name, metric_kind kind, std::string_view unit, std::string_view description)
	{
		if (!is_valid_metric_name(name))
		{
			return std::unexpected(metric_add_error::eInvalidName);
		}

		std::string ownedName(name);
		std::string ownedUnit(unit);
		std::string ownedDescription(description);

		AZO_PROFILE_ZONE("Metrics::add");
		AZO_PROFILE_ZONE_TEXT(name.data(), name.size());
		const std::scoped_lock guard(m_lock);

		if (m_byName.contains(name))
		{
			return std::unexpected(metric_add_error::eDuplicate);
		}

		std::uint32_t index = 0;

		if (m_slotCount < m_capacity)
		{
			index = m_slotCount;
			if (index % ChunkSize == 0)
			{
				std::unique_ptr<azo::array<slot, ChunkSize>> & owned = at(m_ownedChunks, index / ChunkSize);
				owned												 = std::make_unique<azo::array<slot, ChunkSize>>();
				at(m_chunks, index / ChunkSize).store(owned->data(), std::memory_order_release);
			}

			++m_slotCount;
		}
		else if (!m_free.empty())
		{
			index = m_free.front();
			m_free.pop_front();
		}
		else
		{
			return std::unexpected(metric_add_error::eFull);
		}

		metrics_registry::slot & slot = *slotAt(index);
		slot.name					  = ownedName;
		slot.unit					  = std::move(ownedUnit);
		slot.description			  = std::move(ownedDescription);
		slot.kind					  = kind;

		const std::uint64_t live	  = slot.state.fetch_add(GenerationStep, std::memory_order_acq_rel) + GenerationStep;
		m_byName.emplace(std::move(ownedName), index);

		return metric_id{
			.index		= index,
			.generation = static_cast<std::uint32_t>(live >> 32),
		};
	}

	std::expected<scoped_metric, metric_add_error> metrics_registry::add_scoped(
		std::string_view name, metric_kind kind, std::string_view unit, std::string_view description)
	{
		std::expected<metric_id, metric_add_error> id = add(name, kind, unit, description);
		if (!id)
		{
			return std::unexpected(id.error());
		}

		return scoped_metric(*this, *id);
	}

	bool metrics_registry::remove(metric_id id) AZO_NOEXCEPT
	{
		metrics_registry::slot * slot = slotAt(id.index);
		if (slot == nullptr)
		{
			return false;
		}

		{
			const std::scoped_lock guard(m_lock);

			if (slot->generation() != id.generation || (id.generation & 1U) == 0)
			{
				return false;
			}

			slot->state.fetch_add(GenerationStep, std::memory_order_acq_rel);
			m_byName.erase(slot->name);
		}

		// Writers that were admitted under the old generation finish before the slot can be handed out again.
		slot->wait_until_idle();
		slot->reset_values();
		const std::scoped_lock guard(m_lock);
		m_free.push_back(id.index);

		return true;
	}

	void metrics_registry::count(metric_id id, std::int64_t delta) AZO_NOEXCEPT
	{
		metrics_registry::slot * slot = slotAt(id.index);
		if (slot != nullptr && slot->enter(id.generation))
		{
			slot->total.fetch_add(delta, std::memory_order_relaxed);
			slot->leave();
		}
	}

	void metrics_registry::set(metric_id id, double value) AZO_NOEXCEPT
	{
		metrics_registry::slot * slot = slotAt(id.index);
		if (slot != nullptr && slot->enter(id.generation))
		{
			slot->value.store(value, std::memory_order_relaxed);
			slot->leave();
		}
	}

	void metrics_registry::time(metric_id id, double milliseconds) AZO_NOEXCEPT
	{
		metrics_registry::slot * slot = slotAt(id.index);
		if (slot != nullptr && slot->enter(id.generation))
		{
			slot->samples.fetch_add(1, std::memory_order_relaxed);
			slot->sum.fetch_add(milliseconds, std::memory_order_relaxed);
			AZO_DISCARD(azo::atomic_fetch_min_explicit(&slot->min, milliseconds, std::memory_order_relaxed));
			AZO_DISCARD(azo::atomic_fetch_max_explicit(&slot->max, milliseconds, std::memory_order_relaxed));
			slot->leave();
		}
	}

	void metrics_registry::publish_frame(std::uint64_t frameIndex)
	{
		AZO_PROFILE_ZONE("Metrics::publish_frame");
		const std::scoped_lock publishGuard(m_publishLock);
		m_publishingThread.store(std::this_thread::get_id(), std::memory_order_relaxed);
		runPublishers();
		m_publishingThread.store(std::thread::id{}, std::memory_order_relaxed);

		auto frame		  = std::make_shared<metrics_frame>();
		frame->frameIndex = frameIndex;
		frame->published  = true;

		azo::vector<std::pair<std::uint32_t, std::uint32_t>> live;
		{
			AZO_PROFILE_ZONE("Metrics::publish_frame collect live");
			const std::scoped_lock guard(m_lock);
			frame->samples.reserve(m_byName.size());
			live.reserve(m_byName.size());
			for (const auto & [name, index] : m_byName)
			{
				const metrics_registry::slot & slot = *slotAt(index);
				metric_sample & sample				= frame->samples.emplace_back();
				sample.name							= name;
				sample.unit							= slot.unit;
				sample.kind							= slot.kind;
				live.emplace_back(index, slot.generation());
			}

			if (m_lastTotals.size() < m_slotCount)
			{
				m_lastTotals.resize(m_slotCount, 0);
				m_lastGenerations.resize(m_slotCount, 0);
			}
		}

		std::size_t kept = 0;
		for (std::size_t i = 0; i < live.size(); ++i)
		{
			const auto [index, generation] = azo::at(live, i);
			metrics_registry::slot & slot  = *slotAt(index);
			if (!slot.enter(generation))
			{
				continue;
			}

			metric_sample & sample = azo::at(frame->samples, i);
			switch (sample.kind)
			{
			case metric_kind::eCounter:
			{
				sample.total				 = slot.total.load(std::memory_order_relaxed);
				sample.delta				 = azo::at(m_lastGenerations, index) == generation ? sample.total - azo::at(m_lastTotals, index) : sample.total;
				azo::at(m_lastTotals, index) = sample.total;
				azo::at(m_lastGenerations, index) = generation;
				break;
			}

			case metric_kind::eGauge: sample.value = slot.value.load(std::memory_order_relaxed); break;
			case metric_kind::eTiming:
			{
				sample.samples	 = slot.samples.exchange(0, std::memory_order_relaxed);
				sample.sum		 = slot.sum.exchange(0.0, std::memory_order_relaxed);
				const double min = slot.min.exchange(std::numeric_limits<double>::infinity(), std::memory_order_relaxed);
				const double max = slot.max.exchange(-std::numeric_limits<double>::infinity(), std::memory_order_relaxed);
				sample.min		 = sample.samples == 0 ? 0.0 : min;
				sample.max		 = sample.samples == 0 ? 0.0 : max;
				break;
			}

			}

			slot.leave();

			if (kept != i)
			{
				azo::at(frame->samples, kept) = std::move(sample);
			}

			++kept;
		}

		frame->samples.resize(kept);
		AZO_PROFILE_ZONE_VALUE(kept);

		std::shared_ptr<const metrics_frame> previous = std::move(frame);
		{
			const std::scoped_lock guard(m_frameLock);
			std::swap(previous, m_current);
		}
	}

	metrics_frame metrics_registry::read(std::string_view prefix) const
	{
		AZO_PROFILE_ZONE("Metrics::read");
		if (!prefix.empty())
		{
			AZO_PROFILE_ZONE_TEXT(prefix.data(), prefix.size());
		}

		std::shared_ptr<const metrics_frame> current;
		{
			const std::scoped_lock guard(m_frameLock);
			current = m_current;
		}

		metrics_frame out;
		if (!current)
		{
			return out;
		}

		out.frameIndex = current->frameIndex;
		out.published  = true;
		for (const metric_sample & sample : current->samples)
		{
			if (in_namespace(sample.name, prefix))
			{
				out.samples.push_back(sample);
			}
		}

		return out;
	}

	azo::vector<metric_info> metrics_registry::list(std::string_view prefix) const
	{
		AZO_PROFILE_ZONE("Metrics::list");
		if (!prefix.empty())
		{
			AZO_PROFILE_ZONE_TEXT(prefix.data(), prefix.size());
		}

		azo::vector<metric_info> out;
		const std::scoped_lock guard(m_lock);

		for (auto at = m_byName.lower_bound(prefix); at != m_byName.end() && at->first.starts_with(prefix); ++at)
		{
			if (!in_namespace(at->first, prefix))
			{
				continue;
			}

			const metrics_registry::slot & slot = *slotAt(at->second);
			out.push_back(metric_info{
				.name		 = at->first,
				.unit		 = slot.unit,
				.description = slot.description,
				.kind		 = slot.kind,
			});
		}

		return out;
	}

	std::size_t metrics_registry::size() const
	{
		const std::scoped_lock guard(m_lock);

		return m_byName.size();
	}

	std::expected<snapshot_registration, metric_add_error> metrics_registry::add_snapshot(
		std::string name, std::string description, snapshot_thread thread, snapshot_builder build)
	{
		if (!is_valid_metric_name(name))
		{
			return std::unexpected(metric_add_error::eInvalidName);
		}

		if (!build)
		{
			return std::unexpected(metric_add_error::eNoBuilder);
		}

		auto source = std::make_shared<const snapshot_source>(snapshot_source{
			.name		 = std::move(name),
			.description = std::move(description),
			.thread		 = thread,
			.build		 = std::move(build),
		});

		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_snapshots, source->name, {}, &snapshot_source::name);
		if (at != m_snapshots.end() && (*at)->name == source->name)
		{
			return std::unexpected(metric_add_error::eDuplicate);
		}

		m_snapshots.insert(at, source);

		return snapshot_registration(*this, std::move(source));
	}

	bool metrics_registry::remove_snapshot(std::string_view name) AZO_NOEXCEPT
	{
		// Declared before the guard so the builder's destructor runs after the spin lock is released.
		// ReSharper disable once CppJoinDeclarationAndAssignment
		std::shared_ptr<const snapshot_source> removed;
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_snapshots, name, {}, &snapshot_source::name);
		if (at == m_snapshots.end() || (*at)->name != name)
		{
			return false;
		}

		removed = std::move(*at);
		m_snapshots.erase(at);

		return true;
	}

	bool metrics_registry::remove_snapshot(const snapshot_source & source) AZO_NOEXCEPT
	{
		// ReSharper disable once CppJoinDeclarationAndAssignment
		std::shared_ptr<const snapshot_source> removed;
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_snapshots, source.name, {}, &snapshot_source::name);
		if (at == m_snapshots.end() || at->get() != &source)
		{
			return false;
		}

		removed = std::move(*at);
		m_snapshots.erase(at);

		return true;
	}

	std::shared_ptr<const snapshot_source> metrics_registry::find_snapshot(std::string_view name) const
	{
		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_snapshots, name, {}, &snapshot_source::name);
		if (at == m_snapshots.end() || (*at)->name != name)
		{
			return nullptr;
		}

		return *at;
	}

	azo::vector<std::shared_ptr<const snapshot_source>> metrics_registry::snapshots() const
	{
		const std::scoped_lock guard(m_lock);

		return m_snapshots;
	}

	std::expected<publish_registration, metric_add_error> metrics_registry::add_publish(std::string name, publish_callback callback)
	{
		if (!is_valid_metric_name(name))
		{
			return std::unexpected(metric_add_error::eInvalidName);
		}

		if (!callback)
		{
			return std::unexpected(metric_add_error::eNoBuilder);
		}

		auto source = std::make_shared<const publish_source>(publish_source{
			.name = std::move(name),
			.run  = std::move(callback),
		});

		const std::scoped_lock guard(m_lock);
		const auto at = std::ranges::lower_bound(m_publishers, source->name, {}, &publish_source::name);
		if (at != m_publishers.end() && (*at)->name == source->name)
		{
			return std::unexpected(metric_add_error::eDuplicate);
		}

		m_publishers.insert(at, source);

		return publish_registration(*this, std::move(source));
	}

	bool metrics_registry::remove_publish(const publish_source & source) AZO_NOEXCEPT
	{
		// ReSharper disable once CppJoinDeclarationAndAssignment
		std::shared_ptr<const publish_source> removed;
		{
			const std::scoped_lock guard(m_lock);
			const auto at = std::ranges::lower_bound(m_publishers, source.name, {}, &publish_source::name);
			if (at == m_publishers.end() || at->get() != &source)
			{
				return false;
			}

			removed = std::move(*at);
			m_publishers.erase(at);
		}

		// Wait for any publish that still holds the callback before its captures are freed.
		if (m_publishingThread.load(std::memory_order_relaxed) != std::this_thread::get_id())
		{
			const std::scoped_lock wait(m_publishLock);
		}

		return true;
	}

	azo::vector<std::string> metrics_registry::publish_names() const
	{
		azo::vector<std::string> names;
		const std::scoped_lock guard(m_lock);
		names.reserve(m_publishers.size());
		for (const std::shared_ptr<const publish_source> & source : m_publishers)
		{
			names.push_back(source->name);
		}

		return names;
	}

	void metrics_registry::runPublishers()
	{
		AZO_PROFILE_ZONE("Metrics::run_publishers");
		azo::vector<std::shared_ptr<const publish_source>> publishers;
		{
			const std::scoped_lock guard(m_lock);
			publishers = m_publishers;
		}

		AZO_PROFILE_ZONE_VALUE(publishers.size());
		for (const std::shared_ptr<const publish_source> & source : publishers)
		{
#if AZOTH_COMPILER_EXCEPTIONS
			try
#endif
			{
				AZO_PROFILE_ZONE_DYNAMIC(source->name.c_str());
				source->run(*this);
			}
#if AZOTH_COMPILER_EXCEPTIONS
			catch (...)
			{
				AZO_LOG_ERROR(Metrics, "publish callback {} threw and was removed", source->name);
				remove_publish(*source);
			}
#endif
		}
	}

	metrics_registry & global_metrics_registry() AZO_NOEXCEPT
	{
		static metrics_registry s_Registry;

		return s_Registry;
	}
} // namespace azo
