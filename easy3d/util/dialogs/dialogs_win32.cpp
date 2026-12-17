/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

// The Windows implementation of the dialogs declared in dialogs.h: the IFileDialog file dialogs,
// a task dialog for messages and a balloon notification.

#include <easy3d/util/dialogs.h>
#include <easy3d/util/dialogs/dialogs_common.h>
#include <easy3d/util/file_system.h>

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 // the task dialog structures and the IFileDialog family
#endif

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <sstream>
#include <string>
#include <vector>


// The file dialogs are created through their class ids, which normally come from uuid.lib. They
// are given here so that library is not needed; the interface ids this file passes come from
// __uuidof through IID_PPV_ARGS, which the compiler emits without any library.
DEFINE_GUID(CLSID_FileOpenDialog, 0xDC1C5A9C, 0xE88A, 0x4DDE, 0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7);
DEFINE_GUID(CLSID_FileSaveDialog, 0xC0B4E2F3, 0xBA21, 0x4773, 0x8D, 0xBA, 0x33, 0x5E, 0xC9, 0x46, 0xEB, 0x8B);


namespace easy3d {

    namespace dialog {

        namespace {

            std::wstring widen(const std::string &s) {
                if (s.empty())
                    return std::wstring();
                const int size = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
                if (size <= 0)
                    return std::wstring();
                std::wstring result(size_t(size), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &result[0], size);
                return result;
            }

            std::string narrow(const wchar_t *s) {
                if (!s)
                    return std::string();
                const int size = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
                if (size <= 1)
                    return std::string();
                std::string result(size_t(size - 1), '\0');
                WideCharToMultiByte(CP_UTF8, 0, s, -1, &result[0], size, nullptr, nullptr);
                return result;
            }

            // What the dialogs need from the system is looked up at run time instead of being
            // imported, so this library links against no system library of its own: a process in
            // which one of these entry points is missing loses the dialogs rather than failing to
            // load (a static import of TaskDialogIndirect(), for instance, binds ordinal 345, which
            // only a ComCtl32 v6 - i.e. manifest-equipped - process provides).
            template <typename Function>
            Function system_function(HMODULE module, const char *name) {
                return module ? reinterpret_cast<Function>(GetProcAddress(module, name)) : nullptr;
            }

            HMODULE system_module(const wchar_t *name) {
                const HMODULE module = GetModuleHandleW(name);
                return module ? module : LoadLibraryW(name);
            }

            struct system_functions {
                HMODULE ole32;
                HRESULT (WINAPI *co_initialize_ex)(LPVOID, DWORD);
                void (WINAPI *co_uninitialize)();
                HRESULT (WINAPI *co_create_instance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
                void (WINAPI *co_task_mem_free)(LPVOID);
                HMODULE shell32;
                HRESULT (WINAPI *sh_create_item_from_parsing_name)(PCWSTR, IBindCtx *, REFIID, void **);
                BOOL (WINAPI *shell_notify_icon)(DWORD, PNOTIFYICONDATAW);
            };

            const system_functions &functions() {
                static const system_functions table = [] {
                    system_functions found = {};
                    found.ole32 = system_module(L"ole32.dll");
                    found.co_initialize_ex = system_function<HRESULT (WINAPI *)(LPVOID, DWORD)>(
                            found.ole32, "CoInitializeEx");
                    found.co_uninitialize = system_function<void (WINAPI *)()>(
                            found.ole32, "CoUninitialize");
                    found.co_create_instance = system_function<
                            HRESULT (WINAPI *)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *)>(
                            found.ole32, "CoCreateInstance");
                    found.co_task_mem_free = system_function<void (WINAPI *)(LPVOID)>(
                            found.ole32, "CoTaskMemFree");
                    found.shell32 = system_module(L"shell32.dll");
                    found.sh_create_item_from_parsing_name = system_function<
                            HRESULT (WINAPI *)(PCWSTR, IBindCtx *, REFIID, void **)>(
                            found.shell32, "SHCreateItemFromParsingName");
                    found.shell_notify_icon = system_function<BOOL (WINAPI *)(DWORD, PNOTIFYICONDATAW)>(
                            found.shell32, "Shell_NotifyIconW");
                    return found;
                }();
                return table;
            }

            // The dialogs are COM objects, and a thread that already initialised COM with another
            // apartment model is left as it is.
            struct com_scope {
                HRESULT result;

                com_scope() : result(E_NOTIMPL) {
                    const system_functions &api = functions();
                    if (api.co_initialize_ex)
                        result = api.co_initialize_ex(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
                }

                ~com_scope() {
                    const system_functions &api = functions();
                    if (SUCCEEDED(result) && api.co_uninitialize)
                        api.co_uninitialize();
                }
            };

            std::string parent_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of("/\\");
                return slash == std::string::npos ? std::string() : path.substr(0, slash);
            }

            std::string file_name_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of("/\\");
                return slash == std::string::npos ? path : path.substr(slash + 1);
            }

            // The filters as the dialog expects them: the description and its globs, where the
            // globs are separated by semicolons.
            std::vector<COMDLG_FILTERSPEC> filter_specs(
                    const std::vector<std::string> &filters,
                    std::vector<std::wstring> &names,
                    std::vector<std::wstring> &globs) {
                const std::vector<detail::filter_pair> pairs = detail::filter_pairs(filters);
                names.clear();
                globs.clear();
                names.reserve(pairs.size());
                globs.reserve(pairs.size());
                for (const detail::filter_pair &pair : pairs) {
                    std::string glob = pair.patterns;
                    for (char &c : glob) {
                        if (c == ' ' || c == ';')
                            c = ';';
                    }
                    names.push_back(widen(pair.label));
                    globs.push_back(widen(glob));
                }
                std::vector<COMDLG_FILTERSPEC> specs(globs.size());
                for (std::size_t i = 0; i < globs.size(); ++i) {
                    specs[i].pszName = names[i].c_str();
                    specs[i].pszSpec = globs[i].c_str();
                }
                return specs;
            }

            // Makes the first filter active, both for an open and for a save dialog.
            void set_types(IFileDialog *dialog, const std::vector<std::string> &filters) {
                std::vector<std::wstring> names, globs;
                const std::vector<COMDLG_FILTERSPEC> specs = filter_specs(filters, names, globs);
                if (!specs.empty()) {
                    dialog->SetFileTypes(UINT(specs.size()), specs.data());
                    dialog->SetFileTypeIndex(1); // one-based: the first filter
                }
            }

            // The extension of the first real pattern in the first filter, e.g. "obj" for
            // "Mesh Files (*.obj *.ply)". Empty when no filter names an extension.
            std::string first_extension(const std::vector<std::string> &filters) {
                const std::vector<detail::filter_pair> pairs = detail::filter_pairs(filters);
                if (pairs.empty())
                    return std::string();
                std::istringstream patterns(pairs.front().patterns);
                std::string pattern;
                while (patterns >> pattern) {
                    if (pattern.compare(0, 2, "*.") != 0)
                        continue;
                    const std::string ext = pattern.substr(2);
                    if (ext.empty() || ext.find_first_of("*?[]/\\,") != std::string::npos)
                        continue;
                    return ext;
                }
                return std::string();
            }

            void set_folder(IFileDialog *dialog, const std::string &directory) {
                if (directory.empty() || !file_system::is_directory(directory))
                    return;
                const system_functions &api = functions();
                if (!api.sh_create_item_from_parsing_name)
                    return;
                IShellItem *folder = nullptr;
                if (SUCCEEDED(api.sh_create_item_from_parsing_name(widen(directory).c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
                    dialog->SetFolder(folder);
                    folder->Release();
                }
            }

            std::string path_of(IShellItem *item) {
                if (!item)
                    return std::string();
                PWSTR path = nullptr;
                std::string result;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                    result = narrow(path);
                if (path) {
                    const system_functions &api = functions();
                    if (api.co_task_mem_free)
                        api.co_task_mem_free(path);
                }
                return result;
            }

            // The owner of a dialog: the explicit parent window when one was given, and the
            // active window of the thread otherwise (the behavior without a parent handle).
            HWND parent_window(const WindowHandle &parent) {
                if (parent.system == WindowSystem::windows && parent.handle)
                    return static_cast<HWND>(parent.handle);
                return GetActiveWindow();
            }

            // The message box used when TaskDialogIndirect() is unavailable, because that needs
            // ComCtl32 v6 (an application manifest). Its buttons are fixed, so the set matching
            // these labels is chosen and the result mapped back onto their index.
            int plain_alert(HWND owner, const std::wstring &title, const std::wstring &message,
                            Type type, const std::vector<std::string> &buttons) {
                UINT flags = MB_SETFOREGROUND;
                switch (type) {
                    case Type::warning:
                        flags |= MB_ICONWARNING;
                        break;
                    case Type::error:
                        flags |= MB_ICONERROR;
                        break;
                    default:
                        flags |= MB_ICONINFORMATION;
                        break;
                }

                const std::string first = buttons.empty() ? std::string() : buttons.front();
                if (buttons.size() < 2)
                    flags |= MB_OK;
                else if (first == "Yes")
                    flags |= (buttons.size() > 2 ? MB_YESNOCANCEL : MB_YESNO);
                else if (first == "Retry")
                    flags |= MB_RETRYCANCEL;
                else if (first == "Abort")
                    flags |= MB_ABORTRETRYIGNORE;
                else
                    flags |= MB_OKCANCEL;

                // IDRETRY is the first button when the box offers Retry and the second one when
                // it offers Retry after Abort, so the mapping follows the button set chosen above.
                const int result = MessageBoxW(owner, message.c_str(), title.c_str(), flags);
                if (buttons.size() < 2)
                    return result == IDOK ? 0 : -1;
                if (first == "Retry")
                    return result == IDRETRY ? 0 : 1;
                if (first == "Abort")
                    return result == IDABORT ? 0 : (result == IDRETRY ? 1 : 2);
                if (first == "Yes")
                    return result == IDYES ? 0 : (result == IDNO ? 1 : 2);
                return result == IDOK ? 0 : 1; // OK/Cancel, or the box was closed
            }

            typedef HRESULT (WINAPI *task_dialog_indirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

            // TaskDialogIndirect() exists only in ComCtl32 v6, which reaches a process through an
            // application manifest, and comctl32.lib imports it by its ordinal (345) because v5.82
            // has no such export. Importing it statically therefore makes this whole library fail
            // to load in a process without that manifest - the loader reports "the ordinal 345
            // could not be located" before any Easy3D code runs - so it is looked up at run time
            // and the message box above answers wherever it is missing. The lookup is by name:
            // v5.82 does have an ordinal 345, which is some unrelated export of its own.
            task_dialog_indirect task_dialog() {
                static const task_dialog_indirect call = [] () -> task_dialog_indirect {
                    const HMODULE module = GetModuleHandleW(L"comctl32.dll");
                    if (!module)
                        return nullptr;
                    return reinterpret_cast<task_dialog_indirect>(
                            GetProcAddress(module, "TaskDialogIndirect"));
                }();
                return call;
            }

            // A balloon notification needs a window of ours to own it; this one is never shown.
            const UINT notify_message = WM_APP + 1;
            const UINT_PTR notify_timer = 1;

            LRESULT CALLBACK notify_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
                if (message == WM_TIMER && wparam == notify_timer) {
                    NOTIFYICONDATAW data = {};
                    data.cbSize = sizeof(data);
                    data.hWnd = window;
                    data.uID = notify_message;
                    const system_functions &api = functions();
                    if (api.shell_notify_icon)
                        api.shell_notify_icon(NIM_DELETE, &data);
                    KillTimer(window, notify_timer);
                    DestroyWindow(window);
                    return 0;
                }
                return DefWindowProcW(window, message, wparam, lparam);
            }

            HWND notify_window() {
                static const bool registered = [] {
                    WNDCLASSEXW window_class = {};
                    window_class.cbSize = sizeof(window_class);
                    window_class.lpfnWndProc = notify_proc;
                    window_class.hInstance = GetModuleHandleW(nullptr);
                    window_class.lpszClassName = L"Easy3D.Notification";
                    return RegisterClassExW(&window_class) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
                }();
                if (!registered)
                    return nullptr;
                return CreateWindowExW(WS_EX_TOOLWINDOW, L"Easy3D.Notification", L"", WS_POPUP, 0, 0, 0, 0,
                                       nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            }

        } // namespace


        WindowHandle active_window() {
            if (const HWND window = GetActiveWindow())
                return WindowHandle(WindowSystem::windows, static_cast<void *>(window));
            return WindowHandle();
        }


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons,
                    const WindowHandle &parent) {
                std::vector<std::wstring> labels;
                labels.reserve(buttons.size());
                for (const std::string &label : buttons)
                    labels.push_back(widen(label));

                // The button identifiers start above the ID* values a dialog reports.
                std::vector<TASKDIALOG_BUTTON> items(labels.size());
                for (std::size_t i = 0; i < labels.size(); ++i) {
                    items[i].nButtonID = 100 + int(i);
                    items[i].pszButtonText = labels[i].c_str();
                }

                const std::wstring wtitle = widen(title);
                const std::wstring wmessage = widen(message);

                const HWND owner = parent_window(parent);
                TASKDIALOGCONFIG config = {};
                config.cbSize = sizeof(config);
                config.hwndParent = owner;
                config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
                config.pszWindowTitle = wtitle.c_str();
                config.pszContent = wmessage.c_str();
                config.pButtons = items.data();
                config.cButtons = UINT(items.size());
                config.nDefaultButton = 100;
                switch (type) {
                    case Type::warning:
                        config.pszMainIcon = TD_WARNING_ICON;
                        break;
                    case Type::error:
                        config.pszMainIcon = TD_ERROR_ICON;
                        break;
                    default:
                        config.pszMainIcon = TD_INFORMATION_ICON;
                        break;
                }

                int pressed = 0;
                const task_dialog_indirect show = task_dialog();
                if (show && SUCCEEDED(show(&config, &pressed, nullptr, nullptr))) {
                    if (pressed >= 100 && pressed < 100 + int(items.size()))
                        return pressed - 100;
                    return -1; // dismissed with Escape or the close box
                }
                return plain_alert(owner, wtitle, wmessage, type, buttons);
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters,
                bool multiple) {
            std::vector<std::string> files;
            const WindowHandle parent = active_window();
            const com_scope com;
            const system_functions &api = functions();
            const HWND owner = parent_window(parent);

            IFileOpenDialog *dialog = nullptr;
            if (!api.co_create_instance ||
                FAILED(api.co_create_instance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                              IID_PPV_ARGS(&dialog))))
                return files;

            DWORD options = 0;
            if (SUCCEEDED(dialog->GetOptions(&options))) {
                options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST;
                if (multiple)
                    options |= FOS_ALLOWMULTISELECT;
                dialog->SetOptions(options);
            }
            dialog->SetTitle(widen(title).c_str());
            set_types(dialog, filters);
            set_folder(dialog, default_dir);

            if (SUCCEEDED(dialog->Show(owner))) {
                IShellItemArray *items = nullptr;
                if (SUCCEEDED(dialog->GetResults(&items))) {
                    DWORD count = 0;
                    items->GetCount(&count);
                    for (DWORD i = 0; i < count; ++i) {
                        IShellItem *item = nullptr;
                        if (SUCCEEDED(items->GetItemAt(i, &item))) {
                            const std::string path = path_of(item);
                            if (!path.empty())
                                files.push_back(path);
                            item->Release();
                        }
                    }
                    items->Release();
                }
            }
            dialog->Release();
            return files;
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            const WindowHandle parent = active_window();
            const com_scope com;
            const system_functions &api = functions();
            const HWND owner = parent_window(parent);

            IFileSaveDialog *dialog = nullptr;
            if (!api.co_create_instance ||
                FAILED(api.co_create_instance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                              IID_PPV_ARGS(&dialog))))
                return std::string();

            DWORD options = 0;
            if (SUCCEEDED(dialog->GetOptions(&options))) {
                options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOREADONLYRETURN;
                if (confirm_overwrite)
                    options |= FOS_OVERWRITEPROMPT;
                else
                    options &= ~DWORD(FOS_OVERWRITEPROMPT);
                dialog->SetOptions(options);
            }
            dialog->SetTitle(widen(title).c_str());
            set_types(dialog, filters);
            if (!filters.empty()) {
                const std::string ext = first_extension(filters);
                if (!ext.empty())
                    dialog->SetDefaultExtension(widen(ext).c_str());
            }
            set_folder(dialog, parent_of(default_file_name));
            const std::string name = file_name_of(default_file_name);
            if (!name.empty())
                dialog->SetFileName(widen(name).c_str());

            std::string path;
            if (SUCCEEDED(dialog->Show(owner))) {
                IShellItem *item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item))) {
                    path = path_of(item);
                    item->Release();
                }
            }
            dialog->Release();
            return path;
        }


        std::string open_folder(
                const std::string &title,
                const std::string &default_dir) {
            const WindowHandle parent = active_window();
            const com_scope com;
            const system_functions &api = functions();
            const HWND owner = parent_window(parent);

            IFileOpenDialog *dialog = nullptr;
            if (!api.co_create_instance ||
                FAILED(api.co_create_instance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                              IID_PPV_ARGS(&dialog))))
                return std::string();

            DWORD options = 0;
            if (SUCCEEDED(dialog->GetOptions(&options))) {
                options |= FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
                dialog->SetOptions(options);
            }
            dialog->SetTitle(widen(title).c_str());
            set_folder(dialog, default_dir);

            std::string path;
            if (SUCCEEDED(dialog->Show(owner))) {
                IShellItem *item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item))) {
                    path = path_of(item);
                    item->Release();
                }
            }
            dialog->Release();
            return path;
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            HWND window = notify_window();
            if (!window)
                return;

            const std::wstring wtitle = widen(title);
            const std::wstring wmessage = widen(message);

            NOTIFYICONDATAW data = {};
            data.cbSize = sizeof(data);
            data.hWnd = window;
            data.uID = notify_message;
            data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
            // The generic LoadIcon/IDI_APPLICATION pair is used deliberately: both are
            // #defined from UNICODE in <winuser.h>, so they always agree. Spelling out
            // LoadIconW here fails to compile in a non-UNICODE build such as this one,
            // where IDI_APPLICATION expands to MAKEINTRESOURCEA() (an LPSTR). The icon
            // handle itself is encoding-independent.
            data.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
            data.uTimeout = 5000;
            switch (type) {
                case Type::warning:
                    data.dwInfoFlags = NIIF_WARNING;
                    break;
                case Type::error:
                    data.dwInfoFlags = NIIF_ERROR;
                    break;
                default:
                    data.dwInfoFlags = NIIF_INFO;
                    break;
            }
            lstrcpynW(data.szTip, L"Easy3D", ARRAYSIZE(data.szTip));
            lstrcpynW(data.szInfoTitle, wtitle.c_str(), ARRAYSIZE(data.szInfoTitle));
            lstrcpynW(data.szInfo, wmessage.c_str(), ARRAYSIZE(data.szInfo));

            const system_functions &api = functions();
            if (!api.shell_notify_icon || !api.shell_notify_icon(NIM_ADD, &data)) {
                DestroyWindow(window);
                return;
            }
            SetTimer(window, notify_timer, 5000, nullptr);
        }


        std::string open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_dir, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(
                const std::string &title,
                const std::string &message,
                Choice choice,
                Type type) {
            const WindowHandle parent = active_window();
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons, parent);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }


    } // namespace dialog

} // namespace easy3d
