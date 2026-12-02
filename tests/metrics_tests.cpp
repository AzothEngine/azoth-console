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

#include "azoth/base/config/platform.hpp"
#include "azoth/base/pp/discard.hpp"
#include "azoth/console/command_json.hpp"
#include "azoth/console/command_registry.hpp"
#include "azoth/console/metrics.hpp"
#include "azoth/console/provider_scope.hpp"
#include "azoth/core/debug/bounds.hpp"
#include "azoth/core/stl/vector.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace
{
	using namespace azo;
	using namespace std::chrono_literals;

	const metric_sample * Find(const metrics_frame & frame, std::string_view name)
	{
		for (const metric_sample & sample : frame.samples)
		{
			if (sample.name == name)
			{
				return &sample;
			}
		}

		return nullptr;
	}

	command_desc command(std::string name)
	{
		return command_desc{
			.name		 = std::move(name),
			.description = "test",
			.handler	 = command_handler{ [](std::string_view)
				{
					return command_done("null");
				} },
		};
	}

	TEST(MetricsRegistry, CountersGaugesAndTimingsPublishPerFrame)
	{
		metrics_registry metrics;
		const metric_id jobs  = *metrics.add("exec.jobs", metric_kind::eCounter, "jobs");
		const metric_id depth = *metrics.add("exec.depth", metric_kind::eGauge);
		const metric_id cull  = *metrics.add("render.cull", metric_kind::eTiming, "ms");

		EXPECT_FALSE(metrics.read().published);
		metrics.count(jobs, 3);
		metrics.set(depth, 1.5);
		metrics.time(cull, 2.0);
		metrics.time(cull, 4.0);
		EXPECT_FALSE(metrics.read().published);

		metrics.publish_frame(1);
		metrics_frame frame = metrics.read();
		ASSERT_TRUE(frame.published);
		EXPECT_EQ(frame.frameIndex, 1U);
		ASSERT_EQ(frame.samples.size(), 3U);
		EXPECT_EQ(Find(frame, "exec.jobs")->total, 3);
		EXPECT_EQ(Find(frame, "exec.jobs")->delta, 3);
		EXPECT_EQ(Find(frame, "exec.jobs")->unit, "jobs");
		EXPECT_DOUBLE_EQ(Find(frame, "exec.depth")->value, 1.5);
		EXPECT_EQ(Find(frame, "render.cull")->samples, 2U);
		EXPECT_DOUBLE_EQ(Find(frame, "render.cull")->sum, 6.0);
		EXPECT_DOUBLE_EQ(Find(frame, "render.cull")->min, 2.0);
		EXPECT_DOUBLE_EQ(Find(frame, "render.cull")->max, 4.0);

		metrics.count(jobs, 2);
		EXPECT_EQ(Find(metrics.read(), "exec.jobs")->total, 3);
		metrics.publish_frame(2);
		frame = metrics.read();
		EXPECT_EQ(Find(frame, "exec.jobs")->total, 5);
		EXPECT_EQ(Find(frame, "exec.jobs")->delta, 2);
		EXPECT_DOUBLE_EQ(Find(frame, "exec.depth")->value, 1.5);
		EXPECT_EQ(Find(frame, "render.cull")->samples, 0U);
		EXPECT_DOUBLE_EQ(Find(frame, "render.cull")->min, 0.0);
		EXPECT_DOUBLE_EQ(Find(frame, "render.cull")->max, 0.0);
	}

	TEST(MetricsRegistry, PrefixSelectsOneNamespace)
	{
		metrics_registry metrics;
		AZO_DISCARD(*metrics.add("render", metric_kind::eCounter));
		AZO_DISCARD(*metrics.add("render.draws", metric_kind::eCounter));
		AZO_DISCARD(*metrics.add("render.cull.visible", metric_kind::eGauge));
		AZO_DISCARD(*metrics.add("renderer.other", metric_kind::eCounter));
		AZO_DISCARD(*metrics.add("exec.jobs", metric_kind::eCounter));
		metrics.publish_frame(1);

		azo::vector<std::string> listed;
		for (const metric_info & info : metrics.list("render"))
		{
			listed.push_back(info.name);
		}

		EXPECT_EQ(listed, (azo::vector<std::string>{ "render", "render.cull.visible", "render.draws" }));
		EXPECT_EQ(metrics.read("render").samples.size(), 3U);
		EXPECT_EQ(metrics.read("render.cull").samples.size(), 1U);
		EXPECT_EQ(metrics.read().samples.size(), 5U);
		EXPECT_EQ(metrics.list().size(), 5U);
	}

	TEST(MetricsRegistry, DotTerminatedPrefixSelectsTheNamespaceBelowIt)
	{
		metrics_registry metrics;
		AZO_DISCARD(*metrics.add("render", metric_kind::eCounter));
		AZO_DISCARD(*metrics.add("render.draws", metric_kind::eCounter));
		AZO_DISCARD(*metrics.add("render.cull.visible", metric_kind::eGauge));
		AZO_DISCARD(*metrics.add("renderer.other", metric_kind::eCounter));
		metrics.publish_frame(1);

		azo::vector<std::string> listed;
		for (const metric_info & info : metrics.list("render."))
		{
			listed.push_back(info.name);
		}

		EXPECT_EQ(listed, (azo::vector<std::string>{ "render.cull.visible", "render.draws" }));
		EXPECT_EQ(metrics.read("render.").samples.size(), 2U);
		EXPECT_EQ(metrics.read("render.cull.").samples.size(), 1U);
	}

	TEST(MetricsRegistry, RefusesBadNamesAndDuplicates)
	{
		metrics_registry metrics;
		for (const char * name : { "", ".a", "a.", "a..b", "Render.x", "render.X", "1render", "render.1x", "render x", "render-x", "_render" })
		{
			EXPECT_EQ(metrics.add(name, metric_kind::eCounter).error(), metric_add_error::eInvalidName) << name;
		}

		EXPECT_TRUE(metrics.add("render.cull_visible2", metric_kind::eCounter).has_value());
		EXPECT_EQ(metrics.add("render.cull_visible2", metric_kind::eGauge).error(), metric_add_error::eDuplicate);

		EXPECT_EQ(metrics.add(std::string(129, 'a'), metric_kind::eCounter).error(), metric_add_error::eInvalidName);
		EXPECT_TRUE(metrics.add(std::string(128, 'a'), metric_kind::eCounter).has_value());
	}

	TEST(MetricsRegistry, CapacityIsAHardLimit)
	{
		metrics_registry metrics(4);
		azo::vector<metric_id> ids;
		for (int i = 0; i < 4; ++i)
		{
			std::expected<metric_id, metric_add_error> id = metrics.add("m.n" + std::to_string(i), metric_kind::eCounter);
			ASSERT_TRUE(id.has_value());
			ids.push_back(*id);
		}

		EXPECT_EQ(metrics.add("m.full", metric_kind::eCounter).error(), metric_add_error::eFull);
		EXPECT_EQ(metrics.size(), 4U);

		EXPECT_TRUE(metrics.remove(azo::at(ids, 2)));
		EXPECT_TRUE(metrics.add("m.full", metric_kind::eCounter).has_value());
		EXPECT_EQ(metrics.add("m.more", metric_kind::eCounter).error(), metric_add_error::eFull);
	}

	TEST(MetricsRegistry, RemovedIdNeverReachesTheMetricThatReusesItsSlot)
	{
		metrics_registry metrics(1);
		const metric_id old = *metrics.add("a.old", metric_kind::eCounter);
		metrics.count(old, 7);
		ASSERT_TRUE(metrics.remove(old));
		const metric_id fresh = *metrics.add("a.fresh", metric_kind::eCounter);
		ASSERT_EQ(fresh.index, old.index);
		EXPECT_NE(fresh.generation, old.generation);

		metrics.count(old, 100);
		metrics.set(old, 1.0);
		metrics.time(old, 1.0);
		EXPECT_FALSE(metrics.remove(old));
		metrics.count(fresh, 1);
		metrics.publish_frame(1);
		const metrics_frame frame = metrics.read();
		ASSERT_EQ(frame.samples.size(), 1U);
		EXPECT_EQ(azo::at(frame.samples, 0).name, "a.fresh");
		EXPECT_EQ(azo::at(frame.samples, 0).total, 1);
		EXPECT_EQ(azo::at(frame.samples, 0).delta, 1);
		metrics.count(metric_id{}, 5);
	}

	TEST(MetricsRegistry, StaleWritersRacingARemoveNeverLeakIntoTheNextMetric)
	{
		metrics_registry metrics(1);
		std::atomic<metric_id> target{ *metrics.add("race.r0", metric_kind::eCounter) };
		std::atomic<bool> stop{ false };
		azo::vector<std::thread> writers;
		writers.reserve(4);
		for (int i = 0; i < 4; ++i)
		{
			writers.emplace_back(
				[&]
				{
					while (!stop.load(std::memory_order_relaxed))
					{
						metrics.count(target.load(), 1);
					}
				});
		}

		for (int round = 1; round <= 300; ++round)
		{
			const metric_id old = target.load();
			if (!metrics.remove(old))
			{
				ADD_FAILURE() << "remove failed in round " << round << " for generation " << old.generation;
				break;
			}

			const metric_id fresh = *metrics.add("race.r" + std::to_string(round), metric_kind::eCounter);
			std::this_thread::sleep_for(50us);
			metrics.publish_frame(static_cast<std::uint64_t>(round));
			// Writers still hold old, so the new metric must read zero until it is published to them.
			const metrics_frame frame = metrics.read();
			EXPECT_EQ(frame.samples.size(), 1U);
			EXPECT_TRUE(!frame.samples.empty() && azo::at(frame.samples, 0).total == 0) << round;
			target.store(fresh);
		}

		stop.store(true);

		for (std::thread & writer : writers)
		{
			writer.join();
		}
	}

	TEST(MetricsRegistry, ManyThreadsHammerOneSlotWhilePublishAndReadRun)
	{
		metrics_registry metrics;
		const metric_id hits	= *metrics.add("hammer.hits", metric_kind::eCounter);
		const metric_id level	= *metrics.add("hammer.level", metric_kind::eGauge);
		const metric_id latency = *metrics.add("hammer.latency", metric_kind::eTiming, "ms");
		constexpr int threads	= 8;
		constexpr int writes	= 20000;

		std::atomic<bool> stop{ false };
		std::uint64_t timedSamples = 0;
		double timedSum			   = 0.0;
		std::uint64_t frameIndex   = 0;
		std::thread publisher(
			[&]
			{
				while (!stop.load())
				{
					metrics.publish_frame(++frameIndex);
					const metrics_frame frame = metrics.read("hammer.latency");
					timedSamples += azo::at(frame.samples, 0).samples;
					timedSum += azo::at(frame.samples, 0).sum;
				}
			});

		std::thread reader(
			[&]
			{
				std::int64_t last = 0;
				while (!stop.load())
				{
					const metrics_frame frame = metrics.read();
					if (const metric_sample * sample = Find(frame, "hammer.hits"))
					{
						EXPECT_GE(sample->total, last);
						last = sample->total;
					}
				}
			});
		azo::vector<std::thread> writers;
		writers.reserve(threads);
		for (int t = 0; t < threads; ++t)
		{
			writers.emplace_back(
				[&, t]
				{
					for (int i = 0; i < writes; ++i)
					{
						metrics.count(hits, 1);
						metrics.set(level, static_cast<double>(t));
						metrics.time(latency, 1.0);
					}
				});
		}

		for (std::thread & writer : writers)
		{
			writer.join();
		}

		stop.store(true);
		publisher.join();
		reader.join();

		metrics.publish_frame(++frameIndex);
		const metrics_frame frame = metrics.read();
		timedSamples += Find(frame, "hammer.latency")->samples;
		timedSum += Find(frame, "hammer.latency")->sum;
		EXPECT_EQ(Find(frame, "hammer.hits")->total, std::int64_t{ threads } * writes);
		EXPECT_EQ(timedSamples, std::uint64_t{ threads } * writes);
		EXPECT_DOUBLE_EQ(timedSum, static_cast<double>(threads) * writes);
		const double lastLevel = Find(frame, "hammer.level")->value;
		EXPECT_GE(lastLevel, 0.0);
		EXPECT_LT(lastLevel, static_cast<double>(threads));
	}

	TEST(MetricsRegistry, AddAndRemoveAcrossChunksNeverMoveALiveSlot)
	{
		metrics_registry metrics(3 * metrics_registry::ChunkSize);
		const metric_id steady = *metrics.add("steady.hits", metric_kind::eCounter);
		std::atomic<bool> stop{ false };
		std::atomic<std::int64_t> written{ 0 };
		std::thread writer(
			[&]
			{
				while (!stop.load(std::memory_order_relaxed))
				{
					metrics.count(steady, 1);
					written.fetch_add(1, std::memory_order_relaxed);
				}
			});
		azo::vector<std::thread> churners;
		churners.reserve(2);
		for (int c = 0; c < 2; ++c)
		{
			churners.emplace_back(
				[&, c]
				{
					azo::vector<metric_id> mine;
					for (std::size_t i = 0; i < metrics_registry::ChunkSize + 40; ++i)
					{
						mine.push_back(*metrics.add("churn.c" + std::to_string(c) + "_" + std::to_string(i), metric_kind::eCounter));
						metrics.count(mine.back(), 1);
					}

					for (std::size_t i = 0; i < mine.size(); i += 2)
					{
						EXPECT_TRUE(metrics.remove(azo::at(mine, i)));
					}
				});
		}

		for (std::thread & churner : churners)
		{
			churner.join();
		}

		stop.store(true);
		writer.join();
		metrics.publish_frame(1);
		const metrics_frame frame = metrics.read();
		EXPECT_EQ(Find(frame, "steady.hits")->total, written.load());
		EXPECT_EQ(metrics.size(), 1U + metrics_registry::ChunkSize + 40U);
		for (const metric_sample & sample : frame.samples)
		{
			EXPECT_EQ(sample.total, sample.name == "steady.hits" ? written.load() : 1) << sample.name;
		}
	}

	TEST(MetricsRegistry, PublishCallbacksRunInsidePublishFrame)
	{
		metrics_registry metrics;
		const metric_id visible = *metrics.add("render.cull.visible", metric_kind::eGauge);
		int culled				= 24;
		std::thread::id ranOn;
		std::expected<publish_registration, metric_add_error> callback = metrics.add_publish("render.cull",
			publish_callback{ [&culled, &ranOn, visible](metrics_registry & registry)
				{
					ranOn = std::this_thread::get_id();
					registry.set(visible, static_cast<double>(culled));
				} });
		ASSERT_TRUE(callback.has_value());
		EXPECT_EQ(metrics.add_publish("render.cull", publish_callback{ [](metrics_registry &) {} }).error(), metric_add_error::eDuplicate);
		EXPECT_EQ(metrics.add_publish("render.none", publish_callback{}).error(), metric_add_error::eNoBuilder);
		EXPECT_EQ(metrics.publish_names(), azo::vector<std::string>{ "render.cull" });

		metrics.publish_frame(1);
		EXPECT_EQ(ranOn, std::this_thread::get_id());
		EXPECT_DOUBLE_EQ(Find(metrics.read(), "render.cull.visible")->value, 24.0);

		callback->reset();
		culled = 7;
		metrics.publish_frame(2);
		EXPECT_DOUBLE_EQ(Find(metrics.read(), "render.cull.visible")->value, 24.0);
		EXPECT_TRUE(metrics.publish_names().empty());
	}

	TEST(MetricsRegistry, ACallbackMayRemoveMetricsAndItselfWithoutDeadlock)
	{
		metrics_registry metrics;
		std::optional<scoped_metric> doomed = *metrics.add_scoped("doomed.metric", metric_kind::eCounter);
		std::optional<publish_registration> self;
		int runs = 0;
		self	 = *metrics.add_publish("doomed.callback",
			publish_callback{ [&](metrics_registry &)
				{
					++runs;
					doomed.reset();
					self.reset();
				} });
		metrics.publish_frame(1);
		metrics.publish_frame(2);
		EXPECT_EQ(runs, 1);
		EXPECT_TRUE(metrics.read().samples.empty());
	}

	TEST(MetricsRegistry, RemovingACallbackWaitsForAPublishOnAnotherThread)
	{
		metrics_registry metrics;
		std::atomic<bool> inside{ false };
		std::atomic<bool> finished{ false };
		publish_registration slow = *metrics.add_publish("slow.callback",
			publish_callback{ [&](metrics_registry &)
				{
					inside.store(true);
					std::this_thread::sleep_for(100ms);
					finished.store(true);
				} });

		std::thread frame(
			[&]
			{
				metrics.publish_frame(1);
			});

		while (!inside.load())
		{
			std::this_thread::yield();
		}

		slow.reset();
		EXPECT_TRUE(finished.load());
		frame.join();
	}

#if AZOTH_COMPILER_EXCEPTIONS
	TEST(MetricsRegistry, AThrowingCallbackIsRemovedAndTheOthersStillRun)
	{
		metrics_registry metrics;
		const metric_id after	  = *metrics.add("zz.after", metric_kind::eCounter);
		int throws				  = 0;
		publish_registration bad  = *metrics.add_publish("aa.bad",
			publish_callback{ [&throws](metrics_registry &)
				{
					++throws;
					throw std::runtime_error("broken provider");
				} });

		publish_registration good = *metrics.add_publish("zz.good",
			publish_callback{ [after](metrics_registry & registry)
				{
					registry.count(after, 1);
				} });
		metrics.publish_frame(1);
		metrics.publish_frame(2);
		EXPECT_EQ(throws, 1);
		EXPECT_EQ(metrics.publish_names(), azo::vector<std::string>{ "zz.good" });
		EXPECT_EQ(Find(metrics.read(), "zz.after")->total, 2);
	}
#endif

	TEST(MetricsRegistry, SnapshotsAreNamedSortedAndRemovable)
	{
		metrics_registry metrics;
		std::expected<snapshot_registration, metric_add_error> b = metrics.add_snapshot("scene.stats",
			"entity counts",
			snapshot_thread::eFrame,
			snapshot_builder{ []
				{
					return std::string(R"({"entities":3})");
				} });

		std::expected<snapshot_registration, metric_add_error> a = metrics.add_snapshot("exec.workers",
			"worker state",
			snapshot_thread::eAny,
			snapshot_builder{ []
				{
					return std::string("[]");
				} });
		ASSERT_TRUE(a.has_value());
		ASSERT_TRUE(b.has_value());
		EXPECT_EQ(metrics
					  .add_snapshot("scene.stats",
						  "",
						  snapshot_thread::eAny,
						  snapshot_builder{ []
							  {
								  return std::string("1");
							  } })
					  .error(),
			metric_add_error::eDuplicate);
		EXPECT_EQ(metrics
					  .add_snapshot("Scene",
						  "",
						  snapshot_thread::eAny,
						  snapshot_builder{ []
							  {
								  return std::string("1");
							  } })
					  .error(),
			metric_add_error::eInvalidName);
		EXPECT_EQ(metrics.add_snapshot("scene.none", "", snapshot_thread::eAny, snapshot_builder{}).error(), metric_add_error::eNoBuilder);

		const auto all = metrics.snapshots();
		ASSERT_EQ(all.size(), 2U);
		EXPECT_EQ(azo::at(all, 0)->name, "exec.workers");
		EXPECT_EQ(azo::at(all, 1)->name, "scene.stats");
		ASSERT_NE(metrics.find_snapshot("scene.stats"), nullptr);
		EXPECT_EQ(metrics.find_snapshot("scene.stats")->build(), R"({"entities":3})");
		b->reset();
		EXPECT_EQ(metrics.find_snapshot("scene.stats"), nullptr);
		EXPECT_TRUE(metrics.remove_snapshot("exec.workers"));
		a->reset();
		EXPECT_TRUE(metrics.snapshots().empty());
	}

	TEST(CommandRegistryScopes, AddScopedRemovesOnDestruction)
	{
		command_registry registry;
		{
			std::expected<command_registration, command_add_error> registration = registry.add_scoped(command("render.reload"));
			ASSERT_TRUE(registration.has_value());
			EXPECT_TRUE(registration->active());
			EXPECT_NE(registry.find("render.reload"), nullptr);
			EXPECT_EQ(registry.add_scoped(command("render.reload")).error(), command_add_error::eDuplicate);
		}

		EXPECT_EQ(registry.find("render.reload"), nullptr);
	}

	TEST(CommandRegistryScopes, AStaleRegistrationLeavesItsReplacementAlone)
	{
		command_registry registry;
		command_registration first = *registry.add_scoped(command("render.reload"));
		ASSERT_TRUE(registry.remove("render.reload"));
		ASSERT_TRUE(registry.add(command("render.reload")).has_value());
		first.reset();
		EXPECT_NE(registry.find("render.reload"), nullptr);
	}

	TEST(CommandRegistryScopes, RemoveNamespaceTakesOnlyThatNamespace)
	{
		command_registry registry;
		for (const char * name : { "rend", "render", "render.a", "render.b.c", "renderer.x", "renders", "scene.query" })
		{
			ASSERT_TRUE(registry.add(command(name)).has_value()) << name;
		}

		EXPECT_EQ(registry.remove_namespace("render"), 3U);

		azo::vector<std::string> left;
		for (const auto & command : registry.snapshot())
		{
			left.push_back(command->name);
		}

		EXPECT_EQ(left, (azo::vector<std::string>{ "rend", "renderer.x", "renders", "scene.query" }));
		EXPECT_EQ(registry.remove_namespace("missing"), 0U);
	}

	TEST(CommandRegistryScopes, CategoryDefaultsToControl)
	{
		command_registry registry;
		command_desc diagnostic = command("exec.stats");
		diagnostic.category		= command_category::eDiagnostic;
		ASSERT_TRUE(registry.add(std::move(diagnostic)).has_value());
		ASSERT_TRUE(registry.add(command("engine.pause")).has_value());
		EXPECT_EQ(registry.find("exec.stats")->category, command_category::eDiagnostic);
		EXPECT_EQ(registry.find("engine.pause")->category, command_category::eControl);
	}

	TEST(ProviderScope, ReleasesCommandsMetricsSnapshotsAndCallbacksTogether)
	{
		command_registry commands;
		metrics_registry metrics;
		std::optional<provider_scope> scope(std::in_place, commands, metrics);
		ASSERT_TRUE(scope->command(command("exec.stats")).has_value());
		EXPECT_EQ(scope->command(command("exec.stats")).error(), command_add_error::eDuplicate);

		const metric_id jobs = *scope->metric("exec.jobs", metric_kind::eCounter);
		ASSERT_TRUE(scope
				->snapshot("exec.workers",
					"",
					snapshot_thread::eAny,
					snapshot_builder{ []
						{
							return std::string("[]");
						} })
				.has_value());
		ASSERT_TRUE(scope
				->on_publish("exec.publish",
					publish_callback{ [jobs](metrics_registry & registry)
						{
							registry.count(jobs, 1);
						} })
				.has_value());
		EXPECT_FALSE(scope->empty());

		provider_scope moved = std::move(*scope);
		scope.reset();
		EXPECT_NE(commands.find("exec.stats"), nullptr);

		metrics.publish_frame(1);
		EXPECT_EQ(Find(metrics.read(), "exec.jobs")->total, 1);

		moved.reset();
		EXPECT_TRUE(moved.empty());
		EXPECT_EQ(commands.size(), 0U);
		EXPECT_EQ(metrics.size(), 0U);
		EXPECT_TRUE(metrics.snapshots().empty());
		EXPECT_TRUE(metrics.publish_names().empty());
		metrics.count(jobs, 5);
		metrics.publish_frame(2);
		EXPECT_TRUE(metrics.read().samples.empty());
	}

	TEST(CommandJson, NumbersAreAlwaysValidJson)
	{
		command_json::builder builder;
		builder.start_array();
		command_json::number(builder, 1.5);
		builder.append_comma();
		command_json::number(builder, std::numeric_limits<double>::quiet_NaN());
		builder.append_comma();
		command_json::number(builder, std::numeric_limits<double>::infinity());
		builder.end_array();
		const std::string text = command_json::finish(builder);
		EXPECT_EQ(text, "[1.5,null,null]");
		EXPECT_TRUE(command_json::is_json_text(text));
		EXPECT_TRUE(command_json::is_json_text("3"));
		EXPECT_TRUE(command_json::is_json_text(R"("x")"));
		EXPECT_FALSE(command_json::is_json_text("{"));
		EXPECT_FALSE(command_json::is_json_text("1 2"));
		EXPECT_FALSE(command_json::is_json_text(""));
	}
} // namespace
