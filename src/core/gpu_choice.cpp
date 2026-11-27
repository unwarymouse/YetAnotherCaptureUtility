// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gpu_choice.h"
#include <algorithm>

namespace yavcu {
namespace {

std::string Trimmed(const std::string &text)
{
	const size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(" \t\r\n");
	return text.substr(first, last - first + 1);
}

// A '&' of a name is shown as itself in a menu text.
std::string MenuEscaped(const std::string &name)
{
	std::string out;
	out.reserve(name.size());
	for (const char c : name) {
		out += c;
		if (c == '&')
			out += '&';
	}
	return out;
}

} // namespace

std::vector<std::string> AdapterNames(const std::vector<AdapterRow> &rows)
{
	std::vector<std::string> bases;
	std::vector<std::string> names;
	names.reserve(rows.size());
	for (const AdapterRow &row : rows) {
		const std::string base = Trimmed(row.name);
		const auto earlier = std::count(bases.begin(), bases.end(), base);
		names.push_back(earlier == 0 ? base : base + " #" + std::to_string(earlier + 1));
		bases.push_back(base);
	}
	return names;
}

int FindAdapter(const std::vector<std::string> &names, const std::string &saved)
{
	if (saved.empty())
		return -1;
	for (size_t i = 0; i < names.size(); ++i)
		if (names[i] == saved)
			return (int)i;
	return -1;
}

std::string PreferredGpuMenuText()
{
	return "&Preferred GPU";
}

std::string PreferredGpuStatusTip()
{
	return "The graphics card the whole program uses: capture, scaling, frame generation and presenting. Takes effect when the "
	       "program starts again.";
}

std::string GpuAutomaticText()
{
	return "&Automatic";
}

std::string GpuEntryText(int number, const std::string &name)
{
	return (number <= 9 ? "&" : "") + std::to_string(number) + " " + MenuEscaped(name);
}

std::string GpuEntryObjectName(int number)
{
	return number == 0 ? std::string("gpuAutomatic") : "gpu" + std::to_string(number);
}

std::string GpuQuestionTitle()
{
	return "Preferred GPU";
}

std::string GpuRestartQuestion(const std::string &name)
{
	return "Restart now to use " + (name.empty() ? std::string("the first GPU") : name) + "?";
}

std::string GpuNextStartMessage()
{
	return "The preferred GPU is used at the next start.";
}

std::string GpuAutomaticSetMessage()
{
	return "The preferred GPU is set to Automatic.";
}

std::string GpuCannotKeepText()
{
	return "The settings cannot be saved in this run, so the preferred GPU cannot be kept. Start the program again to try once "
	       "more.";
}

std::string GpuMissingNotice(const std::string &name)
{
	return "The preferred GPU " + name + " was not found; the first GPU is used.";
}

std::string GpuStartFailedNotice(const std::string &name, const std::string &reason)
{
	return "The preferred GPU " + name + " could not start (" + reason + "); the first GPU is used.";
}

std::string GpuFieldTip(const std::string &name)
{
	return "GPU: " + name;
}

std::string GpuFieldDescription(const std::string &name)
{
	return "Renderer, on the GPU " + name;
}

} // namespace yavcu
