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


#ifndef EASY3D_UTIL_DIALOGS_H
#define EASY3D_UTIL_DIALOGS_H

#include <string>
#include <vector>


namespace easy3d
{

    namespace dialog {

        /**
         * \brief The kind of native window handle a dialog can be given as its parent.
         */
        enum class WindowSystem {
            automatic = 0, ///< No explicit parent: Windows uses its active window; the other
                           ///< platforms show the dialog for the application. This is the default.
            windows,       ///< The handle is an HWND (a window handle on Windows).
            cocoa,         ///< The handle is an NSWindow pointer (the macOS window object).
            x11,           ///< The handle is an X11 window id (an XID) cast to void*.
            wayland,       ///< The handle is a wl_surface pointer (a Wayland surface).
        };

        /**
         * \brief The native window a dialog belongs to (its parent window).
         * \details A parent window lets the window system keep the dialog above it and block
         *          input to it until the dialog closes. The default value gives no explicit parent.
         *
         *          The handle and display fields are void* so this header needs no platform
         *          headers. Initialize a WindowHandle as follows (include the headers that declare
         *          the window types):
         *
         *          Windows, with an HWND:
         *          \code
         *          HWND hwnd = ...; // the window of your application
         *          easy3d::dialog::WindowHandle parent(
         *                  easy3d::dialog::WindowSystem::windows, static_cast<void*>(hwnd));
         *          auto files = easy3d::dialog::open("Open", "", filters, false, parent);
         *          \endcode
         *
         *          macOS, with an NSWindow pointer:
         *          \code
         *          NSWindow* window = ...; // the window of your application
         *          easy3d::dialog::WindowHandle parent(
         *                  easy3d::dialog::WindowSystem::cocoa, (void*)window);
         *          auto path = easy3d::dialog::save("Save", "mesh.ply", filters, true, parent);
         *          \endcode
         *
         *          Linux with X11, with an X11 window id and an optional Xlib Display pointer
         *          (include <cstdint> for uintptr_t):
         *          \code
         *          Window xid = ...;       // an X11 window id (XID)
         *          Display* display = ...; // the Xlib connection, or nullptr for the default
         *          easy3d::dialog::WindowHandle parent(
         *                  easy3d::dialog::WindowSystem::x11,
         *                  reinterpret_cast<void*>(static_cast<uintptr_t>(xid)), display);
         *          auto folder = easy3d::dialog::open_folder("Choose folder", "", parent);
         *          \endcode
         *
         *          Linux with Wayland, with a wl_surface pointer and its wl_display pointer:
         *          \code
         *          struct wl_surface* surface = ...; // the surface of your application window
         *          struct wl_display* display = ...; // its Wayland connection
         *          easy3d::dialog::WindowHandle parent(
         *                  easy3d::dialog::WindowSystem::wayland,
         *                  static_cast<void*>(surface), static_cast<void*>(display));
         *          auto answer = easy3d::dialog::message("Question", "Continue?",
         *                  easy3d::dialog::Choice::yes_no, easy3d::dialog::Type::question, parent);
         *          \endcode
         *
         *          \note On Wayland, pass the wl_display of the application that owns surface in
         *                display. If display is null, GTK's connection is used; this is correct
         *                only when the application itself uses GTK. The parent works only when
         *                the compositor supports the xdg-foreign protocol.
         *          \note The Linux helper programs (zenity and kdialog, used when the build did
         *                not find GTK) use the X11 handle only and need a viewable X11 window.
         *                On Windows and macOS the display field is not used.
         *          \note On macOS 13 and earlier, a dialog from a plain executable (one without
         *                an .app bundle) may not get keyboard focus when another application
         *                is active. Use an application bundle for reliable focus.
         */
        struct WindowHandle {
            WindowSystem system; ///< The kind of handle. automatic ignores handle and display.
            void* handle;        ///< The native window handle. Its type is given by 'system'.
            void* display;       ///< The display connection: an Xlib Display pointer for x11
                                 ///< (used by the helper programs), a wl_display pointer for
                                 ///< wayland (null uses GTK's connection), or null to use the
                                 ///< default. Not used on Windows and macOS.

            /// Constructs a handle. The default value means no explicit parent.
            explicit WindowHandle(WindowSystem s = WindowSystem::automatic, void* h = nullptr,
                         void* d = nullptr)
                    : system(s), handle(h), display(d) {}
        };

        /**
         * \brief Open a native file open dialog.
         * \param title The title of the dialog, e.g., "Please choose the file(s) to open".
         * \param default_dir The default directory, e.g.,
         *                             file_system::append_path(resource::directory(), "data/").
         * \param filters The accepted file filters. A filter lists the patterns it accepts in
         *              parentheses, e.g.,
         *              const std::vector<std::string> filters = {
         *                  "Mesh Files (*.obj *.ply)",
         *                  "Point Cloud Files (*.bin *.xyz *.ply)",
         *                  "All Files (*.*)"
         *              };
         * \param multiple Allow choosing multiple files when true.
         * \param parent The window the dialog belongs to. Default: automatic.
         * \return The chosen file names (empty if the dialog was cancelled).
         */
        std::vector<std::string> open(
                const std::string& title,
                const std::string& default_dir,
                const std::vector<std::string>& filters,
                bool multiple,
                const WindowHandle& parent = WindowHandle()
                );

        /**
         * \brief Open a native file open dialog.
         * \param title The title of the dialog, e.g., "Please choose a file to open".
         * \param default_dir The default directory, e.g.,
         *                             file_system::append_path(resource::directory(), "data/").
         * \param filters The accepted file filters, each listing the patterns it accepts in
         *                parentheses, e.g.,
         *                      const std::vector<std::string> filters = {
         *                          "Mesh Files (*.obj *.ply)",
         *                          "Point Cloud Files (*.bin *.xyz *.ply)",
         *                          "All Files (*.*)"
         *                      };
         * \param parent The window the dialog belongs to. Default: automatic.
         * \return The selected file name (empty if no file was selected).
         */
        std::string open(
                const std::string& title = "Please choose a file to open",
                const std::string& default_dir = "",
                const std::vector<std::string>& filters = { "All Files (*.*)" },
                const WindowHandle& parent = WindowHandle()
                );

        // -----------------------------------------------------------------------------

        /**
         * \brief Open a native file save dialog.
         * \param title The title of the dialog, e.g., "Please choose a file name".
         * \param default_file_name The suggested file name, e.g., /project/data/bunny.ply
         * \param filters The accepted file filters, each listing the patterns it accepts in
         *              parentheses, e.g.,
         *              const std::vector<std::string> filters = {
         *                  "Mesh Files (*.obj *.ply)",
         *                  "Point Cloud Files (*.bin *.xyz *.ply)",
         *                  "All Files (*.*)"
         *              };
         * \param confirm_overwrite Ask before replacing a file of the same name. macOS always asks and
         *                         the Linux dialogs ignore the flag, so only Windows can turn the question
         *                         off.
         * \param parent The window the dialog belongs to. Default: automatic.
         * \return The chosen file name (empty if no file name was chosen).
         */
        std::string save(
                const std::string& title = "Please choose a file name",
                const std::string& default_file_name = "",
                const std::vector<std::string>& filters = { "All Files (*.*)" },
                bool confirm_overwrite = true,
                const WindowHandle& parent = WindowHandle()
                );

        // -----------------------------------------------------------------------------

        /**
         * \brief Open a folder dialog.
         * \param title The title of the dialog, e.g., "Please choose a folder".
         * \param default_dir The suggested directory, e.g., /project/data/
         * \param parent The window the dialog belongs to. Default: automatic.
         * \return The chosen folder (empty if no folder was chosen).
         */
        std::string open_folder(
                const std::string& title = "Please choose a folder",
                const std::string& default_dir = "",
                const WindowHandle& parent = WindowHandle()
                );

        // -----------------------------------------------------------------------------

        /**
         * \brief The kind of a message or a notification. See 'message' and 'notify'.
         */
        enum class Type {
            info = 0,
            warning,
            error,
            question,
        };

        /**
         * \brief The button the user pressed in a message box.
         */
        enum class Response {
            cancel = -1,
            ok,
            yes,
            no,
            abort,
            retry,
            ignore,
        };

        /**
         * \brief The buttons a message box offers, the first of them being the default button.
         */
        enum class Choice {
            ok = 0,
            ok_cancel,
            yes_no,
            yes_no_cancel,
            retry_cancel,
            abort_retry_ignore,
        };

        /**
         * \brief Show a notification.
         * \param title The title of the notification dialog.
         * \param message The message string.
         * \param type The notification type. Default is 'info'. See 'Type'.
         */

        void notify(
                const std::string& title,
                const std::string& message,
                Type type = Type::info
                );

        // -----------------------------------------------------------------------------

        /**
         * \brief Show a message box and wait for the user's response.
         * \param title The title of the message box.
         * \param message The message string.
         * \param choice The options for the user. Default is 'ok_cancel'. See 'Choice'.
         * \param type The message type. Default is 'info'. See 'Type'.
         * \param parent The window the message box belongs to. Default: automatic.
         * \return The user's response. See 'Response'.
         */
        Response message(
                const std::string& title,
                const std::string& message,
                Choice choice = Choice::ok_cancel,
                Type type = Type::info,
                const WindowHandle& parent = WindowHandle()
                );

    }

}

#endif // EASY3D_UTIL_DIALOGS_H
