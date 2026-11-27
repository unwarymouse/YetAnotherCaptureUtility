// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Preferred GPU (plan 23), Lossless Scaling's name, so its advice carries over: the adapters' written names, the saved
// choice and every text of the submenu, its question and its notices. The adapters are listed by engine/adapters.h.
#pragma once
#include <string>
#include <vector>

namespace yavcu {

// One graphics adapter as DXGI lists it (software adapters left out), in DXGI order.
struct AdapterRow {
	std::string name; // DXGI_ADAPTER_DESC1::Description in UTF-8
};

// The written names, in list order: each name with its surrounding spaces taken off (the settings file trims its values); the
// second and later of the same name get " #2", " #3", ... These are what the menu shows and [video] gpu keeps.
std::vector<std::string> AdapterNames(const std::vector<AdapterRow> &rows);
// The index in names of the saved name, compared exactly; -1 for an empty saved name (Automatic) or one not in the list.
int FindAdapter(const std::vector<std::string> &names, const std::string &saved);

// The submenu: "&Preferred GPU" (plan decision 2) and its status tip.
std::string PreferredGpuMenuText();
std::string PreferredGpuStatusTip();
// "&Automatic"; an adapter's entry "&<number> <name>" (from 10 on "<number> <name>", without an access key), a '&' of the name
// doubled; the object names "gpuAutomatic" (number 0) and "gpu<number>".
std::string GpuAutomaticText();
std::string GpuEntryText(int number, const std::string &name);
std::string GpuEntryObjectName(int number);
// The question after a choice: the title "Preferred GPU", the text "Restart now to use <name>?" ("the first GPU" for an empty
// name, Automatic); the message after No.
std::string GpuQuestionTitle();
std::string GpuRestartQuestion(const std::string &name);
std::string GpuNextStartMessage();
// Automatic chosen while it is ticked only because the saved name is missing: the name is cleared, no question.
std::string GpuAutomaticSetMessage();
// The box (title GpuQuestionTitle) when the settings cannot be saved in this run, so a choice cannot be kept.
std::string GpuCannotKeepText();
// The notices at start, shown once per start as a pop-up.
std::string GpuMissingNotice(const std::string &name);
std::string GpuStartFailedNotice(const std::string &name, const std::string &reason);
// The renderer field's tooltip and accessible description (plan decision 10).
std::string GpuFieldTip(const std::string &name);
std::string GpuFieldDescription(const std::string &name);

} // namespace yavcu
