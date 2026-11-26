// SPDX-License-Identifier: GPL-2.0-or-later
// The Video menu's entries the main window and the preview window share (plan 13): the same texts, access keys, object names
// and tick behaviour. Each builder takes the settings the ticks start from and what each entry does.
#pragma once
#include <QAction>
#include <QMenu>
#include <QObject>
#include <QWidget>
#include <functional>
#include "core/framegen.h"
#include "core/generator_quality.h"
#include "core/scaling.h"
#include "core/settings.h"

struct VideoMenuActions {
	std::function<void(yavcu::FrameGenMode)> frame_gen; // an entry of Frame Generation
	std::function<void()> target_fps;                   // Target Frame Rate...
	std::function<void(int)> flow_scale;                // an entry of Flow Scale (100, 50 or 25)
	std::function<void(bool)> performance;              // Performance Mode ticked or not
	std::function<void(int)> frame_limit;               // an entry of Frame Rate Limit; 0 is Off
	std::function<void()> frame_limit_custom;           // Custom...
	std::function<void(bool)> vsync;                    // VSync toggled
	std::function<void(yavcu::ScalingFilter)> scaling;  // a filter of Scaling
	std::function<void()> sharpness;                    // Sharpness...
	std::function<void()> scale_factor;                 // Scale Factor...
};

QMenu *AddFrameGenMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QMenu *AddFrameLimitMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QAction *AddVsyncAction(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QMenu *AddScalingMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a, QAction **sharpness_action);

// The ticks after a change made elsewhere (the exclusion): entries are found by object name under root.
void TickFrameGen(QObject *root, yavcu::FrameGenMode mode);
void TickFrameLimit(QObject *root, int fps);
// Flow Scale's tick and Performance Mode's (plan 20); neither runs the entry's action.
void TickGeneratorQuality(QObject *root, const yavcu::GeneratorQuality &quality);
// The status tip of the Driver entry (plan 19): the Direct3D 10 text while Direct3D 10 is in use, the entry's normal tip
// (kept in its property "normalTip") otherwise. The entry is found by object name under root.
void UpdateDriverTip(QObject *root, bool on_d3d10);
// Enables Sharpness... for a filter that has one and sets its status tip.
void UpdateSharpnessAction(QAction *sharpness, yavcu::ScalingFilter filter);

// The four dialogs: false (nothing to apply) on Cancel or an unchanged value.
bool AskTargetFps(QWidget *parent, int current, int *chosen);
bool AskFrameLimit(QWidget *parent, int current, int *chosen);
bool AskSharpness(QWidget *parent, const yavcu::Settings &s, int *chosen);
bool AskScaleFactor(QWidget *parent, const yavcu::Settings &s, yavcu::ScaleMode *mode, int *percent);
