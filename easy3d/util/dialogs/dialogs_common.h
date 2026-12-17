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


// Internal to the platform implementations of dialogs.h (dialogs_macos.cpp, dialogs_win32.cpp and
// dialogs_linux.cpp): the buttons a Choice offers and the Response each of them stands for, so a
// platform only has to show the labels and report the index pressed.

#ifndef EASY3D_UTIL_DIALOGS_COMMON_H
#define EASY3D_UTIL_DIALOGS_COMMON_H

#include <easy3d/util/dialogs.h>

// \cond
namespace easy3d {

    namespace dialog {

        // Internal to the platform implementations: the native window a dialog belongs to.
        enum class WindowSystem {
            automatic = 0, // no explicit parent: use the active window if one is found
            windows,       // the handle is an HWND
            cocoa,         // the handle is an NSWindow pointer
            x11,           // the handle is an X11 window id
            wayland,       // the handle is a wl_surface pointer
        };

        struct WindowHandle {
            WindowSystem system;
            void *handle;
            void *display;

            explicit WindowHandle(WindowSystem s = WindowSystem::automatic, void *h = nullptr,
                                  void *d = nullptr)
                    : system(s), handle(h), display(d) {}
        };

        // The active window of this application, used as the parent of every dialog.
        WindowHandle active_window();

        namespace detail {

            inline int button_count(Choice choice) {
                switch (choice) {
                    case Choice::ok:
                        return 1;
                    case Choice::yes_no_cancel:
                    case Choice::abort_retry_ignore:
                        return 3;
                    default:
                        return 2;
                }
            }

            inline const char *button_label(Choice choice, int index) {
                switch (choice) {
                    case Choice::ok:
                        return "OK";
                    case Choice::ok_cancel:
                        return index == 0 ? "OK" : "Cancel";
                    case Choice::yes_no:
                        return index == 0 ? "Yes" : "No";
                    case Choice::yes_no_cancel:
                        return index == 0 ? "Yes" : (index == 1 ? "No" : "Cancel");
                    case Choice::retry_cancel:
                        return index == 0 ? "Retry" : "Cancel";
                    case Choice::abort_retry_ignore:
                        return index == 0 ? "Abort" : (index == 1 ? "Retry" : "Ignore");
                }
                return "";
            }

            inline Response response_of(Choice choice, int index) {
                switch (choice) {
                    case Choice::ok:
                        return Response::ok;
                    case Choice::ok_cancel:
                        return index == 0 ? Response::ok : Response::cancel;
                    case Choice::yes_no:
                        return index == 0 ? Response::yes : Response::no;
                    case Choice::yes_no_cancel:
                        return index == 0 ? Response::yes : (index == 1 ? Response::no : Response::cancel);
                    case Choice::retry_cancel:
                        return index == 0 ? Response::retry : Response::cancel;
                    case Choice::abort_retry_ignore:
                        return index == 0 ? Response::abort : (index == 1 ? Response::retry : Response::ignore);
                }
                return Response::cancel;
            }


            // A filter as a file dialog shows it, together with the patterns it accepts.
            struct filter_pair {
                std::string label;
                std::string patterns;
            };

            // The patterns of a filter string: the list in its parentheses, e.g. "Mesh Files (*.obj
            // *.ply)" gives "*.obj *.ply". A string without parentheses is its own patterns.
            inline std::string filter_patterns(const std::string &filter) {
                const std::string::size_type open = filter.find('(');
                const std::string::size_type close = filter.rfind(')');
                const std::string patterns =
                        open != std::string::npos && close != std::string::npos && open < close
                        ? filter.substr(open + 1, close - open - 1) : filter;
                const std::string::size_type first = patterns.find_first_not_of(" \t");
                const std::string::size_type last = patterns.find_last_not_of(" \t");
                if (first == std::string::npos)
                    return filter;
                return patterns.substr(first, last - first + 1);
            }

            // The filter list of a dialog as label/patterns pairs, each filter carrying the patterns
            // it lists in parentheses.
            inline std::vector<filter_pair> filter_pairs(const std::vector<std::string> &filters) {
                std::vector<filter_pair> pairs;
                pairs.reserve(filters.size());
                for (const std::string &filter : filters)
                    pairs.push_back(filter_pair{filter, filter_patterns(filter)});
                return pairs;
            }

        } // namespace detail

    } // namespace dialog

} // namespace easy3d
// \endcond

#endif // EASY3D_UTIL_DIALOGS_COMMON_H
