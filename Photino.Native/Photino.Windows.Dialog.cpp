#include "Photino.Dialog.h"

#include <cwchar>
#include <iostream>
#include <shobjidl.h>
#include <shlwapi.h>
#include <objbase.h>
#include <vector>
#include "Photino.DialogResults.h"

class Dll
{
public:
	explicit Dll(std::string const& name);
	~Dll();

	template<typename T> class Proc
	{
	public:
		Proc(Dll const& lib, std::string const& sym)
			: _mProc(static_cast<T*>((void*)GetProcAddress(lib._handle, sym.c_str())))
		{}

		explicit operator bool() const { return _mProc != nullptr; }
		explicit operator T* () const { return _mProc; }

	private:
		T* _mProc;
	};

private:
	HMODULE _handle;
};

inline Dll::Dll(std::string const& name)
	: _handle(LoadLibraryA(name.c_str()))
{}

inline Dll::~Dll()
{
	if (_handle)
		FreeLibrary(_handle);
}

class NewStyleContext
{
public:
	NewStyleContext();
	~NewStyleContext();

private:
	static HANDLE Create();
	ULONG_PTR _cookie = 0;
};

inline NewStyleContext::NewStyleContext()
{
	static HANDLE hctx = Create();

	if (hctx != INVALID_HANDLE_VALUE)
		ActivateActCtx(hctx, &_cookie);
}

inline NewStyleContext::~NewStyleContext()
{
	DeactivateActCtx(0, _cookie);
}

inline HANDLE NewStyleContext::Create()
{
	Dll comdlg32("comdlg32.dll");

	const UINT len = GetSystemDirectoryA(nullptr, 0);
	std::string sysDir(len, '\0');
	GetSystemDirectoryA(const_cast<LPSTR>(sysDir.data()), len);

	const ACTCTXA actCtx =
	{
		sizeof(actCtx),
		ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID,
		"shell32.dll", 0, 0, sysDir.c_str(), (LPCSTR)124, nullptr, nullptr,
	};

	return CreateActCtxA(&actCtx);
}

PhotinoDialog::PhotinoDialog(Photino* window)
{
	_window = window;
	_comInitialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
}

PhotinoDialog::~PhotinoDialog()
{
	if (_comInitialized)
		CoUninitialize();
}

template<typename T>
T* Create(const std::wstring& title, const std::wstring& defaultPath)
{
	static_assert(std::is_base_of<IFileDialog, T>::value, "T must inherit from IFileDialog");
	T* pfd = nullptr;
	const CLSID clsid = typeid(T) == typeid(IFileOpenDialog) ? CLSID_FileOpenDialog : typeid(T) == typeid(IFileSaveDialog) ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
	HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd));
	if (SUCCEEDED(hr)) {
		pfd->SetTitle(title.c_str());

		if (!defaultPath.empty()) {
			IShellItem* psiDefault = nullptr;
			hr = SHCreateItemFromParsingName(defaultPath.c_str(), nullptr, IID_PPV_ARGS(&psiDefault));
			if (SUCCEEDED(hr)) {
				pfd->SetFolder(psiDefault);
				psiDefault->Release();
			}
		}

		return pfd;
	}
	return nullptr;
}

void AddFilters(IFileDialog* pfd, AutoString* filters, int count)
{
	std::vector<std::wstring> values;
	std::vector<COMDLG_FILTERSPEC> specs;
	values.reserve(count);
	for (int i = 0; i < count; ++i) {
		values.push_back(Photino::ToUTF16String(filters[i]));
		auto& value = values.back();
		auto separator = value.find(L'|');
		if (separator != std::wstring::npos) {
			value[separator] = L'\0';
			specs.push_back({value.c_str(), value.c_str() + separator + 1});
		}
	}
	if (!specs.empty())
		pfd->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
}

static AutoString* GetResults(IFileOpenDialog* dialog, int* resultCount)
{
    *resultCount = 0;
    wil::com_ptr<IFileOpenDialog> owner;
    owner.attach(dialog);
    wil::com_ptr<IShellItemArray> items;
    if (FAILED(owner->GetResults(&items)) || !items) return nullptr;

    DWORD count = 0;
    if (FAILED(items->GetCount(&count))) return nullptr;
    return CollectDialogPaths(count, resultCount, [&](DWORD index) -> wchar_t*
    {
        wil::com_ptr<IShellItem> item;
        wil::unique_cotaskmem_string path;
        if (FAILED(items->GetItemAt(index, &item)) || !item ||
            FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path || !*path.get()) return nullptr;

        const auto length = wcslen(path.get()) + 1;
        auto copy = new (std::nothrow) wchar_t[length];
        if (copy) wmemcpy(copy, path.get(), length);
        return copy;
    });
}

AutoString* PhotinoDialog::ShowOpenFile(AutoString title, AutoString defaultPath, bool multiSelect, AutoString* filters, int filterCount, int* resultCount)
{
	HRESULT hr;
	
	auto* pfd = Create<IFileOpenDialog>(Photino::ToUTF16String(title), Photino::ToUTF16String(defaultPath));

	if (pfd) {
		AddFilters(pfd, filters, filterCount);

		DWORD dwOptions = 0;
		pfd->GetOptions(&dwOptions);
		dwOptions |= FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR;
		if (multiSelect) {
			dwOptions |= FOS_ALLOWMULTISELECT;
		}
		else {
			dwOptions &= ~FOS_ALLOWMULTISELECT;
		}
		pfd->SetOptions(dwOptions);

		hr = pfd->Show(_window->getHwnd());
		if (SUCCEEDED(hr)) {
			return GetResults(pfd, resultCount);
		}
		pfd->Release();
	}
	return nullptr;
}

AutoString* PhotinoDialog::ShowOpenFolder(AutoString title, AutoString defaultPath, bool multiSelect, int* resultCount)
{
	HRESULT hr;	

	auto* pfd = Create<IFileOpenDialog>(Photino::ToUTF16String(title), Photino::ToUTF16String(defaultPath));

	if (pfd) {
		DWORD dwOptions = 0;
		pfd->GetOptions(&dwOptions);
		dwOptions |= FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS | FOS_NOCHANGEDIR;
		if (multiSelect) {
			dwOptions |= FOS_ALLOWMULTISELECT;
		}
		else {
			dwOptions &= ~FOS_ALLOWMULTISELECT;
		}
		pfd->SetOptions(dwOptions);

		hr = pfd->Show(_window->getHwnd());
		if (SUCCEEDED(hr)) {
			return GetResults(pfd, resultCount);
		}
		pfd->Release();
	}
	return nullptr;
}

AutoString PhotinoDialog::ShowSaveFile(AutoString title, AutoString defaultPath, AutoString* filters, int filterCount, AutoString defaultFileName)
{
	HRESULT hr;
	auto* pfd = Create<IFileSaveDialog>(Photino::ToUTF16String(title), Photino::ToUTF16String(defaultPath));
	if (pfd) {
		if (defaultFileName) pfd->SetFileName(Photino::ToUTF16String(defaultFileName).c_str());
		AddFilters(pfd, filters, filterCount);

		DWORD dwOptions = 0;
		pfd->GetOptions(&dwOptions);
		dwOptions |= FOS_NOCHANGEDIR;
		pfd->SetOptions(dwOptions);

		hr = pfd->Show(_window->getHwnd());
		if (SUCCEEDED(hr)) {
			IShellItem* psiResult = nullptr;
			hr = pfd->GetResult(&psiResult);
			if (SUCCEEDED(hr)) {
				wchar_t* result = nullptr;
				PWSTR pszName = nullptr;
				hr = psiResult->GetDisplayName(SIGDN_FILESYSPATH, &pszName);
				if (SUCCEEDED(hr)) {
					const auto len = wcslen(pszName);
					result = new wchar_t[len + 1];
					wcscpy_s(result, len + 1, pszName);
					CoTaskMemFree(pszName);
				}
				psiResult->Release();
				pfd->Release();
				return result;
			}
		}
		pfd->Release();
	}
	return nullptr;
}

DialogResult PhotinoDialog::ShowMessage(AutoString title, AutoString text, DialogButtons buttons, DialogIcon icon)
{
	NewStyleContext ctx;

	UINT flags = {};

	switch (icon) {
		case DialogIcon::Info:	   flags |= MB_ICONINFORMATION;	break;
		case DialogIcon::Warning:  flags |= MB_ICONWARNING;	    break;
		case DialogIcon::Error:	   flags |= MB_ICONERROR;	    break;
		case DialogIcon::Question: flags |= MB_ICONQUESTION;    break;
	}

	switch (buttons) {
		case DialogButtons::Ok:               flags |= MB_OK;               break;
		case DialogButtons::OkCancel:         flags |= MB_OKCANCEL;         break;
		case DialogButtons::YesNo:			  flags |= MB_YESNO;			break;
		case DialogButtons::YesNoCancel:      flags |= MB_YESNOCANCEL;	    break;
		case DialogButtons::RetryCancel:	  flags |= MB_RETRYCANCEL;	    break;
		case DialogButtons::AbortRetryIgnore: flags |= MB_ABORTRETRYIGNORE; break;
	}

	const auto result = MessageBoxW(_window->getHwnd(), Photino::ToUTF16String(text).c_str(), Photino::ToUTF16String(title).c_str(), flags);

	switch (result) {
		case IDCANCEL: return DialogResult::Cancel;
		case IDOK:     return DialogResult::Ok;
		case IDYES:    return DialogResult::Yes;
		case IDNO:     return DialogResult::No;
		case IDABORT:  return DialogResult::Abort;
		case IDRETRY:  return DialogResult::Retry;
		case IDIGNORE: return DialogResult::Ignore;
		default:	   return DialogResult::Cancel;
	}
}