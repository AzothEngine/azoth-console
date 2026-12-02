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

#include "azoth/base/pp/discard.hpp"
#include "azoth/console/cvar.hpp"
#include "azoth/console/cvar_flags.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/core/stl/vector.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <clocale>
#include <cmath>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <thread>

#if defined(__unix__) || defined(__APPLE__)
	#include <sys/resource.h>
#endif

using namespace azo;

TEST(CVar, RegistersAndFindsCaseInsensitively)
{
	cvar_registry reg;
	cvar<int> value{ "test.int", 7, "an int", cvar_flags::eNone, reg };

	EXPECT_EQ(reg.find("test.int"), &value);
	EXPECT_EQ(reg.find("TEST.INT"), &value);
	EXPECT_EQ(reg.find("missing"), nullptr);
	EXPECT_EQ(value.get(), 7);
}

TEST(CVar, UnregistersOnDestruction)
{
	cvar_registry reg;
	{
		cvar<int> scoped{ "test.scoped", 1, "", cvar_flags::eNone, reg };
		EXPECT_NE(reg.find("test.scoped"), nullptr);
	}

	EXPECT_EQ(reg.find("test.scoped"), nullptr);
}

TEST(CVar, TypedRoundTrip)
{
	cvar_registry reg;
	cvar<bool> flag{ "t.bool", true, "", cvar_flags::eNone, reg };
	cvar<int> count{ "t.int", 1, "", cvar_flags::eNone, reg };
	cvar<float> scale{ "t.float", 1.5f, "", cvar_flags::eNone, reg };
	cvar<std::string> label{ "t.string", std::string("hi"), "", cvar_flags::eNone, reg };

	EXPECT_TRUE(flag.get());
	EXPECT_EQ(count.get(), 1);
	EXPECT_FLOAT_EQ(scale.get(), 1.5f);
	EXPECT_EQ(label.get(), "hi");

	EXPECT_TRUE(flag.set(false));
	EXPECT_TRUE(count.set(2));
	EXPECT_TRUE(scale.set(2.5f));
	EXPECT_TRUE(label.set(std::string("bye")));

	EXPECT_FALSE(flag.get());
	EXPECT_EQ(count.get(), 2);
	EXPECT_FLOAT_EQ(scale.get(), 2.5f);
	EXPECT_EQ(label.get(), "bye");
}

TEST(CVar, DefaultAndReset)
{
	cvar_registry reg;
	cvar<int> count{ "t.int", 5, "", cvar_flags::eNone, reg };

	EXPECT_EQ(count.default_value(), "5");

	EXPECT_TRUE(count.set(9));
	EXPECT_EQ(count.get(), 9);

	count.reset();
	EXPECT_EQ(count.get(), 5);
}

TEST(CVar, NumericRangeClamps)
{
	cvar_registry reg;
	cvar<int> health{ "t.hp", 5, "", cvar_flags::eNone, 0, 10, reg };

	EXPECT_TRUE(health.set(999));
	EXPECT_EQ(health.get(), 10);

	EXPECT_TRUE(health.set(-5));
	EXPECT_EQ(health.get(), 0);
}

TEST(CVar, EnumStringsRejectOutOfSet)
{
	cvar_registry reg;
	static constexpr azo::array<const char *, 4> modes{ "low", "medium", "high", nullptr };
	cvar<std::string> quality{ "t.quality", std::string("low"), "", cvar_flags::eNone, modes.data(), reg };

	EXPECT_TRUE(quality.set(std::string("high")));
	EXPECT_EQ(quality.get(), "high");

	EXPECT_FALSE(quality.set(std::string("ultra")));
	EXPECT_EQ(quality.get(), "high");
}

TEST(CVar, SetByPriorityGate)
{
	cvar_registry reg;
	cvar<int> value{ "r.x", 1, "", cvar_flags::eNone, reg };

	EXPECT_EQ(reg.set("r.x", "2", cvar_source::eCommandLine), cvar_set_result::eApplied);
	EXPECT_EQ(value.get(), 2);

	// A lower-authority source cannot stomp the command-line value.
	EXPECT_EQ(reg.set("r.x", "3", cvar_source::eConfigFile), cvar_set_result::eRejectedPriority);
	EXPECT_EQ(value.get(), 2);

	// An equal or higher source can.
	EXPECT_EQ(reg.set("r.x", "4", cvar_source::eConsole), cvar_set_result::eApplied);
	EXPECT_EQ(value.get(), 4);

	EXPECT_EQ(reg.set("missing", "1", cvar_source::eConsole), cvar_set_result::eUnknownName);
}

TEST(CVar, ReadOnlyAndInitFlags)
{
	cvar_registry reg;
	cvar<int> locked{ "r.locked", 3, "", cvar_flags::eReadOnly, reg };
	cvar<int> initOnly{ "r.init", 4, "", cvar_flags::eInit, reg };

	EXPECT_EQ(reg.set("r.locked", "9", cvar_source::eConsole), cvar_set_result::eReadOnly);
	EXPECT_EQ(locked.get(), 3);

	EXPECT_EQ(reg.set("r.init", "9", cvar_source::eCode), cvar_set_result::eInitOnly);
	EXPECT_EQ(reg.set("r.init", "9", cvar_source::eCommandLine), cvar_set_result::eApplied);
	EXPECT_EQ(initOnly.get(), 9);
}

TEST(CVar, ModifiedFlag)
{
	cvar_registry reg;
	cvar<int> value{ "m.x", 0, "", cvar_flags::eNone, reg };

	EXPECT_FALSE(value.is_modified());

	EXPECT_TRUE(value.set(1));
	EXPECT_TRUE(value.is_modified());

	value.clear_modified();
	EXPECT_FALSE(value.is_modified());
}

TEST(CVar, CommandLineSource)
{
	cvar_registry reg;
	cvar<int> width{ "r.width", 800, "", cvar_flags::eNone, reg };
	cvar<bool> vsync{ "r.vsync", true, "", cvar_flags::eNone, reg };

	azo::array<std::string, 7> tokens{ "azoth", "+set", "r.width", "1920", "+set", "r.vsync", "false" };
	azo::vector<char *> args;
	args.reserve(tokens.size());
	for (std::string & token : tokens)
	{
		args.push_back(token.data());
	}

	const cvar_apply_stats stats = reg.apply_command_line(std::span<char * const>(args.data(), args.size()));
	EXPECT_EQ(stats.applied, 2);
	EXPECT_EQ(width.get(), 1920);
	EXPECT_FALSE(vsync.get());
}

TEST(CVar, ConfigFileSavesAndLoadsArchivedOnly)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_test.cfg";

	{
		cvar_registry reg;
		cvar<int> kept{ "a.keep", 1, "", cvar_flags::eArchive, reg };
		cvar<int> transient{ "b.transient", 2, "", cvar_flags::eNone, reg };
		EXPECT_TRUE(kept.set(10));
		EXPECT_TRUE(transient.set(20));
		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<int> kept{ "a.keep", 1, "", cvar_flags::eArchive, reg };
	cvar<int> transient{ "b.transient", 2, "", cvar_flags::eNone, reg };
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());

	EXPECT_EQ(stats.applied, 1);
	EXPECT_EQ(kept.get(), 10);	   // Archived value restored.
	EXPECT_EQ(transient.get(), 2); // Never written, stays at its default.

	std::filesystem::remove(path);
}

TEST(CVar, CommandLineWinsOverConfigFile)
{
	// Startup applies the config file before the command line.
	cvar_registry reg;
	cvar<int> value{ "r.x", 1, "", cvar_flags::eNone, reg };

	EXPECT_EQ(reg.set("r.x", "5", cvar_source::eConfigFile), cvar_set_result::eApplied);
	azo::array<std::string, 4> tokens{ "azoth", "+set", "r.x", "9" };
	azo::vector<char *> args;
	args.reserve(tokens.size());
	for (std::string & token : tokens)
	{
		args.push_back(token.data());
	}

	reg.apply_command_line(std::span<char * const>(args.data(), args.size()));

	EXPECT_EQ(value.get(), 9);
}

TEST(CVar, ConcurrentReadsAreRaceFree)
{
	cvar_registry reg;
	cvar<int> value{ "c.x", 0, "", cvar_flags::eNone, reg };

	std::atomic<bool> stop{ false };
	azo::vector<std::thread> readers;
	readers.reserve(4);
	for (int i = 0; i < 4; ++i)
	{
		readers.emplace_back(
			[&]
			{
				while (!stop.load(std::memory_order_relaxed))
				{
					volatile int observed = value.get();
					AZO_DISCARD(observed);
				}
			});
	}

	for (int n = 0; n < 10000; ++n)
	{
		EXPECT_TRUE(value.set(n));
	}

	stop.store(true, std::memory_order_relaxed);

	for (std::thread & reader : readers)
	{
		reader.join();
	}
}

// Small floats must survive archive round trips without rounding to zero.
TEST(CVar, FloatSaveLoadRoundTripsSmallValue)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_float_rt.cfg";

	{
		cvar_registry reg;
		cvar<float> bias{ "r.bias", 0.0f, "", cvar_flags::eArchive, reg };
		EXPECT_TRUE(bias.set(1e-7f));
		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<float> bias{ "r.bias", 0.0f, "", cvar_flags::eArchive, reg };
	reg.load_file(path.string().c_str());

	EXPECT_FLOAT_EQ(bias.get(), 1e-7f);
	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadPreservesLiterallyQuotedValue)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_quote_rt.cfg";
	const std::string quoted		 = "\"hi\""; // Four characters: quote, h, i, quote.

	{
		cvar_registry reg;
		cvar<std::string> label{ "s.label", std::string("x"), "", cvar_flags::eArchive, reg };
		EXPECT_TRUE(label.set(quoted));
		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<std::string> label{ "s.label", std::string("x"), "", cvar_flags::eArchive, reg };
	reg.load_file(path.string().c_str());

	EXPECT_EQ(label.get(), quoted);
	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadRoundTripsValuesWithEdgeWhitespaceAndCommentMarkers)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_edge_rt.cfg";
	const azo::array<std::string, 8> values{ "\fa", "a\f", "\va", "a\v", "\ra", "a\r", "a\"b //c", "" };
	const azo::array<c_string, 8> names{ "s.e0", "s.e1", "s.e2", "s.e3", "s.e4", "s.e5", "s.e6", "s.e7" };

	{
		cvar_registry reg;
		azo::vector<std::unique_ptr<cvar<std::string>>> vars;
		for (std::size_t i = 0; i < values.size(); ++i)
		{
			vars.push_back(std::make_unique<cvar<std::string>>(names.at(i), std::string("x"), "", cvar_flags::eArchive, reg));
			EXPECT_TRUE(vars.back()->set(values.at(i)));
		}

		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	azo::vector<std::unique_ptr<cvar<std::string>>> vars;
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		vars.push_back(std::make_unique<cvar<std::string>>(names.at(i), std::string("x"), "", cvar_flags::eArchive, reg));
	}

	reg.load_file(path.string().c_str());

	for (std::size_t i = 0; i < values.size(); ++i)
	{
		EXPECT_EQ(vars.at(i)->get(), values.at(i)) << i;
	}

	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadEscapesArchivedStringsWithoutApplyingTheirContents)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_escaped_rt.cfg";
	const azo::vector<std::string> values
	{
		"x\nset s.victim injected",
		"x\r\nset s.victim injected",
		"\n",
		"\r",
		"first\rsecond",
		"",
		" leading and trailing ",
		"\t\f\v",
		" a\"b //c",
		"a//b\"c//d",
		"textures//diffuse",
		"#literal",
		R"(C:\new\root\)",
		R"(\n\r\t\\\")",
		R"("quoted")",
		"\"",
		"\\",
		std::string{ "nul\0byte", 8 },
	};
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		SCOPED_TRACE(i);
		{
			cvar_registry reg;
			cvar<std::string> carrier("s.carrier", std::string("default"), "", cvar_flags::eArchive, reg);
			ASSERT_TRUE(carrier.set(values.at(i)));
			ASSERT_TRUE(reg.save_file(path.string().c_str()));
		}

		{
			std::ifstream saved(path);
			std::string line;
			std::size_t lines = 0;
			while (std::getline(saved, line))
			{
				++lines;
			}

			EXPECT_EQ(lines, 2u);
		}

		cvar_registry reg;
		cvar<std::string> carrier("s.carrier", std::string("default"), "", cvar_flags::eArchive, reg);
		cvar<std::string> victim("s.victim", std::string("original"), "", cvar_flags::eNone, reg);
		const cvar_apply_stats stats = reg.load_file(path.string().c_str());
		EXPECT_EQ(carrier.get(), values.at(i));
		EXPECT_EQ(victim.get(), "original");
		EXPECT_EQ(stats.applied, 1);
		EXPECT_EQ(stats.rejected, 0);
		EXPECT_EQ(stats.unknown, 0);
	}

	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadRoundTripsEveryStringByte)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_all_bytes.cfg";
	std::string bytes;
	for (unsigned int byte = 0; byte <= 255; ++byte)
	{
		bytes.push_back(static_cast<char>(byte));
	}

	{
		cvar_registry reg;
		cvar<std::string> value("bytes.value", std::string{}, "", cvar_flags::eArchive, reg);
		ASSERT_TRUE(value.set(bytes));
		ASSERT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<std::string> value("bytes.value", std::string{}, "", cvar_flags::eNone, reg);
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());
	EXPECT_EQ(stats.applied, 1);
	EXPECT_EQ(stats.rejected, 0);
	EXPECT_EQ(value.get(), bytes);
	std::filesystem::remove(path);
}

TEST(CVar, SaveFileCreatesTheStateFolder)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "azoth_cvar_state_folder";
	const std::filesystem::path path = root / "nested" / "azoth.cfg";
	std::filesystem::remove_all(root);
	cvar_registry reg;
	cvar<int> value("folder.value", 5, "", cvar_flags::eArchive, reg);
	ASSERT_TRUE(reg.save_file(path.string().c_str()));
	cvar_registry loaded;
	cvar<int> reloaded("folder.value", 0, "", cvar_flags::eArchive, loaded);
	EXPECT_EQ(loaded.load_file(path.string().c_str()).applied, 1);
	EXPECT_EQ(reloaded.get(), 5);
	std::filesystem::remove_all(root);
}

#if defined(__unix__) || defined(__APPLE__)
TEST(CVarDeath, SaveFileReportsBufferedWriteFailure)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_write_failure.cfg";
	{
		std::ofstream previous(path, std::ios::binary | std::ios::trunc);
		previous << "set write.value 3\n";
	}

	EXPECT_EXIT(
		{
			rlimit limit{};
			if (getrlimit(RLIMIT_FSIZE, &limit) != 0)
			{
				std::_Exit(2);
			}

			limit.rlim_cur = 0;
			if (setrlimit(RLIMIT_FSIZE, &limit) != 0 || std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR)
			{
				std::_Exit(2);
			}

			cvar_registry reg;
			cvar<int> value("write.value", 7, "", cvar_flags::eArchive, reg);
			std::_Exit(reg.save_file(path.string().c_str()) ? 1 : 0);
		},
		::testing::ExitedWithCode(0),
		"");
	std::ifstream kept(path, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(kept)), std::istreambuf_iterator<char>());
	EXPECT_EQ(text, "set write.value 3\n");
	kept.close();
	std::filesystem::remove(path);
}
#endif

TEST(CVar, LegacyConfigKeepsBackslashesLiteral)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_legacy_slashes.cfg";

	{
		std::ofstream out(path);
		out << R"(set legacy.path "C:\new\root\")" << '\n';
		out << R"(set legacy.escapes "\n\r\t\\")" << '\n';
	}

	cvar_registry reg;
	cvar<std::string> pathValue("legacy.path", std::string{}, "", cvar_flags::eNone, reg);
	cvar<std::string> escapes("legacy.escapes", std::string{}, "", cvar_flags::eNone, reg);
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());
	EXPECT_EQ(stats.applied, 2);
	EXPECT_EQ(pathValue.get(), R"(C:\new\root\)");
	EXPECT_EQ(escapes.get(), R"(\n\r\t\\)");
	std::filesystem::remove(path);
}

TEST(CVar, ConfigWithCarriageReturnLineEndsLoadsTheSameValues)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_crlf.cfg";

	{
		std::ofstream out(path, std::ios::binary);
		out << "// azoth config v2\r\nset crlf.text \"two words\"\r\n\r\nset crlf.number 7";
	}

	cvar_registry reg;
	cvar<std::string> text("crlf.text", std::string{}, "", cvar_flags::eNone, reg);
	cvar<int> number("crlf.number", 0, "", cvar_flags::eNone, reg);
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());
	EXPECT_EQ(stats.applied, 2);
	EXPECT_EQ(stats.rejected, 0);
	EXPECT_EQ(text.get(), "two words");
	EXPECT_EQ(number.get(), 7);
	std::filesystem::remove(path);
}

TEST(CVar, VersionedConfigRejectsMalformedEscapesWithoutChangingValues)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_bad_escapes.cfg";

	{
		std::ofstream out(path);
		out << "// azoth config v2\n";
		out << R"(set escaped.value "unterminated)" << '\n';
		out << R"(set escaped.value "unknown\q")" << '\n';
		out << R"(set escaped.value "unfinished\)" << '\n';
		out << R"(set escaped.value "closed" trailing)" << '\n';
		out << R"(set escaped.value "\x")" << '\n';
		out << R"(set escaped.value "\x1")" << '\n';
		out << R"(set escaped.value "\xgg")" << '\n';
		out << R"(set escaped.value "\x1g")" << '\n';
		out << "set escaped.number 7 // still parsed\n";
	}

	cvar_registry reg;
	cvar<std::string> value("escaped.value", std::string("kept"), "", cvar_flags::eNone, reg);
	cvar<int> number("escaped.number", 0, "", cvar_flags::eNone, reg);
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());
	EXPECT_EQ(stats.rejected, 8);
	EXPECT_EQ(stats.applied, 1);
	EXPECT_EQ(value.get(), "kept");
	EXPECT_EQ(number.get(), 7);
	std::filesystem::remove(path);
}

TEST(CVar, VersionedConfigDecodesQuotedEscapesAndTrailingComments)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_v2_parse.cfg";

	{
		std::ofstream out(path);
		out << "\n// azoth config v2\n";
		out << R"(set escaped.value "line\n\"quoted\"\\tail\r\t\f\v\0\x1a" // real comment)" << '\n';
		out << R"(set escaped.raw C:\new\root)" << '\n';
	}

	cvar_registry reg;
	cvar<std::string> value("escaped.value", std::string{}, "", cvar_flags::eNone, reg);
	cvar<std::string> raw("escaped.raw", std::string{}, "", cvar_flags::eNone, reg);
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());
	std::string expected		 = "line\n\"quoted\"\\tail\r\t\f\v";
	expected.push_back('\0');
	expected.push_back('\x1a');
	EXPECT_EQ(value.get(), expected);
	EXPECT_EQ(raw.get(), R"(C:\new\root)");
	EXPECT_EQ(stats.applied, 2);
	EXPECT_EQ(stats.rejected, 0);
	std::filesystem::remove(path);
}

TEST(CVar, ConfigVersionIsChosenBeforeAnyAssignments)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_version_position.cfg";

	{
		std::ofstream out(path);
		out << "set version.number 7\n";
		out << "// azoth config v2\n";
		out << R"(set version.value "\n")" << '\n';
	}

	{
		cvar_registry reg;
		cvar<int> number("version.number", 0, "", cvar_flags::eNone, reg);
		cvar<std::string> value("version.value", std::string{}, "", cvar_flags::eNone, reg);
		const cvar_apply_stats stats = reg.load_file(path.string().c_str());
		EXPECT_EQ(number.get(), 7);
		EXPECT_EQ(value.get(), R"(\n)");
		EXPECT_EQ(stats.applied, 2);
	}

	{
		std::ofstream out(path);
		out << "// azoth config v3\n";
		out << "set version.number 9\n";
	}

	{
		cvar_registry reg;
		cvar<int> number("version.number", 0, "", cvar_flags::eNone, reg);
		const cvar_apply_stats stats = reg.load_file(path.string().c_str());
		EXPECT_EQ(number.get(), 0);
		EXPECT_EQ(stats.applied, 0);
		EXPECT_EQ(stats.rejected, 1);
	}

	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadRoundTripsValuesContainingCommentMarkers)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_comment_rt.cfg";
	const std::string url			 = "http://example.com/path";
	const std::string quotedMarker	 = "a\"b//c\"d";

	{
		cvar_registry reg;
		cvar<std::string> address{ "s.address", std::string("x"), "", cvar_flags::eArchive, reg };
		cvar<std::string> marker{ "s.marker", std::string("x"), "", cvar_flags::eArchive, reg };
		EXPECT_TRUE(address.set(url));
		EXPECT_TRUE(marker.set(quotedMarker));
		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<std::string> address{ "s.address", std::string("x"), "", cvar_flags::eArchive, reg };
	cvar<std::string> marker{ "s.marker", std::string("x"), "", cvar_flags::eArchive, reg };
	reg.load_file(path.string().c_str());

	EXPECT_EQ(address.get(), url);
	EXPECT_EQ(marker.get(), quotedMarker);
	std::filesystem::remove(path);
}

// Config floats use a decimal point regardless of LC_NUMERIC.
TEST(CVar, FloatParsingIsLocaleIndependent)
{
	struct locale_guard
	{
		std::string saved;

		locale_guard()
		{
			// NOLINTNEXTLINE(concurrency-mt-unsafe): proving parsing ignores LC_NUMERIC means reading and changing the process locale, which the destructor restores.
			const char * const current = std::setlocale(LC_NUMERIC, nullptr);
			saved					   = current != nullptr ? current : "C";
		}

		// The locale must be restored exactly once.
		locale_guard(const locale_guard &)			   = delete;
		locale_guard(locale_guard &&)				   = delete;
		locale_guard & operator=(const locale_guard &) = delete;
		locale_guard & operator=(locale_guard &&)	   = delete;

		~locale_guard()
		{
			// NOLINTNEXTLINE(concurrency-mt-unsafe): restores the process locale this test changed.
			std::setlocale(LC_NUMERIC, saved.c_str());
		}
	} guard;

	// Try both locale name spellings before skipping.
	static constexpr azo::array candidates
	{
		"de_DE.UTF-8",
		"de_DE.utf8",
		"de_DE",
		"fr_FR.UTF-8",
		"fr_FR.utf8",
		"fr_FR",
		"es_ES.UTF-8",
		"es_ES.utf8",
		"it_IT.UTF-8",
		"it_IT.utf8",
		"pt_BR.UTF-8",
		"pt_BR.utf8",
		"nl_NL.UTF-8",
		"nl_NL.utf8",
		"ru_RU.UTF-8",
		"ru_RU.utf8",
	};
	bool commaLocaleSet = false;
	for (const char * const loc : candidates)
	{
		// NOLINTNEXTLINE(concurrency-mt-unsafe): the test must put the process in a comma locale to prove parsing ignores it.
		if (std::setlocale(LC_NUMERIC, loc) != nullptr)
		{
			commaLocaleSet = true;
			break;
		}
	}

	if (!commaLocaleSet)
	{
		GTEST_SKIP() << "no comma-decimal locale installed on this host";
	}

	cvar_registry reg;
	cvar<float> scale{ "l.scale", 0.0f, "", cvar_flags::eNone, reg };
	EXPECT_EQ(reg.set("l.scale", "1.5", cvar_source::eCode), cvar_set_result::eApplied);
	EXPECT_FLOAT_EQ(scale.get(), 1.5f);
}

TEST(CVar, BoolParsesCommonSpellings)
{
	cvar_registry reg;
	cvar<bool> flag{ "b.x", false, "", cvar_flags::eNone, reg };

	for (const char * const yes : { "1", "true", "TRUE", "yes", "on" })
	{
		EXPECT_EQ(reg.set("b.x", yes, cvar_source::eCode), cvar_set_result::eApplied) << yes;
		EXPECT_TRUE(flag.get()) << yes;
	}

	for (const char * const no : { "0", "false", "No", "off" })
	{
		EXPECT_EQ(reg.set("b.x", no, cvar_source::eCode), cvar_set_result::eApplied) << no;
		EXPECT_FALSE(flag.get()) << no;
	}

	EXPECT_EQ(reg.set("b.x", "2", cvar_source::eCode), cvar_set_result::eParseError);
	EXPECT_EQ(reg.set("b.x", "maybe", cvar_source::eCode), cvar_set_result::eParseError);
}

TEST(CVar, IntRejectsNonInteger)
{
	cvar_registry reg;
	cvar<int> count{ "i.x", 3, "", cvar_flags::eNone, reg };

	EXPECT_EQ(reg.set("i.x", "1.5", cvar_source::eCode), cvar_set_result::eParseError);
	EXPECT_EQ(reg.set("i.x", "abc", cvar_source::eCode), cvar_set_result::eParseError);
	EXPECT_EQ(count.get(), 3); // Rejected sets leave the value untouched.
	EXPECT_EQ(reg.set("i.x", "10", cvar_source::eCode), cvar_set_result::eApplied);
	EXPECT_EQ(count.get(), 10);
}

TEST(CVar, ResetClearsModifiedFlag)
{
	cvar_registry reg;
	cvar<int> value{ "d.x", 5, "", cvar_flags::eNone, reg };

	EXPECT_FALSE(value.is_modified());

	EXPECT_TRUE(value.set(9));
	EXPECT_TRUE(value.is_modified());

	value.reset();
	EXPECT_EQ(value.get(), 5);
	EXPECT_FALSE(value.is_modified());
}

TEST(CVar, ApplyCommandLineSkipsNullValueArguments)
{
	cvar_registry reg;
	cvar<int> value{ "c.n", 1, "", cvar_flags::eNone, reg };

	std::string setToken = "+set";
	std::string nameArg	 = "c.n";
	const azo::array<char *, 3> args{ setToken.data(), nameArg.data(), nullptr };
	const cvar_apply_stats stats = reg.apply_command_line(args);

	EXPECT_EQ(value.get(), 1);
	EXPECT_EQ(stats.applied, 0);
}

TEST(CVar, ArchivedInitOnlyCvarReappliesFromConfigFile)
{
	cvar_registry reg;
	cvar<int> archived{ "a.init", 1, "", cvar_flags::eInit | cvar_flags::eArchive, reg };
	EXPECT_EQ(reg.set("a.init", "7", cvar_source::eConfigFile), cvar_set_result::eApplied);
	EXPECT_EQ(archived.get(), 7);

	cvar<int> initOnly{ "a.initonly", 1, "", cvar_flags::eInit, reg };
	EXPECT_EQ(reg.set("a.initonly", "7", cvar_source::eConfigFile), cvar_set_result::eInitOnly);
	EXPECT_EQ(initOnly.get(), 1);
}

namespace
{
	void register_duplicate_name(cvar_registry & reg)
	{
		cvar<int> second{ "dup.name", 2, "", cvar_flags::eNone, reg };
	}
} // namespace

TEST(CVarDeath, DuplicateNameAsserts)
{
	cvar_registry reg;
	cvar<int> first{ "dup.name", 1, "", cvar_flags::eNone, reg };
	EXPECT_DEATH(register_duplicate_name(reg), "");
}

// Concurrent writers must synchronize source priority as well as the value.
TEST(CVar, ConcurrentWritesToSameCvar)
{
	cvar_registry reg;
	cvar<int> value{ "w.x", 0, "", cvar_flags::eNone, reg };

	azo::vector<std::thread> writers;
	writers.reserve(4);
	for (int t = 0; t < 4; ++t)
	{
		writers.emplace_back(
			[&]
			{
				for (int n = 0; n < 2000; ++n)
				{
					value.set(n, cvar_source::eCode);
				}
			});
	}

	for (std::thread & writer : writers)
	{
		writer.join();
	}

	SUCCEED();
}

TEST(CVar, ConfigFileParsingHandlesCommentsPrefixAndQuotes)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_parse.cfg";
	{
		std::ofstream out(path.string());
		out << "// a comment line\n";
		out << "# another comment\n";
		out << "\n";
		out << "set p.count 6\n";
		out << "p.name value\n";
		out << "set p.label \"two words\"\n";
		out << "   set   p.count   7   \n"; // Extra whitespace, overrides count at equal priority.
	}

	cvar_registry reg;
	cvar<int> count{ "p.count", 0, "", cvar_flags::eNone, reg };
	cvar<std::string> name{ "p.name", std::string(""), "", cvar_flags::eNone, reg };
	cvar<std::string> label{ "p.label", std::string(""), "", cvar_flags::eNone, reg };

	const cvar_apply_stats stats = reg.load_file(path.string().c_str());

	EXPECT_EQ(count.get(), 7); // Last write wins at equal (config-file) priority.
	EXPECT_EQ(name.get(), "value");
	EXPECT_EQ(label.get(), "two words"); // Quoted spaces survive the load.
	EXPECT_EQ(stats.applied, 4);
	std::filesystem::remove(path);
}

TEST(CVar, SaveLoadRoundTripsValueWithSpaces)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_spaces_rt.cfg";
	{
		cvar_registry reg;
		cvar<std::string> label{ "s.msg", std::string("x"), "", cvar_flags::eArchive, reg };
		EXPECT_TRUE(label.set(std::string("hello world")));
		EXPECT_TRUE(reg.save_file(path.string().c_str()));
	}

	cvar_registry reg;
	cvar<std::string> label{ "s.msg", std::string("x"), "", cvar_flags::eArchive, reg };
	reg.load_file(path.string().c_str());

	EXPECT_EQ(label.get(), "hello world");
	std::filesystem::remove(path);
}

TEST(CVar, SaveFileWithNoArchivedCvarsWritesNothing)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_noarchive.cfg";
	std::filesystem::remove(path);

	cvar_registry reg;
	cvar<int> transient{ "n.x", 1, "", cvar_flags::eNone, reg };
	EXPECT_TRUE(transient.set(5));

	EXPECT_TRUE(reg.save_file(path.string().c_str()));
	EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(CVar, IntParsesNegativeButNotLeadingPlus)
{
	cvar_registry reg;
	cvar<int> value{ "i.y", 0, "", cvar_flags::eNone, reg };

	EXPECT_EQ(reg.set("i.y", "-5", cvar_source::eCode), cvar_set_result::eApplied);
	EXPECT_EQ(value.get(), -5);
	// from_chars rejects a leading plus sign.
	EXPECT_EQ(reg.set("i.y", "+5", cvar_source::eCode), cvar_set_result::eParseError);
	EXPECT_EQ(value.get(), -5);
}

// NaN must not bypass a bounded cvar's range checks.
TEST(CVar, FloatNanBypassesClamp)
{
	cvar_registry reg;
	cvar<float> value{ "f.n", 0.5f, "", cvar_flags::eNone, 0.0f, 1.0f, reg };

	reg.set("f.n", "nan", cvar_source::eCode);
	EXPECT_TRUE(std::isfinite(value.get())) << "a bounded cvar must never hold a non-finite value";
	EXPECT_GE(value.get(), 0.0f);
	EXPECT_LE(value.get(), 1.0f);
}

TEST(CVar, CodeSetRejectsNonFiniteFloat)
{
	cvar_registry reg;
	cvar<float> bounded{ "f.b", 0.5f, "", cvar_flags::eNone, 0.0f, 1.0f, reg };
	cvar<float> open{ "f.o", 0.5f, "", cvar_flags::eNone, reg };

	EXPECT_FALSE(bounded.set(std::numeric_limits<float>::quiet_NaN()));
	EXPECT_FLOAT_EQ(bounded.get(), 0.5f);

	EXPECT_FALSE(bounded.set(std::numeric_limits<float>::infinity()));
	EXPECT_FLOAT_EQ(bounded.get(), 0.5f);

	EXPECT_FALSE(open.set(std::numeric_limits<float>::quiet_NaN()));
	EXPECT_FLOAT_EQ(open.get(), 0.5f);

	EXPECT_FALSE(open.set(-std::numeric_limits<float>::infinity()));
	EXPECT_FLOAT_EQ(open.get(), 0.5f);

	EXPECT_TRUE(bounded.set(2.0f));
	EXPECT_FLOAT_EQ(bounded.get(), 1.0f);
}

// Strip trailing comments while preserving // inside quoted values.
TEST(CVar, ConfigFileStripsTrailingInlineComment)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_inline.cfg";
	{
		std::ofstream out(path.string());
		out << "set c.x 5 // trailing comment\n";
		out << "set c.label \"a // b\" // real comment\n";
	}

	cvar_registry reg;
	cvar<int> value{ "c.x", 1, "", cvar_flags::eNone, reg };
	cvar<std::string> label{ "c.label", std::string(""), "", cvar_flags::eNone, reg };
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());

	EXPECT_EQ(value.get(), 5);
	EXPECT_EQ(label.get(), "a // b");
	EXPECT_EQ(stats.applied, 2);
	std::filesystem::remove(path);
}

TEST(CVar, ForEachVisitorCanReenterRegistry)
{
	cvar_registry reg;
	cvar<int> a{ "re.a", 1, "", cvar_flags::eNone, reg };
	cvar<int> b{ "re.b", 2, "", cvar_flags::eNone, reg };

	int visited = 0;
	reg.for_each(
		[&](cvar_base & cv)
		{
			++visited;
			AZO_DISCARD(reg.find(cv.name()));
		});
	EXPECT_EQ(visited, 2);
}

TEST(CVar, ConcurrentSetDoesNotRaceScopedUnregister)
{
	cvar_registry reg;
	cvar<int> stable{ "race.stable", 0, "", cvar_flags::eNone, reg };

	std::atomic<bool> stop{ false };
	std::thread setter(
		[&]
		{
			while (!stop.load(std::memory_order_relaxed))
			{
				reg.set("race.scoped", "1", cvar_source::eCode);
				reg.set("race.stable", "2", cvar_source::eCode);
			}
		});

	for (int i = 0; i < 3000; ++i)
	{
		cvar<int> scoped{ "race.scoped", 0, "", cvar_flags::eNone, reg };
	}

	stop.store(true, std::memory_order_relaxed);
	setter.join();
	SUCCEED();
}

TEST(CVar, GenerationCountsAppliedChangesAndResetsOnly)
{
	cvar_registry reg;
	cvar<int> value{ "gen.x", 1, "", cvar_flags::eNone, reg };
	cvar<int> locked{ "gen.locked", 1, "", cvar_flags::eReadOnly, reg };
	const std::uint64_t start = reg.generation();

	EXPECT_EQ(reg.set("gen.x", "2", cvar_source::eConsole), cvar_set_result::eApplied);
	EXPECT_EQ(reg.generation(), start + 1);

	EXPECT_EQ(reg.set("gen.x", "two", cvar_source::eConsole), cvar_set_result::eParseError);
	EXPECT_EQ(reg.set("gen.x", "3", cvar_source::eCode), cvar_set_result::eRejectedPriority);
	EXPECT_EQ(reg.set("gen.locked", "2", cvar_source::eConsole), cvar_set_result::eReadOnly);
	EXPECT_EQ(reg.generation(), start + 1);

	value.reset();
	EXPECT_EQ(reg.generation(), start + 2);

	EXPECT_TRUE(value.set(4));
	EXPECT_EQ(reg.generation(), start + 3);
}

TEST(CVar, UserEditsRankWithTheConsoleSoTheLastWriteWins)
{
	cvar_registry reg;
	cvar<int> value{ "user.x", 1, "", cvar_flags::eNone, reg };

	EXPECT_EQ(cvar_source_rank(cvar_source::eUser), cvar_source_rank(cvar_source::eConsole));

	EXPECT_EQ(reg.set("user.x", "2", cvar_source::eConsole), cvar_set_result::eApplied);
	EXPECT_EQ(reg.set("user.x", "3", cvar_source::eUser), cvar_set_result::eApplied);
	EXPECT_EQ(reg.set("user.x", "4", cvar_source::eConsole), cvar_set_result::eApplied);
	EXPECT_EQ(value.get(), 4);

	EXPECT_EQ(reg.set("user.x", "5", cvar_source::eCode), cvar_set_result::eRejectedPriority);
	EXPECT_EQ(value.get(), 4);
}

namespace
{
	// Decided here from the macro rather than asked of the library so a wrong decision there fails these tests.
#if defined(AZOTH_DEV_BUILD) && AZOTH_DEV_BUILD
	constexpr cvar_builds OtherBuild = cvar_builds::eShipping;
#else
	constexpr cvar_builds OtherBuild = cvar_builds::eDev;
#endif

	azo::vector<std::string> registered_names(const cvar_registry & reg)
	{
		azo::vector<std::string> names;
		reg.for_each(
			[&names](const cvar_base & cvar)
			{
				names.emplace_back(cvar.name());
			});

		return names;
	}

	void register_duplicate_across_builds(cvar_registry & reg)
	{
		cvar<int> second{ "dup.builds", 2, "", cvar_flags::eNone, OtherBuild, reg };
	}

	void register_duplicate_in_this_build(cvar_registry & reg)
	{
		cvar<int> second{ "dup.builds", 2, "", cvar_flags::eNone, reg };
	}
} // namespace

TEST(CVarBuilds, EveryBuildByDefault)
{
	cvar_registry reg;
	cvar<int> value{ "b.default", 1, "", cvar_flags::eNone, reg };
	cvar<int> both{ "b.both", 1, "", cvar_flags::eNone, cvar_builds::eAll, reg };

	EXPECT_EQ(value.builds(), cvar_builds::eAll);
	EXPECT_TRUE(value.in_this_build());
	EXPECT_TRUE(both.in_this_build());
	EXPECT_EQ(reg.find("b.both"), &both);
}

TEST(CVarBuilds, OtherBuildCvarIsNotRegistered)
{
	cvar_registry reg;
	cvar<int> present{ "b.present", 1, "", cvar_flags::eNone, reg };
	cvar<int> absent{ "b.absent", 4, "", cvar_flags::eNone, OtherBuild, reg };

	EXPECT_FALSE(absent.in_this_build());
	EXPECT_EQ(reg.find("b.absent"), nullptr);
	EXPECT_EQ(reg.lookup("B.ABSENT").presence, cvar_presence::eLeftOut);
	EXPECT_EQ(reg.lookup("B.ABSENT").cvar, nullptr) << "a left-out cvar is never handed out";
	EXPECT_EQ(reg.lookup("B.PRESENT").presence, cvar_presence::eRegistered);
	EXPECT_EQ(reg.lookup("B.PRESENT").cvar, &present);
	EXPECT_EQ(reg.lookup("b.missing").presence, cvar_presence::eUnknown);
	EXPECT_EQ(reg.lookup("b.missing").cvar, nullptr);
	EXPECT_EQ(registered_names(reg), azo::vector<std::string>{ "b.present" });
}

TEST(CVarBuilds, OtherBuildCvarReadsItsDefaultAndRefusesWrites)
{
	cvar_registry reg;
	static constexpr azo::array<const char *, 3> modes{ "low", "high", nullptr };
	cvar<int> level{ "b.level", 3, "", cvar_flags::eNone, OtherBuild, 0, 10, reg };
	cvar<std::string> mode{ "b.mode", std::string("low"), "", cvar_flags::eNone, OtherBuild, modes.data(), reg };
	const std::uint64_t generation = reg.generation();

	EXPECT_EQ(level.get(), 3);
	EXPECT_FALSE(level.set(5));
	EXPECT_EQ(level.set_from_text("7", cvar_source::eUser), cvar_set_result::eNotInBuild);
	EXPECT_EQ(level.get(), 3);
	EXPECT_FALSE(level.is_modified());

	EXPECT_FALSE(mode.set(std::string("high")));
	EXPECT_EQ(mode.get(), "low");
	EXPECT_EQ(reg.generation(), generation);
}

TEST(CVarBuilds, NamedWritesSayTheCvarIsNotInThisBuild)
{
	cvar_registry reg;
	cvar<int> absent{ "b.absent", 4, "", cvar_flags::eNone, OtherBuild, reg };

	EXPECT_EQ(reg.set("b.absent", "1", cvar_source::eConsole), cvar_set_result::eNotInBuild);
	EXPECT_EQ(reg.set("b.missing", "1", cvar_source::eConsole), cvar_set_result::eUnknownName);

	azo::array<std::string, 4> tokens{ "azoth", "+set", "b.absent", "9" };
	azo::vector<char *> args;
	for (std::string & token : tokens)
	{
		args.push_back(token.data());
	}

	const cvar_apply_stats stats = reg.apply_command_line(std::span<char * const>(args.data(), args.size()));
	EXPECT_EQ(stats.notInBuild, 1);
	EXPECT_EQ(stats.unknown, 0);
	EXPECT_EQ(stats.applied, 0);
	EXPECT_EQ(absent.get(), 4);
}

TEST(CVarBuilds, ConfigFromAnotherBuildLoadsQuietly)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_other_build.cfg";
	{
		std::ofstream out(path);
		out << "// azoth config v2\nset b.kept 9\nset b.absent 5\n";
	}

	cvar_registry reg;
	cvar<int> kept{ "b.kept", 1, "", cvar_flags::eArchive, reg };
	cvar<int> absent{ "b.absent", 4, "", cvar_flags::eArchive, OtherBuild, reg };
	const cvar_apply_stats stats = reg.load_file(path.string().c_str());

	EXPECT_EQ(stats.applied, 1);
	EXPECT_EQ(stats.notInBuild, 1);
	EXPECT_EQ(stats.rejected, 0);
	EXPECT_EQ(stats.unknown, 0);
	EXPECT_EQ(kept.get(), 9);
	EXPECT_EQ(absent.get(), 4);

	std::filesystem::remove(path);
}

TEST(CVarBuilds, SavedConfigsLeaveOutOtherBuildCvars)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "azoth_cvar_save_other_build.cfg";

	cvar_registry reg;
	cvar<int> kept{ "b.kept", 1, "", cvar_flags::eArchive, reg };
	cvar<int> absent{ "b.absent", 4, "", cvar_flags::eArchive, OtherBuild, reg };
	ASSERT_TRUE(reg.save_file(path.string().c_str()));

	std::ifstream in(path);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	EXPECT_NE(text.find("b.kept"), std::string::npos) << text;
	EXPECT_EQ(text.find("b.absent"), std::string::npos) << text;

	in.close();
	std::filesystem::remove(path);
}

TEST(CVarBuilds, DestroyingAnOtherBuildCvarUnregistersIt)
{
	cvar_registry reg;
	{
		cvar<int> scoped{ "b.scoped", 1, "", cvar_flags::eNone, OtherBuild, reg };
		EXPECT_EQ(reg.lookup("b.scoped").presence, cvar_presence::eLeftOut);
	}

	EXPECT_EQ(reg.lookup("b.scoped").presence, cvar_presence::eUnknown);
	EXPECT_EQ(reg.set("b.scoped", "2", cvar_source::eConsole), cvar_set_result::eUnknownName);
}

TEST(CVarBuilds, AnOtherBuildCvarOutlivesItsRegistry)
{
	auto reg = std::make_unique<cvar_registry>();
	cvar<int> survivor{ "b.survivor", 3, "", cvar_flags::eNone, OtherBuild, *reg };
	reg.reset();

	EXPECT_EQ(survivor.get(), 3);
	EXPECT_EQ(survivor.set_from_text("4", cvar_source::eConsole), cvar_set_result::eNotInBuild);
}

TEST(CVarBuildsDeath, NamesStayUniqueAcrossBuilds)
{
	cvar_registry reg;
	cvar<int> first{ "dup.builds", 1, "", cvar_flags::eNone, reg };
	EXPECT_DEATH(register_duplicate_across_builds(reg), "");
}

TEST(CVarBuildsDeath, NamesStayUniqueAcrossBuildsInEitherOrder)
{
	cvar_registry reg;
	cvar<int> first{ "dup.builds", 1, "", cvar_flags::eNone, OtherBuild, reg };
	EXPECT_DEATH(register_duplicate_in_this_build(reg), "");
}
