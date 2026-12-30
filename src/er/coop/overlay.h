// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Text drawn over the game right before it presents a frame, by the host's overlay (src/er/overlay.cpp, Direct3D 12); the
// text is rendered with GDI into a picture when it changes. Three boxes: a small panel (top right) for the co-op, the
// session and the other players with the details OverheadPlayerDisplay asks for (ping, level, deaths), a notice (top
// centre, larger, its first line gold) such as the update check's on the title screen, and a prompt (bottom centre, its
// first line gold) such as the Death Knell's choice.

#include <string>
#include <vector>

struct IDXGISwapChain;

namespace coop::overlay {

// The game's swap chain, at the first frame it presents.
void attach(IDXGISwapChain* swap_chain);
// Each frame the game presents (the render thread), before the settings page's own pictures.
void present(IDXGISwapChain* swap_chain);
// Replaces the panel's lines (any thread). An empty list hides the panel.
void set_lines(const std::vector<std::wstring>& lines);
// Replaces the notice's lines (any thread). An empty list hides it.
void set_notice(const std::vector<std::wstring>& lines);
// Replaces the prompt's lines (any thread). An empty list hides it.
void set_prompt(const std::vector<std::wstring>& lines);

}  // namespace coop::overlay
