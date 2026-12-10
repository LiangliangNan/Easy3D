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
         * \brief Open a native file open dialog.
         * \param title The title of the dialog, e.g., "Please choose the file(s) to open".
         * \param default_directory The default directory, e.g.,
         *                             file_system::append_path(resource::directory(), "data/").
         * \param filters The accepted file filters. A filter lists the patterns it accepts in
         *              parentheses, e.g.,
         *              const std::vector<std::string> filters = {
         *                  "Mesh Files (*.obj *.ply)",
         *                  "Point Cloud Files (*.bin *.xyz *.ply)",
         *                  "All Files (*.*)"
         *              };
         * \param multiple Allow choosing multiple files when true.
         * \return The chosen file names (empty if the dialog was cancelled).
         */
        std::vector<std::string> open(
                const std::string& title,
                const std::string& default_directory,
                const std::vector<std::string>& filters,
                bool multiple
                );

        /**
         * \brief Open a native file open dialog.
         * \param title The title of the dialog, e.g., "Please choose a file to open".
         * \param default_directory The default directory, e.g.,
         *                             file_system::append_path(resource::directory(), "data/").
         * \param filters The accepted file filters, each listing the patterns it accepts in
         *                parentheses, e.g.,
         *                      const std::vector<std::string> filters = {
         *                          "Mesh Files (*.obj *.ply)",
         *                          "Point Cloud Files (*.bin *.xyz *.ply)",
         *                          "All Files (*.*)"
         *                      };
         * \return The selected file name (empty if no file was selected).
         */
        std::string open(
                const std::string& title = "Please choose a file to open",
                const std::string& default_directory = "",
                const std::vector<std::string>& filters = { "All Files (*.*)" }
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
         * \return The chosen file name (empty if no file name was chosen).
         */
        std::string save(
                const std::string& title = "Please choose a file name",
                const std::string& default_file_name = "",
                const std::vector<std::string>& filters = { "All Files (*.*)" },
                bool confirm_overwrite = true
                );

        // -----------------------------------------------------------------------------

        /**
         * \brief Open a folder dialog.
         * \param title The title of the dialog, e.g., "Please choose a folder".
         * \param default_directory The suggested directory, e.g., /project/data/
         * \return The chosen folder (empty if no folder was chosen).
         */
        std::string open_folder(
                const std::string& title = "Please choose a folder",
                const std::string& default_directory = ""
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
         * \return The user's response. See 'Response'.
         */
        Response message(
                const std::string& title,
                const std::string& message,
                Choice choice = Choice::ok_cancel,
                Type type = Type::info
                );

    }

}

#endif // EASY3D_UTIL_DIALOGS_H
