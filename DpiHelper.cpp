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
 * @file DpiHelper.cpp
 * @brief Implements the DpiHelper functions: the DPI of a window and the system metrics for a given DPI.
 */

#include "stdafx.h"
#include "DpiHelper.h"

namespace
{
	/** the type of GetDpiForWindow() of Windows 10 version 1607 */
	using GetDpiForWindowFunction = UINT(WINAPI*)(HWND);
	/** the type of GetDpiForSystem() of Windows 10 version 1607 */
	using GetDpiForSystemFunction = UINT(WINAPI*)();
	/** the type of GetSystemMetricsForDpi() of Windows 10 version 1607 */
	using GetSystemMetricsForDpiFunction = int(WINAPI*)(int, UINT);

	/**
	 * findUser32Function - looks up a function of user32.dll, which every program that has windows has loaded
	 *
	 * @tparam FunctionType - the type of the function that is looked up
	 * @param lpszName - the name of the function
	 * @return the function, or null if this Windows version does not have it
	 */
	template <typename FunctionType>
	FunctionType findUser32Function(LPCSTR lpszName) noexcept
	{
		const HMODULE hUser32 = ::GetModuleHandle(_T("user32.dll"));
		if (hUser32 == nullptr)
		{
			return nullptr;
		}
		return reinterpret_cast<FunctionType>(::GetProcAddress(hUser32, lpszName));
	}
}

UINT DpiHelper::getDpiForSystem() noexcept
{
	static const GetDpiForSystemFunction pfnGetDpiForSystem = findUser32Function<GetDpiForSystemFunction>("GetDpiForSystem");
	UINT nDpi = 0;
	if (pfnGetDpiForSystem != nullptr)
	{
		nDpi = pfnGetDpiForSystem();
	}
	else
	{
		// before Windows 10 version 1607 the program is system DPI aware at best, and the screen has one DPI
		const HDC hScreenDC = ::GetDC(nullptr);
		if (hScreenDC != nullptr)
		{
			nDpi = static_cast<UINT>(::GetDeviceCaps(hScreenDC, LOGPIXELSX));
			::ReleaseDC(nullptr, hScreenDC);
		}
	}
	return (nDpi != 0) ? nDpi : USER_DEFAULT_SCREEN_DPI;
}

UINT DpiHelper::getDpiForWindow(HWND hWnd) noexcept
{
	static const GetDpiForWindowFunction pfnGetDpiForWindow = findUser32Function<GetDpiForWindowFunction>("GetDpiForWindow");
	if (pfnGetDpiForWindow != nullptr && ::IsWindow(hWnd))
	{
		const UINT nDpi = pfnGetDpiForWindow(hWnd);
		if (nDpi != 0)
		{
			return nDpi;
		}
	}
	return getDpiForSystem();
}

UINT DpiHelper::getDpiForTaskbar() noexcept
{
	// the tray icon is shown in the notification area, which is a part of the taskbar
	return getDpiForWindow(::FindWindow(_T("Shell_TrayWnd"), nullptr));
}

int DpiHelper::getSystemMetricsForDpi(int nIndex, UINT nDpi) noexcept
{
	static const GetSystemMetricsForDpiFunction pfnGetSystemMetricsForDpi = findUser32Function<GetSystemMetricsForDpiFunction>("GetSystemMetricsForDpi");
	if (pfnGetSystemMetricsForDpi != nullptr)
	{
		return pfnGetSystemMetricsForDpi(nIndex, nDpi);
	}
	// the metric of the system DPI, scaled to the DPI that is asked for
	return ::MulDiv(::GetSystemMetrics(nIndex), static_cast<int>(nDpi), static_cast<int>(getDpiForSystem()));
}
