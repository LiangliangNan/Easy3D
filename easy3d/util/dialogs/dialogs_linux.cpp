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

// The Linux implementation of the dialogs declared in dialogs.h: GTK when the build found it, and
// otherwise the desktop's helper programs (zenity, matedialog, qarma or kdialog), the way
// portable-file-dialogs did.

#include <easy3d/util/dialogs.h>
#include <easy3d/util/dialogs/dialogs_common.h>
#include <easy3d/util/file_system.h>

#if defined(EASY3D_WITH_GTK)

#include <gtk/gtk.h>
#include <gio/gio.h>

#include <sstream>
#include <string>
#include <vector>


namespace easy3d {

    namespace dialog {

        namespace {

            // GTK can be initialised by a program that does not use it as its own toolkit: the
            // dialogs then have their own connection to the display.
            bool ensure_gtk() {
                static const bool ready = gtk_init_check(nullptr, nullptr) != FALSE;
                return ready;
            }

            // Leftover GTK work (hiding a closed dialog) is done before returning to the caller's
            // own event loop.
            void flush_events() {
                while (gtk_events_pending())
                    gtk_main_iteration();
            }

            std::string parent_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of('/');
                return slash == std::string::npos ? std::string() : path.substr(0, slash);
            }

            std::string file_name_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of('/');
                return slash == std::string::npos ? path : path.substr(slash + 1);
            }

            // The filters as GTK filters: a named filter accepting its globs.
            void set_filters(GtkFileChooser *chooser, const std::vector<std::string> &filters) {
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    GtkFileFilter *filter = gtk_file_filter_new();
                    gtk_file_filter_set_name(filter, pair.label.c_str());
                    std::istringstream patterns(pair.patterns);
                    std::string pattern;
                    while (patterns >> pattern) {
                        if (pattern == "*.*")
                            pattern = "*";
                        gtk_file_filter_add_pattern(filter, pattern.c_str());
                    }
                    gtk_file_chooser_add_filter(chooser, filter);
                }
            }

            void set_folder(GtkFileChooser *chooser, const std::string &directory) {
                if (!directory.empty() && file_system::is_directory(directory))
                    gtk_file_chooser_set_current_folder(chooser, directory.c_str());
            }

            GtkWidget *chooser_dialog(const std::string &title, GtkFileChooserAction action) {
                const char *accept = action == GTK_FILE_CHOOSER_ACTION_SAVE ? "_Save"
                                   : action == GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER ? "_Select" : "_Open";
                GtkWidget *dialog = gtk_file_chooser_dialog_new(
                        title.c_str(), nullptr, action,
                        "_Cancel", GTK_RESPONSE_CANCEL,
                        accept, GTK_RESPONSE_ACCEPT,
                        nullptr);
                gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
                return dialog;
            }

            std::string chosen_file(GtkFileChooser *chooser) {
                std::string path;
                gchar *chosen = gtk_file_chooser_get_filename(chooser);
                if (chosen) {
                    path = chosen;
                    g_free(chosen);
                }
                return path;
            }

            GtkMessageType message_type(Type type) {
                switch (type) {
                    case Type::warning:
                        return GTK_MESSAGE_WARNING;
                    case Type::error:
                        return GTK_MESSAGE_ERROR;
                    case Type::question:
                        return GTK_MESSAGE_QUESTION;
                    default:
                        return GTK_MESSAGE_INFO;
                }
            }

        } // namespace


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons) {
                if (!ensure_gtk())
                    return -1;

                GtkWidget *dialog = gtk_message_dialog_new(
                        nullptr, GTK_DIALOG_MODAL, message_type(type), GTK_BUTTONS_NONE,
                        "%s", message.c_str());
                gtk_window_set_title(GTK_WINDOW(dialog), title.c_str());

                for (std::size_t i = 0; i < buttons.size(); ++i)
                    gtk_dialog_add_button(GTK_DIALOG(dialog), buttons[i].c_str(), int(100 + i));
                gtk_dialog_set_default_response(GTK_DIALOG(dialog), 100);

                const gint pressed = gtk_dialog_run(GTK_DIALOG(dialog));
                gtk_widget_destroy(dialog);
                flush_events();

                if (pressed >= 100 && pressed < 100 + int(buttons.size()))
                    return int(pressed) - 100;
                return -1;
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_directory,
                const std::vector<std::string> &filters,
                bool multiple) {
            std::vector<std::string> files;
            if (!ensure_gtk())
                return files;

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_OPEN);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            gtk_file_chooser_set_select_multiple(chooser, multiple ? TRUE : FALSE);
            set_filters(chooser, filters);
            set_folder(chooser, default_directory);

            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
                GSList *names = gtk_file_chooser_get_filenames(chooser);
                for (GSList *item = names; item; item = item->next) {
                    files.emplace_back(static_cast<const char *>(item->data));
                    g_free(item->data);
                }
                g_slist_free(names);
            }
            gtk_widget_destroy(dialog);
            flush_events();
            return files;
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            if (!ensure_gtk())
                return std::string();

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_SAVE);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            gtk_file_chooser_set_do_overwrite_confirmation(chooser, confirm_overwrite ? TRUE : FALSE);
            set_filters(chooser, filters);
            set_folder(chooser, parent_of(default_file_name));
            const std::string name = file_name_of(default_file_name);
            if (!name.empty())
                gtk_file_chooser_set_current_name(chooser, name.c_str());

            std::string path;
            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
                path = chosen_file(chooser);
            gtk_widget_destroy(dialog);
            flush_events();
            return path;
        }


        std::string open_folder(const std::string &title, const std::string &default_directory) {
            if (!ensure_gtk())
                return std::string();

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            set_folder(chooser, default_directory);

            std::string path;
            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
                path = chosen_file(chooser);
            gtk_widget_destroy(dialog);
            flush_events();
            return path;
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            GError *error = nullptr;
            GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
            if (!bus) {
                if (error)
                    g_error_free(error);
                return;
            }

            const char *icon = "dialog-information";
            if (type == Type::warning)
                icon = "dialog-warning";
            else if (type == Type::error)
                icon = "dialog-error";

            GVariantBuilder actions;
            g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
            GVariantBuilder hints;
            g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));

            // Notify(app_name, replaces_id, app_icon, summary, body, actions, hints, timeout)
            GVariant *parameters = g_variant_new("(susssasa{sv}i)",
                                                 "Easy3D", guint32(0), icon,
                                                 title.c_str(), message.c_str(),
                                                 &actions, &hints, -1);
            GVariant *reply = g_dbus_connection_call_sync(
                    bus,
                    "org.freedesktop.Notifications",
                    "/org/freedesktop/Notifications",
                    "org.freedesktop.Notifications",
                    "Notify",
                    parameters,
                    nullptr,
                    G_DBUS_CALL_FLAGS_NONE,
                    -1,
                    nullptr,
                    &error);

            if (reply)
                g_variant_unref(reply);
            else if (error)
                g_error_free(error);
            g_object_unref(bus);
        }


        std::string open(
                const std::string &title,
                const std::string &default_directory,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_directory, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(const std::string &title, const std::string &message, Choice choice, Type type) {
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }

    } // namespace dialog

} // namespace easy3d

#else // EASY3D_WITH_GTK

// Without GTK the dialogs are drawn by one of the desktop's helper programs, as
// portable-file-dialogs did it: zenity (or its forks matedialog and qarma) and kdialog.

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>


namespace easy3d {

    namespace dialog {

        namespace {

            bool program_exists(const std::string &name) {
                const char *path = std::getenv("PATH");
                const std::string directories = path ? path : "/usr/local/bin:/usr/bin:/bin";
                std::string::size_type start = 0;
                while (start <= directories.size()) {
                    const std::string::size_type end = directories.find(':', start);
                    const std::string directory = directories.substr(
                            start, end == std::string::npos ? std::string::npos : end - start);
                    const std::string candidate =
                            (directory.empty() ? std::string(".") : directory) + "/" + name;
                    if (access(candidate.c_str(), X_OK) == 0)
                        return true;
                    if (end == std::string::npos)
                        break;
                    start = end + 1;
                }
                return false;
            }

            struct helper_program {
                std::string executable;
                bool kdialog_style; // kdialog's options differ from the zenity family's
            };

            // Chosen the way portable-file-dialogs chose it: kdialog on KDE when it is installed,
            // otherwise the first of zenity, matedialog and qarma.
            const helper_program &desktop_helper() {
                static const helper_program helper = []() -> helper_program {
                    const char *desktop = std::getenv("XDG_SESSION_DESKTOP");
                    const bool kde = desktop && std::string(desktop) == "KDE";
                    if (kde && program_exists("kdialog"))
                        return helper_program{"kdialog", true};
                    if (program_exists("zenity"))
                        return helper_program{"zenity", false};
                    if (program_exists("matedialog"))
                        return helper_program{"matedialog", false};
                    if (program_exists("qarma"))
                        return helper_program{"qarma", false};
                    if (program_exists("kdialog"))
                        return helper_program{"kdialog", true};
                    return helper_program{std::string(), false};
                }();
                return helper;
            }

            // A helper takes its arguments on a command line, so they are quoted before the line is
            // handed to the shell.
            std::string command_line(const std::vector<std::string> &command) {
                std::string line;
                for (std::size_t i = 0; i < command.size(); ++i) {
                    if (i > 0)
                        line += ' ';
                    line += '\'';
                    for (char c : command[i]) {
                        if (c == '\'')
                            line += "'\\''";
                        else
                            line += c;
                    }
                    line += '\'';
                }
                return line;
            }

            // Runs a helper and collects its standard output. Some helpers initialize a toolkit of
            // their own and complain about it, so their standard error is dropped. The exit code is
            // -1 if the helper could not be run at all.
            int run(const std::vector<std::string> &command, std::string &output) {
                FILE *pipe = popen((command_line(command) + " 2>/dev/null").c_str(), "r");
                if (!pipe)
                    return -1;
                char buffer[512];
                while (std::fgets(buffer, sizeof(buffer), pipe))
                    output += buffer;
                const int status = pclose(pipe);
                if (status == -1 || !WIFEXITED(status))
                    return -1;
                return WEXITSTATUS(status);
            }

            // A notification goes away on its own, possibly after a while, so it is not waited for.
            void spawn(const std::vector<std::string> &command) {
                const int result = std::system((command_line(command) + " >/dev/null 2>&1 &").c_str());
                (void) result;
            }

            // A helper's output without the line endings and spaces around it.
            std::string trimmed(const std::string &text) {
                const std::string::size_type first = text.find_first_not_of(" \r\n");
                const std::string::size_type last = text.find_last_not_of(" \r\n");
                return first == std::string::npos ? std::string()
                                                  : text.substr(first, last - first + 1);
            }

            // The paths a helper printed, one per line.
            std::vector<std::string> selected_files(const std::string &output) {
                std::vector<std::string> files;
                std::string::size_type start = 0;
                while (start < output.size()) {
                    std::string::size_type end = output.find('\n', start);
                    if (end == std::string::npos)
                        end = output.size();
                    const std::string file = output.substr(start, end - start);
                    if (!file.empty())
                        files.push_back(file);
                    start = end + 1;
                }
                return files;
            }

            // One path, without the trailing slash some helpers add to a directory.
            std::string selected_path(const std::string &output) {
                std::string path = trimmed(output);
                if (path.size() > 1 && path.back() == '/')
                    path.pop_back();
                return path;
            }

            // zenity takes one "description|patterns" argument per filter, kdialog a single
            // "description(patterns) | description(patterns)" argument.
            void zenity_filters(std::vector<std::string> &command, const std::vector<std::string> &filters) {
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    command.push_back("--file-filter");
                    command.push_back(pair.label + "|" + pair.patterns);
                }
            }

            std::string kdialog_filters(const std::vector<std::string> &filters) {
                std::string result;
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    // kdialog shows the description and its patterns in one string, which a filter
                    // listing its patterns in parentheses already is.
                    const std::string filter = pair.label.find('(') == std::string::npos
                                               ? pair.label + " (" + pair.patterns + ")" : pair.label;
                    result += (result.empty() ? "" : " | ") + filter;
                }
                return result;
            }

            const char *icon_name(Type type) {
                switch (type) {
                    case Type::warning:
                        return "dialog-warning";
                    case Type::error:
                        return "dialog-error";
                    case Type::question:
                        return "dialog-question";
                    default:
                        return "dialog-information";
                }
            }

        } // namespace


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons) {
                const helper_program &helper = desktop_helper();
                if (helper.executable.empty() || buttons.empty())
                    return -1;

                std::vector<std::string> command{helper.executable};
                if (helper.kdialog_style) {
                    // kdialog has no error message box with buttons, so an error is shown as a
                    // warning; its labels replace the Yes, No and Cancel ones.
                    if (buttons.size() == 1)
                        command.push_back(type == Type::error ? "--error"
                                            : type == Type::warning ? "--sorry" : "--msgbox");
                    else {
                        const std::string kind = type == Type::info || type == Type::question
                                                 ? "" : "warning";
                        command.push_back("--" + kind + (buttons.size() == 2 ? "yesno" : "yesnocancel"));
                        command.push_back("--yes-label");
                        command.push_back(buttons[0]);
                        command.push_back("--no-label");
                        command.push_back(buttons[1]);
                        if (buttons.size() > 2) {
                            command.push_back("--cancel-label");
                            command.push_back(buttons[2]);
                        }
                    }
                    command.push_back("--title");
                    command.push_back(title);
                    command.push_back(message);
                } else {
                    // zenity reports the OK button as 0 and both Cancel and an extra button as 1,
                    // the latter writing the label of the button to standard output.
                    if (buttons.size() == 1) {
                        command.push_back(type == Type::error ? "--error"
                                            : type == Type::warning ? "--warning" : "--info");
                    } else {
                        command.push_back("--question");
                        command.push_back("--ok-label");
                        command.push_back(buttons[0]);
                        command.push_back("--cancel-label");
                        command.push_back(buttons.back());
                        if (buttons.size() > 2)
                            command.push_back("--extra-button=" + buttons[1]);
                    }
                    command.push_back("--title");
                    command.push_back(title);
                    command.push_back("--text");
                    command.push_back(message);
                    if (buttons.size() > 1)
                        command.push_back(std::string("--icon=") + icon_name(type));
                }

                std::string output;
                const int code = run(command, output);
                if (code < 0)
                    return -1;
                if (buttons.size() == 1)
                    return code == 0 ? 0 : -1;

                if (helper.kdialog_style) {
                    // 0 for Yes, 1 for No and 2 for Cancel; an error exits with another code.
                    return code < int(buttons.size()) ? code : int(buttons.size()) - 1;
                }
                if (code == 0)
                    return 0;
                if (buttons.size() > 2 && trimmed(output) == buttons[1])
                    return 1;
                return int(buttons.size()) - 1;
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_directory,
                const std::vector<std::string> &filters,
                bool multiple) {
            std::vector<std::string> files;
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return files;

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getopenfilename");
                command.push_back(default_directory);
                command.push_back(kdialog_filters(filters));
                command.push_back("--title");
                command.push_back(title);
                if (multiple) {
                    command.push_back("--multiple");
                    command.push_back("--separate-output"); // otherwise one line, space separated
                }
            } else {
                command.push_back("--file-selection");
                command.push_back("--title");
                command.push_back(title);
                if (!default_directory.empty())
                    command.push_back("--filename=" + default_directory);
                zenity_filters(command, filters);
                if (multiple) {
                    command.push_back("--separator=\n");
                    command.push_back("--multiple");
                }
            }

            std::string output;
            if (run(command, output) != 0) // a cancelled dialog exits with a non-zero code
                return files;
            return selected_files(output);
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            // zenity's --confirm-overwrite is deprecated and does nothing, and kdialog's save
            // dialog asks by itself, so only the signature shared with the other platforms
            // carries the flag.
            (void) confirm_overwrite;

            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return std::string();

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getsavefilename");
                command.push_back(default_file_name);
                command.push_back(kdialog_filters(filters));
                command.push_back("--title");
                command.push_back(title);
            } else {
                command.push_back("--file-selection");
                command.push_back("--save");
                command.push_back("--title");
                command.push_back(title);
                if (!default_file_name.empty())
                    command.push_back("--filename=" + default_file_name);
                zenity_filters(command, filters);
            }

            std::string output;
            if (run(command, output) != 0)
                return std::string();
            return selected_path(output);
        }


        std::string open_folder(const std::string &title, const std::string &default_directory) {
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return std::string();

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getexistingdirectory");
                command.push_back(default_directory);
                command.push_back("--title");
                command.push_back(title);
            } else {
                command.push_back("--file-selection");
                command.push_back("--directory");
                command.push_back("--title");
                command.push_back(title);
                if (!default_directory.empty())
                    command.push_back("--filename=" + default_directory);
            }

            std::string output;
            if (run(command, output) != 0)
                return std::string();
            return selected_path(output);
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return;

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--icon"); // kdialog shows this icon in the popup
                command.push_back(icon_name(type));
                command.push_back("--title");
                command.push_back(title);
                command.push_back("--passivepopup");
                command.push_back(message);
                command.push_back("5");
            } else {
                command.push_back("--notification");
                command.push_back("--text");
                command.push_back(title + "\n" + message);
                command.push_back(std::string("--icon=") + icon_name(type));
            }
            spawn(command);
        }


        std::string open(
                const std::string &title,
                const std::string &default_directory,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_directory, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(const std::string &title, const std::string &message, Choice choice, Type type) {
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }

    } // namespace dialog

} // namespace easy3d

#endif // EASY3D_WITH_GTK
