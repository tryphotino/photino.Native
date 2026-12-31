#pragma once
#include <windows.h>

namespace PhotinoInstaller
{
	inline HRESULT Wait(HANDLE process, DWORD timeoutMs = 120000)
	{
		// The installer may still be running. Leave its lifetime to Windows.
		const auto status = WaitForSingleObject(process, timeoutMs);
		if (status == WAIT_TIMEOUT) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
		if (status == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
		DWORD exitCode;
		if (!GetExitCodeProcess(process, &exitCode)) return HRESULT_FROM_WIN32(GetLastError());
		return exitCode ? HRESULT_FROM_WIN32(ERROR_INSTALL_FAILURE) : S_OK;
	}
}
