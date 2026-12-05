/* Copyright (C) 2014-2026 Stefan-Mihai MOGA
This file is part of IntelliLink application developed by Stefan-Mihai MOGA.
IntelliLink is an alternative Windows version to Online Link Managers!

IntelliLink is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Open
Source Initiative, either version 3 of the License, or any later version.

IntelliLink is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
IntelliLink. If not, see <http://www.opensource.org/licenses/gpl-3.0.html>*/

/**
 * @file DpiHelper.h
 * @brief Declares the DpiHelper functions, which give the DPI of a window and the system metrics for a given DPI.
 *
 * IntelliLink is a Per-Monitor V2 DPI aware program (see res\PerMonitorV2.manifest): every window has the DPI of the
 * monitor that it is on, and that DPI changes when the user drags the window to another monitor or changes the scale
 * of the display. GetSystemMetrics() does not follow the monitor, it always returns the values of the system DPI,
 * which is the DPI of the primary monitor when the user signed in. The functions here give the right DPI and the
 * right sizes of the window that is being laid out or drawn.
 *
 * The functions of Windows that do this (GetDpiForWindow(), GetDpiForSystem() and GetSystemMetricsForDpi()) exist
 * only since Windows 10 version 1607. They are looked up when they are first used, not linked, so that the program
 * still starts on an older Windows, where it is system DPI aware and these functions give the system DPI.
 */

#pragma once

namespace DpiHelper
{
	/**
	 * getDpiForWindow - gives the DPI of a window
	 *
	 * @param hWnd - the window; it can be null or no longer exist
	 * @return the DPI of the window: the DPI of its monitor, if the program is Per-Monitor aware. If the window does
	 * not exist, or the Windows version has no per-window DPI, the result is the system DPI (see getDpiForSystem()).
	 */
	UINT getDpiForWindow(HWND hWnd) noexcept;

	/**
	 * getDpiForSystem - gives the system DPI, which is the DPI of the primary monitor when the user signed in
	 *
	 * @return the system DPI, never 0; 96 DPI is a display scale of 100%
	 */
	UINT getDpiForSystem() noexcept;

	/**
	 * getDpiForTaskbar - gives the DPI of the taskbar, which holds the notification area (the system tray)
	 *
	 * The tray icon of the program is drawn by the taskbar, so it has to be sized for the DPI of the taskbar.
	 *
	 * @return the DPI of the taskbar, or the system DPI if the taskbar cannot be found
	 */
	UINT getDpiForTaskbar() noexcept;

	/**
	 * getSystemMetricsForDpi - gives a system metric for a given DPI
	 *
	 * Where Windows has no such function (before Windows 10 version 1607), the metric of the system DPI is scaled to the
	 * DPI, which is right for the metrics that are sizes in pixels, such as SM_CXVSCROLL, SM_CXICON and SM_CXSMICON.
	 *
	 * @param nIndex - the system metric, one of the SM_ values of GetSystemMetrics()
	 * @param nDpi - the DPI for which the metric is wanted, for example from getDpiForWindow()
	 * @return the value of the metric for the DPI
	 */
	int getSystemMetricsForDpi(int nIndex, UINT nDpi) noexcept;
}
