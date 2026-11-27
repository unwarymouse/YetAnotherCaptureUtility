// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/gpu_choice.h"

using yavcu::AdapterNames;
using yavcu::AdapterRow;
using yavcu::FindAdapter;

TEST(gpu_names_are_the_descriptions_trimmed)
{
	const std::vector<std::string> names =
		AdapterNames({AdapterRow{"AMD Radeon RX 7900 XTX"}, AdapterRow{"  AMD Radeon(TM) Graphics \t"}});
	CHECK(names == std::vector<std::string>({"AMD Radeon RX 7900 XTX", "AMD Radeon(TM) Graphics"}));
	CHECK(AdapterNames({}).empty());
}

TEST(gpu_names_number_the_second_and_later_of_the_same_name)
{
	const std::vector<std::string> names =
		AdapterNames({AdapterRow{"Card"}, AdapterRow{"Other"}, AdapterRow{"Card "}, AdapterRow{"Card"}});
	CHECK(names == std::vector<std::string>({"Card", "Other", "Card #2", "Card #3"}));
}

TEST(gpu_find_by_written_name)
{
	const std::vector<std::string> names = {"Card", "Other", "Card #2"};
	CHECK_EQ(FindAdapter(names, "Card"), 0);
	CHECK_EQ(FindAdapter(names, "Other"), 1);
	CHECK_EQ(FindAdapter(names, "Card #2"), 2);
	CHECK_EQ(FindAdapter(names, ""), -1);       // Automatic
	CHECK_EQ(FindAdapter(names, "Card #3"), -1); // missing
	CHECK_EQ(FindAdapter(names, "card"), -1);    // names are compared exactly
	CHECK_EQ(FindAdapter({}, "Card"), -1);
}

TEST(gpu_menu_texts)
{
	CHECK(yavcu::PreferredGpuMenuText() == "&Preferred GPU");
	CHECK(yavcu::PreferredGpuStatusTip() == "The graphics card the whole program uses: capture, scaling, frame generation and "
						"presenting. Takes effect when the program starts again.");
	CHECK(yavcu::GpuAutomaticText() == "&Automatic");
	CHECK(yavcu::GpuEntryText(1, "AMD Radeon RX 7900 XTX") == "&1 AMD Radeon RX 7900 XTX");
	CHECK(yavcu::GpuEntryText(2, "AMD Radeon(TM) Graphics") == "&2 AMD Radeon(TM) Graphics");
	CHECK(yavcu::GpuEntryText(3, "R&D Card") == "&3 R&&D Card"); // a '&' of the name is shown, not an access key
	CHECK(yavcu::GpuEntryText(10, "Card") == "10 Card");        // no access key from 10 on
	CHECK(yavcu::GpuEntryObjectName(0) == "gpuAutomatic");
	CHECK(yavcu::GpuEntryObjectName(1) == "gpu1");
	CHECK(yavcu::GpuEntryObjectName(12) == "gpu12");
}

TEST(gpu_question_messages_and_notices)
{
	CHECK(yavcu::GpuQuestionTitle() == "Preferred GPU");
	CHECK(yavcu::GpuRestartQuestion("AMD Radeon(TM) Graphics") == "Restart now to use AMD Radeon(TM) Graphics?");
	CHECK(yavcu::GpuRestartQuestion("") == "Restart now to use the first GPU?");
	CHECK(yavcu::GpuNextStartMessage() == "The preferred GPU is used at the next start.");
	CHECK(yavcu::GpuAutomaticSetMessage() == "The preferred GPU is set to Automatic.");
	CHECK(yavcu::GpuCannotKeepText() == "The settings cannot be saved in this run, so the preferred GPU cannot be kept. Start the "
					     "program again to try once more.");
	CHECK(yavcu::GpuMissingNotice("Card #2") == "The preferred GPU Card #2 was not found; the first GPU is used.");
	CHECK(yavcu::GpuStartFailedNotice("Card", "the graphics card does not support Direct3D 11") ==
	      "The preferred GPU Card could not start (the graphics card does not support Direct3D 11); the first GPU is used.");
	CHECK(yavcu::GpuFieldTip("Card") == "GPU: Card");
	CHECK(yavcu::GpuFieldDescription("Card") == "Renderer, on the GPU Card");
}
